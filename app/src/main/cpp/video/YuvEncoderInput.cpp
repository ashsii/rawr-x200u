#include "video/YuvEncoderInput.h"

#include <android/hardware_buffer_jni.h>
#include <android/log.h>
#include <pthread.h>
#include <vulkan/vulkan_android.h>

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <string>

#include "vulkan/RawImportEvidence.h"
#include "vulkan/VulkanContext.h"

namespace rawrcam::video {
namespace {
constexpr const char* kTag = "RawrNativeVideo";

void check(VkResult result, const char* what) {
    if (result != VK_SUCCESS) throw std::runtime_error(std::string(what) + " VkResult=" + std::to_string(result));
}

void checkJava(JNIEnv* env, const char* what) {
    if (!env->ExceptionCheck()) return;
    env->ExceptionDescribe();
    env->ExceptionClear();
    throw std::runtime_error(what);
}

jmethodID method(JNIEnv* env, jclass cls, const char* name, const char* signature) {
    auto id = env->GetMethodID(cls, name, signature);
    checkJava(env, name);
    if (!id) throw std::runtime_error(name);
    return id;
}
}  // namespace

YuvEncoderInput::YuvEncoderInput(vulkan::VulkanContext& context) : context_(context), objects_(context.device()) {}

void YuvEncoderInput::start(JNIEnv* env, jobject surface, VkExtent2D extent, VkFormat format) {
    extent_ = extent;
    format_ = format;
    if (env->GetJavaVM(&vm_) != JNI_OK) throw std::runtime_error("no Java VM");
    auto cls = env->FindClass("com/rawr/camera/video/EncoderImageWriter");
    checkJava(env, "EncoderImageWriter class");
    auto ctor = method(env, cls, "<init>", "(Landroid/view/Surface;IZ)V");
    dequeue_ = method(env, cls, "dequeue", "(I)Landroid/hardware/HardwareBuffer;");
    queue_ = method(env, cls, "queue", "(IJ)V");
    close_ = method(env, cls, "close", "()V");
    auto bufferClass = env->FindClass("android/hardware/HardwareBuffer");
    checkJava(env, "HardwareBuffer class");
    closeBuffer_ = method(env, bufferClass, "close", "()V");
    env->DeleteLocalRef(bufferClass);
    auto writer = env->NewObject(cls, ctor, surface, jint(kSlots), jboolean(format != VK_FORMAT_G8_B8R8_2PLANE_420_UNORM));
    env->DeleteLocalRef(cls);
    checkJava(env, "ImageWriter creation");
    writer_ = env->NewGlobalRef(writer);
    env->DeleteLocalRef(writer);
    checkJava(env, "ImageWriter reference");
    if (!writer_) throw std::runtime_error("no ImageWriter");
    // Validate and import two extra in-flight frames up front. The first GPU
    // submissions can consume these without allocation or plane locks on the
    // feeder's critical path; it then settles at the usual ready depth.
    constexpr auto warm = std::min(kReady + 2, kSlots);
    for (uint32_t i = 0; i < kSlots; ++i) {
        VkFenceCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        check(vkCreateFence(context_.device(), &info, nullptr, &frames_[i].done), "encoder fence");
        if (i < warm) {
            dequeue(env, i);
            ready_.push_back(i);
        } else free_.push_back(i);
    }
    __android_log_print(ANDROID_LOG_INFO, kTag, "VIDEO_YUV_READY %ux%u buffers=%zu",
                        extent.width, extent.height, imports_.size());
    feeder_ = std::thread([this] { feed(); });
}

tonemap::VideoYuvTarget YuvEncoderInput::importBuffer(AHardwareBuffer* ahb) {
    uint64_t id = 0;
    if (!ahb || AHardwareBuffer_getId(ahb, &id) != 0) throw std::runtime_error("encoder buffer ID");
    if (auto found = imports_.find(id); found != imports_.end()) return found->second;
    AHardwareBuffer_Desc desc{};
    AHardwareBuffer_describe(ahb, &desc);
    if (desc.width != extent_.width || desc.height != extent_.height || desc.layers != 1)
        throw std::runtime_error("encoder geometry");

    // Query the plane offsets once per allocation, without copying any pixels.
    AHardwareBuffer_Planes planes{};
    // ImageWriter can allocate write-only buffers. Use the advertised CPU
    // access rather than assuming the vendor also allows a read lock.
    const uint64_t usage = desc.usage & (AHARDWAREBUFFER_USAGE_CPU_WRITE_MASK | AHARDWAREBUFFER_USAGE_CPU_READ_MASK);
    if (!usage || AHardwareBuffer_lockPlanes(ahb, usage, -1, nullptr, &planes))
        throw std::runtime_error("encoder planes unavailable");
    const auto& y = planes.planes[0];
    const auto& u = planes.planes[1];
    const auto& v = planes.planes[2];
    const uintptr_t base = reinterpret_cast<uintptr_t>(y.data);
    const uintptr_t cb = reinterpret_cast<uintptr_t>(u.data);
    const uintptr_t cr = reinterpret_cast<uintptr_t>(v.data);
    const uintptr_t offset = std::min(cb, cr) - base;
    const uint32_t step = format_ == VK_FORMAT_G8_B8R8_2PLANE_420_UNORM ? 1u : 2u;
    if (AHardwareBuffer_unlock(ahb, nullptr)) throw std::runtime_error("encoder plane unlock");
    if (planes.planeCount != 3 || !base || std::min(cb, cr) <= base || offset > UINT32_MAX ||
        std::max(cb, cr) - std::min(cb, cr) != step || y.pixelStride != step ||
        u.pixelStride != 2 * step || v.pixelStride != 2 * step || u.rowStride != v.rowStride ||
        ((y.rowStride | u.rowStride | offset) & 3))
        throw std::runtime_error("encoder planes not linear semiplanar");

    const auto device = context_.device();
    VkAndroidHardwareBufferPropertiesANDROID props{};
    props.sType = VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID;
    check(context_.getAhbProperties()(device, ahb, &props), "encoder AHB properties");
    tonemap::VideoYuvTarget out{};
    out.bytes = props.allocationSize;
    out.layout = {y.rowStride / 4, uint32_t(offset / 4), u.rowStride / 4, uint32_t(cr < cb)};
    VkPhysicalDeviceProperties limits{};
    vkGetPhysicalDeviceProperties(context_.physicalDevice(), &limits);
    if (!out.layout.fits(format_, extent_.width, extent_.height, out.bytes) ||
        out.bytes > limits.limits.maxStorageBufferRange)
        throw std::runtime_error("encoder buffer size or stride");

    // Same Adreno plain-buffer import as RawAhbImporter and the 17U's ImageWriter path.
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = out.bytes;
    info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    check(vkCreateBuffer(device, &info, nullptr, &out.buffer), "encoder storage buffer");
    vulkan::DeviceObjects bufferOwner(device);
    bufferOwner.adoptBuffer(out.buffer);
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(device, out.buffer, &req);
    if (req.size > out.bytes) throw std::runtime_error("encoder allocation too small");
    VkImportAndroidHardwareBufferInfoANDROID import{};
    import.sType = VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID;
    import.buffer = ahb;
    VkMemoryDedicatedAllocateInfo dedicated{};
    dedicated.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
    dedicated.pNext = &import;
    dedicated.buffer = out.buffer;
    VkMemoryAllocateInfo alloc{};
    alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc.pNext = &dedicated;
    alloc.allocationSize = out.bytes;
    alloc.memoryTypeIndex = vulkan::findImportMemoryType(context_.physicalDevice(), props.memoryTypeBits, 0);
    VkDeviceMemory memory = VK_NULL_HANDLE;
    check(vkAllocateMemory(device, &alloc, nullptr, &memory), "encoder import");
    objects_.adoptMemory(memory);
    objects_.append(std::move(bufferOwner));
    check(vkBindBufferMemory(device, out.buffer, memory, 0), "encoder bind");
    imports_.emplace(id, out);
    return out;
}

void YuvEncoderInput::dequeue(JNIEnv* env, uint32_t index) {
    auto buffer = env->CallObjectMethod(writer_, dequeue_, jint(index));
    checkJava(env, "dequeue encoder input");
    if (!buffer) throw std::runtime_error("missing encoder hardware buffer");
    auto* ahb = AHardwareBuffer_fromHardwareBuffer(env, buffer);
    if (ahb) AHardwareBuffer_acquire(ahb);
    env->CallVoidMethod(buffer, closeBuffer_);
    env->DeleteLocalRef(buffer);
    std::unique_ptr<AHardwareBuffer, decltype(&AHardwareBuffer_release)> ref(ahb, AHardwareBuffer_release);
    checkJava(env, "close encoder hardware buffer");
    frames_[index].target = importBuffer(ahb);
}

bool YuvEncoderInput::acquire(uint32_t* index) {
    std::lock_guard lock(mutex_);
    if (failed() || ready_.empty()) {
        ++starved_;
        return false;
    }
    *index = ready_.front();
    ready_.pop_front();
    changed_.notify_one();
    return true;
}

VkResult YuvEncoderInput::present(VkQueue queue, uint32_t index, uint64_t timestampNs) {
    // Caller holds the queue mutex. A separate fence follows the recording
    // submission, so the feeder never races reuse of the camera slot fence.
    auto& frame = frames_.at(index);
    auto result = vkResetFences(context_.device(), 1, &frame.done);
    if (result == VK_SUCCESS) result = vkQueueSubmit(queue, 0, nullptr, frame.done);
    if (result != VK_SUCCESS) {
        failed_ = true;
        return result;
    }
    frame.timestampNs = timestampNs;
    std::lock_guard lock(mutex_);
    pending_.push_back(index);
    changed_.notify_one();
    return VK_SUCCESS;
}

void YuvEncoderInput::feed() {
    pthread_setname_np(pthread_self(), "RawrYuvFeed");
    JNIEnv* env = nullptr;
    try {
        if (vm_->AttachCurrentThread(&env, nullptr) != JNI_OK) throw std::runtime_error("attach encoder feeder");
        std::unique_lock lock(mutex_);
        for (;;) {
            const auto topUp = [&] { return !stopping_ && ready_.size() < kReady && !free_.empty(); };
            changed_.wait(lock, [&] { return stopping_ || !pending_.empty() || topUp(); });
            if (stopping_ && pending_.empty()) break;
            // Send completed frames first, but refill the ready queue while the GPU is still busy.
            if (topUp() && (pending_.empty() ||
                vkGetFenceStatus(context_.device(), frames_[pending_.front()].done) == VK_NOT_READY)) {
                const auto i = free_.front();
                free_.pop_front();
                lock.unlock();
                dequeue(env, i);
                lock.lock();
                ready_.push_back(i);
                continue;
            }
            const auto i = pending_.front();
            const auto& frame = frames_[i];
            lock.unlock();
            check(vkWaitForFences(context_.device(), 1, &frame.done, VK_TRUE, 1'000'000'000), "encoder GPU wait");
            env->CallVoidMethod(writer_, queue_, jint(i), jlong(frame.timestampNs));
            checkJava(env, "queue encoder input");
            lock.lock();
            pending_.pop_front();
            free_.push_back(i);
            ++queued_;
        }
    } catch (const std::exception& error) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "VIDEO_YUV_FEED_FAIL %s", error.what());
        std::lock_guard lock(mutex_);
        failed_ = true;
    }
    if (env) vm_->DetachCurrentThread();
}

YuvEncoderInput::~YuvEncoderInput() {
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    changed_.notify_one();
    if (feeder_.joinable()) feeder_.join();
    if (context_.device()) {
        for (auto& frame : frames_)
            if (frame.done) vkDestroyFence(context_.device(), frame.done, nullptr);
    }
    objects_.reset();
    if (!writer_) return;
    JNIEnv* env = nullptr;
    const bool attach = vm_->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) == JNI_EDETACHED;
    if (attach && vm_->AttachCurrentThread(&env, nullptr) != JNI_OK) return;
    if (env) {
        env->CallVoidMethod(writer_, close_);
        if (env->ExceptionCheck()) env->ExceptionClear();
        env->DeleteGlobalRef(writer_);
    }
    if (attach) vm_->DetachCurrentThread();
    __android_log_print(ANDROID_LOG_INFO, kTag, "VIDEO_YUV_STATS queued=%llu starved=%llu buffers=%zu",
                        (unsigned long long)queued_, (unsigned long long)starved_, imports_.size());
}
}  // namespace rawrcam::video
