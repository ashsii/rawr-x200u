#pragma once

#include <algorithm>
#include <cstdint>
#include <string>

#include "camera/CameraControlTypes.h"
#include "camera/CameraRouting.h"

struct ACameraMetadata;

namespace rawrcam::camera {

// Apply the lens limits once, after reading the Camera2 characteristics. ISO-only
// overrides must not change the shutter or the available frame durations.
inline void applyLensExposureRange(CameraControlCapabilities& caps, const ExposureOverride& range) {
    caps.advertisedSensitivityMax = caps.sensitivityMax;
    caps.advertisedExposureTimeMaxNs = caps.exposureTimeMaxNs;
    if (!range.extended || caps.sensitivityMax <= 0 || caps.exposureTimeMaxNs <= 0) return;
    caps.extendedExposure = true;
    caps.sensitivityMax = std::max(caps.sensitivityMax, std::min(range.isoMax, kExtendedIsoMax));
    const int64_t shutterMax = std::min(range.shutterMaxNs, kExtendedShutterMaxNs);
    if (shutterMax > caps.exposureTimeMaxNs) {
        caps.exposureTimeMaxNs = shutterMax;
        caps.maxFrameDurationNs = std::max(caps.maxFrameDurationNs, shutterMax);
    }
}

// Rawr normally applies gain above the analog ceiling in float. An explicit
// lens extension instead lets the camera handle ISO up to the request limit.
inline int32_t rawrAeRequestIsoMax(const CameraControlCapabilities& caps, int32_t maxAnalog) {
    return caps.hasExtendedIso() || maxAnalog <= 0 ? caps.sensitivityMax : std::min(maxAnalog, caps.sensitivityMax);
}

// Interprets immutable Camera2 characteristics into RawrCam control state.
// It does not own requests/sessions and performs no Camera2 writes.
CameraControlState readInitialCameraControlState(const ACameraMetadata* characteristics, const LensRoute& route,
                                                 uint64_t generation);

std::string describeCameraControlCapabilities(const CameraControlState& state);

}  // namespace rawrcam::camera
