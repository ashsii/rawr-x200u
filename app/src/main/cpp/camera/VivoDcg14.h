#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "camera/CameraRouting.h"

namespace rawrcam::camera::vivo_dcg14 {

// Full-frame 14-bit DCG readout on the vivo X200 Ultra's three rear cameras.
//
// The stock firmware runs these sensor modes cropped (16:10 / 16:9) and drops the RAW output that carries them. A
// root driver patch (integration/Dcg14Driver.kt, or any module that mounts the same change) widens them to 4:3 and
// keeps that output. The app never asks who patched it: the camera's own sensor mode table lists the running size
// of every mode, so a listed 3072-row mode is the driver being live. Without it every lens keeps its own route.
//
// The session recipe is the one published and tested with the patch (vivo-x200u-rawr-dcg14, lenses D14/D35/D85).

struct SensorMode {
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t fps = 0;
};

inline constexpr const char* kProfileId = "vivo_x200_ultra";
inline constexpr const char* kSensorModeTableTag = "org.quic.camera2.sensormode.info.SensorModeTable";
inline constexpr const char* kForceSensorModeTag = "vivo.control.forceSensorMode";
// Highest code a 10-bit readout can deliver. The 14-bit black level (1024) is already above it.
inline constexpr uint16_t kTenBitMaximum = 1023;

// org.quic.camera2.sensormode.info.SensorModeTable: [count, 3, width, height, fps, width, height, fps, ...].
[[nodiscard]] inline std::vector<SensorMode> parseSensorModeTable(const int32_t* values, size_t count) {
    if (!values || count < 2 || values[0] <= 0 || values[1] != 3) return {};
    const auto modes = static_cast<size_t>(values[0]);
    if (modes > 256 || count < 2 + modes * 3) return {};
    std::vector<SensorMode> table;
    table.reserve(modes);
    for (size_t i = 0; i < modes; ++i) {
        const int32_t* row = values + 2 + i * 3;
        table.push_back({static_cast<uint32_t>(std::max(0, row[0])), static_cast<uint32_t>(std::max(0, row[1])),
                         static_cast<uint32_t>(std::max(0, row[2]))});
    }
    return table;
}

// A camera's 14-bit modes, slowest first, and what the patched ones deliver.
struct CameraReadouts {
    const char* cameraId;
    uint32_t width;
    uint32_t height;
    float white;
    int modes[2];
};
[[nodiscard]] inline const CameraReadouts* readoutsFor(const std::string& cameraId) noexcept {
    static constexpr CameraReadouts kCameras[] = {
        {"4", 4096, 3072, 16368.0f, {10, 5}},   // 14 mm
        {"3", 4096, 3072, 16368.0f, {12, 5}},   // 35 mm
        {"5", 4080, 3072, 16382.0f, {23, 12}},  // 85 mm
    };
    for (const auto& camera : kCameras)
        if (cameraId == camera.cameraId) return &camera;
    return nullptr;
}

struct Readout {
    int mode = -1;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t fps = 0;
    float white = 0.0f;
};

// The slowest patched mode that reaches videoFps (0: photo, any rate). A stock table lists the same modes with fewer
// rows, so it never matches.
[[nodiscard]] inline std::optional<Readout> pickReadout(const std::string& cameraId,
                                                        const std::vector<SensorMode>& table, int videoFps) {
    const auto* camera = readoutsFor(cameraId);
    if (!camera) return std::nullopt;
    for (const int mode : camera->modes) {
        if (static_cast<size_t>(mode) >= table.size()) continue;
        const auto& listed = table[static_cast<size_t>(mode)];
        if (listed.width != camera->width || listed.height != camera->height) continue;
        if (listed.fps == 0 || (videoFps > 0 && listed.fps < static_cast<uint32_t>(videoFps))) continue;
        return Readout{mode, listed.width, listed.height, listed.fps, camera->white};
    }
    return std::nullopt;
}

// Lenses that keep their own route: another camera or stream format, a lens that already carries its own session
// recipe (an imported DCG lens among them), and the 50 / 200 MP lenses in Photo. The sensors have no 14-bit
// full-size readout, and those stills need a photo session this recipe cannot share. In Video they never take
// one, so they record 14-bit like the plain lens of the same camera.
[[nodiscard]] inline bool lensEligible(const LensRoute& lens, bool video) {
    if (!readoutsFor(lens.cameraId) || !lens.physicalCameraId.empty()) return false;
    if (lens.preferredStream.format != geometry::RawPixelFormat::Raw16 || lens.sensorLayoutBlock != 1) return false;
    if (lens.photoStream && !video) return false;
    if (lens.highResLive || needsJavaCameraApi(lens) || lens.cameraApi != CameraApi::Auto || lens.frameRate > 0 ||
        lens.companionSize || lens.auxJpegSize || lens.rawBufferUsage)
        return false;
    if (lens.cropLeft || lens.cropTop || lens.cropRight || lens.cropBottom || lens.highFpsCropLeft ||
        lens.highFpsCropTop || lens.highFpsCropRight || lens.highFpsCropBottom)
        return false;
    return std::none_of(lens.vendorKeys.begin(), lens.vendorKeys.end(), [](const CameraKeySetting& key) {
        return key.enabled && (keyAppliesIn(key.scope, CameraKeySetting::Scope::Session) ||
                               keyAppliesIn(key.scope, CameraKeySetting::Scope::Request));
    });
}

// The lens running that readout. Its name, exposure limits, lens calibration and colour profile stay its own.
[[nodiscard]] inline LensRoute applyReadout(LensRoute lens, const Readout& readout) {
    const auto key = [](const char* tag, int value) {
        CameraKeySetting k;
        k.tag = tag;
        k.type = CameraKeySetting::Type::Int32;
        k.scope = CameraKeySetting::Scope::SessionAndRequest;
        k.values = {double(value)};
        return k;
    };
    lens.preferredStream = {geometry::RawPixelFormat::Raw16, readout.width, readout.height};
    lens.vendorKeys = {key(kForceSensorModeTag, readout.mode),
                       key("org.codeaurora.qcamera3.sessionParameters.EnableSHDR", 1),
                       key("org.codeaurora.qcamera3.sessionParameters.EnableHDRDCGMode", 2),
                       key("vivo.control.EnableDCGHDR", 1)};
    lens.expects14Bit = true;
    lens.levels = {true, {1024.0f, 1024.0f, 1024.0f, 1024.0f}, readout.white};
    lens.viewfinderLevels.reset();
    lens.photoLevels.reset();
    // The NDK path crashes the camera provider in these modes.
    lens.cameraApi = CameraApi::Java;
    lens.sessionParams = SessionParamsPolicy::Full;
    lens.requestDefaults = RequestDefaults::Minimal;
    lens.startupDelayMs = 250;
    lens.vendorGate = "vivoFullSize";
    lens.gateHold = GateHold::UntilClosed;
    lens.workarounds.keepTemplateEntries = true;
    // The mode needs a second output configured, never filled.
    lens.disableCompanion = false;
    lens.companionSize = std::make_pair(1920u, 1080u);
    lens.companionPrivate = false;
    lens.companionTargeted = false;
    lens.companionBufferUsage.reset();
    lens.companionBufferCount = 0;
    lens.companionPhysical.reset();
    lens.companionDetach.reset();
    // Stills come from the same 14-bit frames.
    lens.photoStream.reset();
    lens.separatePhotoSession = false;
    lens.stopViewfinderForPhotos = false;
    lens.mergeFrameLimit = 0;
    lens.mergeFramesOneByOne = false;
    lens.photoBufferUsage.reset();
    lens.photoBufferCount = 0;
    lens.photoSensorLayoutBlock = 1;
    lens.colourOrder.reset();
    lens.photoReduced = lens.photoReduced25 = lens.photoHalf = lens.photoPhaseFit = false;
    return lens;
}

[[nodiscard]] inline std::string readoutKey(const std::string& cameraId, const Readout& readout) {
    return cameraId + "/" + std::to_string(readout.mode);
}

// Decides when a 14-bit readout is given up for the lens's own route, so a driver that does not fit the firmware
// costs one failed start, never the camera. A failure is a rejected session, a device lost before the first frame or
// soon after it, kFailedCapturesToCount failed frames, or no first frame by the deadline. The readout then stays off
// until the user switches lens, and for the rest of the process after the second failure. Frames that turn out to
// hold 10-bit codes switch it off at once: the 14-bit black level would render them black.
// Pure state: the caller supplies time and owns synchronization.
class ReadoutHealth final {
   public:
    static constexpr int64_t kFirstFrameMs = 4000;
    static constexpr int64_t kSettleMs = 8000;
    static constexpr int kFailedCapturesToCount = 3;
    static constexpr int kTenBitFramesToReject = 5;
    static constexpr int kMaxFailures = 2;

