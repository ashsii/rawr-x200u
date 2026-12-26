#pragma once

#include <cstdint>

#include "camera/CameraControlTypes.h"

// Stable Camera2 AE-priority values. Kept independent of NDK tag declarations
// so provenance and result policy can execute in host tests.
namespace rawrcam::camera::camera2_priority {
inline constexpr uint8_t kOff = 0;
inline constexpr uint8_t kSensorSensitivityPriority = 1;
inline constexpr uint8_t kSensorExposureTimePriority = 2;

// Vendor sensor modes must establish how reported ISO maps to a manual request.
inline bool canSolveExposure(const CameraControlCapabilities& caps, bool coordinateKnown) {
    return coordinateKnown && caps.manualExposureSupported && caps.sensitivityMax > 0 &&
           caps.sensitivityMax >= caps.sensitivityMin && caps.exposureTimeMinNs > 0 &&
           caps.exposureTimeMaxNs >= caps.exposureTimeMinNs;
}

// UI availability is distinct from the priority tags the HAL actually accepts.
inline void updateSupport(CameraControlCapabilities& caps, bool rawrAe, bool coordinateKnown, bool disabled) {
    const bool solver = canSolveExposure(caps, coordinateKnown);
    caps.shutterPrioritySupported = !disabled && (caps.halShutterPrioritySupported || solver);
    caps.isoPrioritySupported = !disabled && (caps.halIsoPrioritySupported || (rawrAe && solver));
}

inline bool shouldSolveExposure(const CameraControlState& state, bool rawrAe, bool coordinateKnown) {
    const auto& caps = state.capabilities;
    if (state.exposureMode == ExposureControlMode::Manual || state.flashMode == 1 || state.flashMode == 2 ||
        !canSolveExposure(caps, coordinateKnown)) return false;
    // Device AE retains Auto and native priorities. Only a missing S mode needs app metering.
    return rawrAe || (state.exposureMode == ExposureControlMode::ShutterPriority &&
                      caps.shutterPrioritySupported && !caps.halShutterPrioritySupported);
}

// The user's S/I selection can outlive any one request owner. In particular, the first
// frames on a new lens use device Auto until Rawr AE has solved a pair. Both the writer
// and the result audit must agree on what was actually sent to Camera2.
inline bool usesRawrPair(const CameraControlState& state) {
    return state.exposureMode != ExposureControlMode::Manual && state.flashMode != 1 && state.flashMode != 2 &&
           state.rawrAeActive && state.rawrAeExposureTimeNs > 0 && state.rawrAeSensitivity > 0;
}

inline uint8_t forRequest(const CameraControlState& state) {
    if (usesRawrPair(state)) return kOff;
    if (state.exposureMode == ExposureControlMode::ShutterPriority && state.capabilities.halShutterPrioritySupported)
        return kSensorExposureTimePriority;
    if (state.exposureMode == ExposureControlMode::IsoPriority && state.capabilities.halIsoPrioritySupported)
        return kSensorSensitivityPriority;
    return kOff;
}
}  // namespace rawrcam::camera::camera2_priority
