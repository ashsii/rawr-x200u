#pragma once

#include <android/hardware_buffer.h>
#include <jni.h>
#include <tonemap/VideoYuv.h>

#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_map>

#include "vulkan/DeviceObjects.h"

namespace rawrcam::vulkan { class VulkanContext; }

namespace rawrcam::video {

// Direct ImageWriter input for the high-rate path. A slot moves through
// free -> ready -> recording -> pending -> free. Only the feeder waits
// on the codec or GPU; ready buffers have passed their acquire fence.
class YuvEncoderInput final {
   public:
    static constexpr uint32_t kSlots = 8;
    explicit YuvEncoderInput(vulkan::VulkanContext& context);
    ~YuvEncoderInput();
    void start(JNIEnv* env, jobject surface, VkExtent2D extent, VkFormat format);
    bool acquire(uint32_t* index);
    bool failed() const noexcept { return failed_.load(std::memory_order_relaxed); }
    const tonemap::VideoYuvTarget& target(uint32_t index) const { return frames_.at(index).target; }
    VkResult present(VkQueue queue, uint32_t index, uint64_t timestampNs);

   private:
    static constexpr uint32_t kReady = 4;
    struct Frame {
        tonemap::VideoYuvTarget target{};
        VkFence done = VK_NULL_HANDLE;
        uint64_t timestampNs = 0;
    };
    tonemap::VideoYuvTarget importBuffer(AHardwareBuffer* ahb);
    void dequeue(JNIEnv* env, uint32_t index);
    void feed();

    vulkan::VulkanContext& context_;
    vulkan::DeviceObjects objects_;
    VkExtent2D extent_{};
    VkFormat format_ = VK_FORMAT_UNDEFINED;
    JavaVM* vm_ = nullptr;
    jobject writer_ = nullptr;
    jmethodID dequeue_ = nullptr, queue_ = nullptr, close_ = nullptr, closeBuffer_ = nullptr;
    std::unordered_map<uint64_t, tonemap::VideoYuvTarget> imports_;
    std::array<Frame, kSlots> frames_{};
    std::deque<uint32_t> free_, ready_, pending_;
    std::mutex mutex_;
    std::condition_variable changed_;
    bool stopping_ = false;
    std::atomic<bool> failed_{false};
    uint64_t queued_ = 0, starved_ = 0;
    std::thread feeder_;
};

}  // namespace rawrcam::video