    [[nodiscard]] bool allowed(const std::string& key) const {
        const auto it = readouts_.find(key);
        return it == readouts_.end() || (!it->second.paused && it->second.failures < kMaxFailures);
    }
    // An explicit lens switch gives a readout that failed once another try.
    void userRetry() {
        for (auto& [key, readout] : readouts_) readout.paused = false;
    }
    void forgetAll() { *this = ReadoutHealth{}; }

    void begin(std::string key, uint64_t generation) {
        start_ = {};
        start_.key = std::move(key);
        start_.generation = generation;
    }
    // The session is configured: its first frame is due, after the viewfinder's own exposure.
    void configured(uint64_t generation, int64_t nowMs, int64_t exposureNs) {
        if (current(generation)) start_.deadlineMs = nowMs + kFirstFrameMs + 2 * std::max<int64_t>(0, exposureNs / 1'000'000);
    }
    void stopped() { start_ = {}; }
    void firstFrame(uint64_t generation, int64_t nowMs) {
        if (current(generation) && !start_.firstFrameMs) start_.firstFrameMs = std::max<int64_t>(1, nowMs);
    }
    // Each returns true when this start is given up and the caller must restart the lens.
    bool configureRejected(uint64_t generation) { return current(generation) && fail(); }
    bool deviceFailed(uint64_t generation, int64_t nowMs) {
        return current(generation) && (!start_.firstFrameMs || nowMs - start_.firstFrameMs < kSettleMs) && fail();
    }
    bool captureFailed(uint64_t generation, int64_t frameNumber) {
        if (!current(generation) || start_.firstFrameMs || frameNumber == start_.lastFailedFrame) return false;
        start_.lastFailedFrame = frameNumber;
        return ++start_.failedCaptures >= kFailedCapturesToCount && fail();
    }
    bool tick(uint64_t generation, int64_t nowMs) {
        return current(generation) && !start_.firstFrameMs && start_.deadlineMs && nowMs >= start_.deadlineMs && fail();
    }
    // Highest code sampled from a delivered frame. One 14-bit frame settles it.
    bool sampled(uint64_t generation, uint16_t maximum) {
        if (!current(generation) || start_.depthKnown) return false;
        if (maximum > kTenBitMaximum) {
            start_.depthKnown = true;
            return false;
        }
        return ++start_.tenBitFrames >= kTenBitFramesToReject && reject(generation);
    }
    // Off for the rest of the process.
    bool reject(uint64_t generation) {
        if (!current(generation)) return false;
        readouts_[start_.key].failures = kMaxFailures;
        start_ = {};
        return true;
    }
    [[nodiscard]] bool depthConfirmed(uint64_t generation) const { return current(generation) && start_.depthKnown; }

   private:
    struct Readout {
        int failures = 0;
        bool paused = false;
    };
    struct Start {
        std::string key;
        uint64_t generation = 0;
        int64_t deadlineMs = 0;
        int64_t firstFrameMs = 0;
        int64_t lastFailedFrame = -1;
        int failedCaptures = 0;
        int tenBitFrames = 0;
        bool depthKnown = false;
    };
    [[nodiscard]] bool current(uint64_t generation) const {
        return generation != 0 && generation == start_.generation && !start_.key.empty();
    }
    bool fail() {
        auto& readout = readouts_[start_.key];
        ++readout.failures;
        readout.paused = true;
        start_ = {};
        return true;
    }
    std::map<std::string, Readout> readouts_;
    Start start_;
};

}  // namespace rawrcam::camera::vivo_dcg14
