#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

#include "camera/CameraControlTypes.h"

namespace rawrcam::camera {

// User choices, not preview telemetry. Lenses on the same side share one intent per capture mode.
// Only explicit edits change it: a temporary sensor limit must not become the new setting.
struct ExposureIntent {
    ExposureControlMode mode = ExposureControlMode::Auto;
    int64_t shutterNs = 0;
    std::optional<double> angle;
    int32_t iso = 0;
    double ev = 0;

    static bool ownsShutter(ExposureControlMode m) {
        return m == ExposureControlMode::Manual || m == ExposureControlMode::ShutterPriority;
    }
    static bool ownsIso(ExposureControlMode m) {
        return m == ExposureControlMode::Manual || m == ExposureControlMode::IsoPriority;
    }
    bool supported(const CameraControlCapabilities& caps) const {
        switch (mode) {
            case ExposureControlMode::Manual: return caps.manualExposureSupported;
            case ExposureControlMode::ShutterPriority: return caps.shutterPrioritySupported;
            case ExposureControlMode::IsoPriority: return caps.isoPrioritySupported;
            case ExposureControlMode::Auto: return true;
        }
        return false;
    }

    void rememberShutter(const CameraControlState& state, const CameraCadencePolicy& cadence) {
        shutterNs = state.requestedExposureTimeNs;
        angle = cadence.shutterAngle();
    }

    // A newly locked axis starts at the controller's metered seed. Unlocking (including a
    // double-tap) forgets just that axis; S -> M and M -> S keep the original shutter.
    void selectMode(const CameraControlState& state, const CameraCadencePolicy& cadence) {
        if (!ownsShutter(state.exposureMode)) {
            shutterNs = 0;
            angle.reset();
        } else if (!ownsShutter(mode)) {
            rememberShutter(state, cadence);
        }
        if (!ownsIso(state.exposureMode)) iso = 0;
        else if (!ownsIso(mode)) iso = state.requestedSensitivity;
        mode = state.exposureMode;
    }

    void restore(CameraControlState& state, CameraCadencePolicy& cadence) const {
        const auto& caps = state.capabilities;
        state.exposureMode = supported(caps) ? mode : ExposureControlMode::Auto;
        state.videoMode = cadence.videoMode();
        state.videoPreviewFps = cadence.videoFps();
        state.spotAeActive = false;
        state.requestedSensitivity = std::clamp(iso > 0 ? iso : 100, caps.sensitivityMin,
                                                  std::max(caps.sensitivityMin, caps.sensitivityMax));
        // Store EV, not the number of steps: lenses may use different compensation grids.
        const double steps = caps.evStepNumerator > 0 && caps.evStepDenominator > 0
                                 ? ev * caps.evStepDenominator / caps.evStepNumerator : 0.0;
        state.requestedEvSteps = static_cast<int32_t>(std::round(std::clamp(
            steps, static_cast<double>(caps.evMinSteps), static_cast<double>(caps.evMaxSteps))));
        cadence.clearShutterAngle();
        const auto minNs = caps.exposureTimeMinNs;
        const auto maxNs = std::max(minNs, caps.exposureTimeMaxNs);
        state.requestedExposureTimeNs = std::clamp(shutterNs > 0 ? shutterNs : int64_t{10000000}, minNs, maxNs);
        if (ownsShutter(state.exposureMode)) {
            if (angle) cadence.selectShutterAngle(*angle, minNs, maxNs);
            state.requestedExposureTimeNs = cadence.resolveHeldExposure(state.requestedExposureTimeNs, minNs, maxNs);
        }
    }
};

}  // namespace rawrcam::camera
