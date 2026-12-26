#pragma once

#include <algorithm>
#include <array>
#include <optional>

#include "camera/CameraControlTypes.h"

namespace rawrcam::camera {

// Bracket requests keep the recipe's cadence too; legacy lenses retain 30 fps.
inline int64_t cameraBracketFrameDuration(const CameraControlState& state, int64_t exposureNs) {
    const int64_t period = state.capabilities.frameRate > 0
                              ? 1'000'000'000LL / state.capabilities.frameRate : 33'333'333LL;
    const int64_t duration = std::max(period, exposureNs);
    return state.capabilities.maxFrameDurationNs > 0
               ? std::min(duration, state.capabilities.maxFrameDurationNs) : duration;
}

inline bool cameraAllowsFps(const CameraControlCapabilities& caps, int32_t fps) {
    return fps > 0 && caps.exposureTimeMinNs <= 1'000'000'000LL / fps &&
           (caps.frameRate <= 0 || caps.frameRate == fps);
}

// Prefer a fixed rate, then the narrowest advertised high-rate range.
// The AE list does not constrain SENSOR_FRAME_DURATION with AE off.
inline std::optional<std::array<int32_t, 2>> cameraVideoRange(const CameraControlCapabilities& caps, int32_t fps) {
    if (!cameraAllowsFps(caps, fps)) return std::nullopt;
    std::optional<std::array<int32_t, 2>> best;
    for (const auto& range : caps.aeTargetFpsRanges) {
        if (range[1] != fps) continue;
        if (range[0] == fps) return range;
        if (fps > 30 && (!best || range[0] > (*best)[0])) best = range;
    }
    return best;
}

inline bool cameraSupportsFixedFps(const CameraControlCapabilities& caps, int32_t fps) {
    const auto range = cameraVideoRange(caps, fps);
    return range && (*range)[0] == fps;
}

inline bool cameraCanTryVideoFps(const CameraControlCapabilities& caps, int32_t fps, bool x200Ultra) {
    if (fps != 60) return cameraSupportsFixedFps(caps, fps);
    return cameraAllowsFps(caps, fps) &&
           (caps.manualExposureSupported || x200Ultra || cameraVideoRange(caps, fps).has_value());
}

// All three X200 Ultra rear cameras stayed at ~33 ms with duration alone.
// Send the fixed readout hint on a live recording request, never on camera open.
inline int cameraVideoHint(const CameraControlCapabilities& caps, int32_t fps, bool x200Ultra) {
    if (fps != 60 || !x200Ultra || caps.frameRate > 0 || !cameraAllowsFps(caps, fps) ||
        cameraSupportsFixedFps(caps, fps)) return 0;
    return fps;
}

// Rear Rawr AE already reaches the fast sensor mode with the preview
// template. Device AE needs video tuning, and the front lens stayed at
// 30 on the preview template, so try video there with either AE owner.
inline bool cameraTryVideoRecordIntent(const CameraControlState& state) {
    return state.unlistedVideoFps > 30 && (!state.rawrAeActive || state.capabilities.frontFacing);
}

// AE OFF owns the frame duration independently of CONTROL_AE_TARGET_FPS_RANGE.
inline int64_t cameraVideoFramePeriodNs(const CameraControlState& state, bool rawrAe) {
    if (state.recordingFps > 0) return 1'000'000'000LL / state.recordingFps;
    if (!state.videoMode || state.videoPreviewFps <= 0) return 0;
    if (state.videoPreviewFps > 30)
        return cameraAllowsFps(state.capabilities, state.videoPreviewFps) ? 1'000'000'000LL / state.videoPreviewFps : 0;
    return rawrAe ? 1'000'000'000LL / state.videoPreviewFps : 0;
}

// Longest shutter for that frame, also for shutter priority before recording
// starts. Zero leaves the sensor's own limit.
inline int64_t cameraVideoExposureMaxNs(const CameraControlState& state, bool rawrAe) {
    return longestVideoExposureNs(cameraVideoFramePeriodNs(state, rawrAe));
}

// A successful setRepeating only means the request was queued. Check the
// sensor clock, not the requested range echoed by the HAL or the UI refresh.
struct CameraVideoRateProbe {
    uint64_t firstSerial = 0;
    uint64_t lastNs = 0;
    int consecutive = 0;
    int intervals = 0;
    uint64_t lastIntervalNs = 0;

    void observe(uint64_t serial, uint64_t timestampNs) {
        if ((serial && serial < firstSerial) || timestampNs <= lastNs || locked()) return;
        if (lastNs) {
            lastIntervalNs = timestampNs - lastNs;
            ++intervals;
            // 60 must actually reach 60.
            consecutive = lastIntervalNs >= 16'000'000 && lastIntervalNs <= 17'300'000 ? consecutive + 1 : 0;
        }
        lastNs = timestampNs;
    }
    bool locked() const { return consecutive >= 3; }
};

// Shared by session parameters, repeating requests and frozen provenance.
inline std::optional<std::array<int32_t, 2>> cameraTargetFpsRange(const CameraControlState& state,
                                                                  bool priorityRequested) {
    // A vendor sensor mode that runs at one rate (Xiaomi 75 mm 50 MP: 24 fps) keeps it on every request.
    if (state.capabilities.frameRate > 0)
        return std::array<int32_t, 2>{state.capabilities.frameRate, state.capabilities.frameRate};
    const auto& caps = state.capabilities;
    const int videoFps = state.recordingFps > 0 ? state.recordingFps : state.videoMode ? state.videoPreviewFps : 0;
    if (videoFps > 30 && cameraAllowsFps(caps, videoFps)) {
        if (state.recordingFps > 30 && state.unlistedVideoFps)
            return std::array<int32_t, 2>{state.unlistedVideoFps, state.unlistedVideoFps};
        if (const auto range = cameraVideoRange(caps, videoFps)) return range;
        // Don't impose a 30 fps AE ceiling on a manual sensor request.
        if (caps.manualExposureSupported && !caps.targetFpsRangeRequired) return std::nullopt;
    } else if (state.recordingFps > 0) {
        return std::array<int32_t, 2>{state.recordingFps, state.recordingFps};
    }
    if (priorityRequested && caps.priorityAeTargetFpsMin > 0 &&
        caps.priorityAeTargetFpsMax >= caps.priorityAeTargetFpsMin) {
        int32_t floor = caps.priorityAeTargetFpsMin;
        if (state.autoMinFps >= 5 && state.autoMinFps < 30) floor = std::max(floor, state.autoMinFps);
        return std::array<int32_t, 2>{std::min(floor, caps.priorityAeTargetFpsMax), caps.priorityAeTargetFpsMax};
    }
    if ((state.exposureMode == ExposureControlMode::Auto || caps.targetFpsRangeRequired) && state.autoMinFps >= 5 &&
        state.autoMinFps < 30) {
        const auto maximum = caps.priorityAeTargetFpsMax > 0 ? caps.priorityAeTargetFpsMax : 30;
        return std::array<int32_t, 2>{std::min(state.autoMinFps, maximum), maximum};
    }
    if (caps.targetFpsRangeRequired) {
        const auto maximum = caps.priorityAeTargetFpsMax > 0 ? caps.priorityAeTargetFpsMax : 30;
        return std::array<int32_t, 2>{maximum, maximum};
    }
    return std::nullopt;
}

}  // namespace rawrcam::camera
