#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

#include "camera/CameraFocusControls.h"
#include "camera/CameraRequestProvenance.h"
#include "camera/CameraResultState.h"

using namespace rawrcam::camera;

CameraControlState controls() {
    CameraControlState state;
    state.capabilities.tapAfSupported = true;
    state.capabilities.manualFocusSupported = true;
    state.capabilities.minimumFocusDistance = 10;
    state.capabilities.faceDetectSupported = true;
    state.capabilities.maxAfRegions = 1;
    state.capabilities.maxAeRegions = 1;
    state.capabilities.priorityAeTargetFpsMin = 5;
    state.capabilities.priorityAeTargetFpsMax = 30;
    state.requestedSensitivity = 100;
    state.requestedExposureTimeNs = 10000000;
    return state;
}

rawrcam::metadata::SensorGeometry geometry() {
    rawrcam::metadata::SensorGeometry geometry;
    geometry.activeArray = {0, 0, 1000, 2000, true};
    geometry.preCorrectionActiveArray = {100, 200, 1100, 2200, true};
    return geometry;
}

void regionGeometry() {
    auto g = geometry();
    const auto tap = tapFocusRegion(g, {0.5f, 0.5f});
    assert(tap && *tap == (CameraMeteringRegion{550, 1100, 650, 1300, 1000}));
    assert(*tapFocusRegion(g, {0, 0}) == (CameraMeteringRegion{100, 200, 150, 300, 1000}));
    assert(*tapFocusRegion(g, {1, 1}) == (CameraMeteringRegion{1049, 2099, 1100, 2200, 1000}));
    assert(tapFocusRegion(g, {-10, 20}) == tapFocusRegion(g, {0, 1}));
    assert(!tapFocusRegion(g, {std::numeric_limits<float>::quiet_NaN(), 0.5f}));
    assert(!tapFocusRegion(g, {0.5f, std::numeric_limits<float>::infinity()}));
    const FaceDetection face{0.4f, 0.4f, 0.2f, 0.2f, 80};
    // Regression: a non-zero array origin must be added for face regions too.
    assert(*faceFocusRegion(g, face) == (CameraMeteringRegion{475, 950, 725, 1450, 1000}));
    g.preCorrectionActiveArray.valid = false;
    assert(*faceFocusRegion(g, face) == (CameraMeteringRegion{375, 750, 625, 1250, 1000}));
    assert(*tapFocusRegion(g, {0.5f, 0.5f}) == (CameraMeteringRegion{450, 900, 550, 1100, 1000}));
    g.activeArray = {10, 20, 11, 21, true};
    assert(*tapFocusRegion(g, {0.5f, 0.5f}) == (CameraMeteringRegion{10, 20, 11, 21, 1000}));
    g.activeArray = {10, 20, 10, 21, true};
    assert(!tapFocusRegion(g, {0.5f, 0.5f}));
    assert(!faceFocusRegion(g, face));
    assert(!faceFocusRegion(geometry(), FaceDetection{0.5f, 0.5f, 0, 0.1f, 80}));
    assert(!faceFocusRegion(geometry(), FaceDetection{0.5f, 0.5f, std::numeric_limits<float>::max(), 0.1f, 80}));
}

void modeAndManualFocus() {
    CameraFocusControls focus;
    auto state = controls();
    state.capabilities.manualFocusSupported = false;
    assert(!focus.requestMode(state, FocusControlMode::Manual, 1));
    assert(state.focusMode == FocusControlMode::Continuous && state.focusRequestId == 1);
    state.capabilities.tapAfSupported = false;
    assert(!focus.requestMode(state, FocusControlMode::LockedAuto, 2));
    assert(state.focusRequestId == 2);
    state.capabilities.manualFocusSupported = true;
    state.appliedFocusDistance = 4;
    assert(focus.requestMode(state, FocusControlMode::Manual, 3));
    assert(std::abs(state.requestedManualFocusNormalized - 0.6f) < 1e-6f);
    // AF off ends AF; a cancel would go out as a continuous-AF frame and refocus.
    assert(focus.request(std::nullopt).trigger == CameraFocusTrigger::Idle);
    assert(!focus.request(std::nullopt).afRegion && !state.tapAfActive);
    assert(focus.requestManualFocus(state, 2, 4));
    assert(state.requestedManualFocusNormalized == 1);
    assert(focus.requestManualFocus(state, -2, 5));
    assert(state.requestedManualFocusNormalized == 0);
    assert(!focus.requestManualFocus(state, std::numeric_limits<float>::quiet_NaN(), 6));
    assert(state.focusRequestId == 6 && state.requestedManualFocusNormalized == 0);
    assert(!focus.finishTrigger());
    // Scrubbing MF right after a tap: one cancel releases the scan's lens
    // position, then no more (each would be its own frame).
    state.focusMode = FocusControlMode::Continuous;
    const auto tap = focus.planTap(state, geometry(), {0.5f, 0.5f});
    focus.acceptTap(state, *tap, 100);
    assert(focus.finishTrigger());
    assert(focus.requestManualFocus(state, 0.2f, 7));
    assert(focus.request(std::nullopt).trigger == CameraFocusTrigger::Cancel);
    assert(focus.finishTrigger());
    for (float n : {0.3f, 0.4f}) {
        assert(focus.requestManualFocus(state, n, 8));
        assert(focus.request(std::nullopt).trigger == CameraFocusTrigger::Idle);
    }
}

void tapSequenceAndExpiry() {
    CameraFocusControls focus;
    auto state = controls();
    const auto first = focus.planTap(state, geometry(), {0.2f, 0.2f});
    assert(first && !first->cancelFirst);
    focus.acceptTap(state, *first, 100);
    assert(state.tapAfActive && focus.request(std::nullopt).trigger == CameraFocusTrigger::Start);
    assert(focus.request(std::nullopt).afRegion == first->region);
    assert(!focus.expireTap(state, 4099));
    const auto retap = focus.planTap(state, geometry(), {0.8f, 0.8f});
    assert(retap && retap->cancelFirst);
    focus.cancelTrigger();
    assert(focus.request(std::nullopt).trigger == CameraFocusTrigger::Cancel);
    assert(focus.request(std::nullopt).afRegion == first->region);  // CANCEL retains old region until START commit.
    focus.acceptTap(state, *retap, 3000);
    assert(focus.request(std::nullopt).afRegion == retap->region);
    assert(focus.request(std::nullopt).trigger == CameraFocusTrigger::Start);
    assert(focus.finishTrigger() && focus.request(std::nullopt).trigger == CameraFocusTrigger::Idle);
    assert(!focus.expireTap(state, 6999));
    assert(focus.expireTap(state, 7000));
    assert(!state.tapAfActive && !focus.request(std::nullopt).afRegion);
    assert(focus.request(std::nullopt).trigger == CameraFocusTrigger::Cancel);
    assert(!focus.expireTap(state, 8000));
    const auto afterCancel = focus.planTap(state, geometry(), {0.5f, 0.5f});
    assert(afterCancel && afterCancel->cancelFirst);  // Pending CANCEL still needs an ordered new START.
    focus.reset(state);
    assert(focus.request(std::nullopt).trigger == CameraFocusTrigger::Idle);
    assert(!focus.request(std::nullopt).afRegion && !focus.expireTap(state, 100000));
    state.capabilities.tapAfSupported = false;
    assert(!focus.planTap(state, geometry(), {0.5f, 0.5f}));
}

void lockedTapAndModeCleanup() {
    CameraFocusControls focus;
    auto state = controls();
    assert(focus.requestMode(state, FocusControlMode::LockedAuto, 1));
    // No tap scan ran: nothing to cancel before the first locked tap.
    auto locked = focus.planTap(state, geometry(), {0.5f, 0.5f});
    assert(locked && !locked->cancelFirst);
    focus.acceptTap(state, *locked, 100);
    assert(!focus.expireTap(state, 1000000));
    assert(focus.requestMode(state, FocusControlMode::Manual, 2));
    assert(!state.tapAfActive && !focus.request(std::nullopt).afRegion && !focus.expireTap(state, 1000000));
    // Leaving the live tap for MF cancels its scan once (the HAL holds its lens position until then).
    assert(focus.request(std::nullopt).trigger == CameraFocusTrigger::Cancel);
    assert(focus.finishTrigger());
    assert(focus.requestMode(state, FocusControlMode::Continuous, 3));
    assert(focus.request(std::nullopt).trigger == CameraFocusTrigger::Idle);
    // Leaving a live tap for AF-C cancels its scan.
    assert(focus.requestMode(state, FocusControlMode::LockedAuto, 4));
    focus.acceptTap(state, *focus.planTap(state, geometry(), {0.5f, 0.5f}), 100);
    assert(focus.requestMode(state, FocusControlMode::Continuous, 5));
    assert(focus.request(std::nullopt).trigger == CameraFocusTrigger::Cancel);
    focus.finishTrigger();
    const auto tap = focus.planTap(state, geometry(), {0.5f, 0.5f});
    focus.acceptTap(state, *tap, 100);
    focus.clearTap(state);
    assert(!state.tapAfActive && !focus.expireTap(state, 1000000));
}

void tapLeavesManualFocus() {
    CameraFocusControls focus;
    auto state = controls();
    assert(focus.requestManualFocus(state, 1.0f, 1));
    assert(state.focusMode == FocusControlMode::Manual);
    const auto tap = focus.planTap(state, geometry(), {0.3f, 0.6f});
    assert(tap);
    focus.acceptTap(state, *tap, 100);
    assert(state.focusMode == FocusControlMode::Continuous && state.tapAfActive);
    assert(focus.request(std::nullopt).afRegion == tap->region);
    assert(focus.expireTap(state, 4100) && !state.tapAfActive);
}

// vivo-gated routes: leaving a tap for MF or AF-C neither cancels AF nor drops
// the tap's region (either crashes the provider after a tap scan).
void heldTapRegionOutlivesTheTap() {
    CameraFocusControls focus;
    auto state = controls();
    state.capabilities.tapAfHoldsUntilNextTap = true;
    const auto tap = focus.planTap(state, geometry(), {0.3f, 0.6f});
    assert(tap);
    focus.acceptTap(state, *tap, 100);
    assert(focus.finishTrigger());
    assert(focus.requestManualFocus(state, 0.5f, 2));
    assert(state.focusMode == FocusControlMode::Manual && !state.tapAfActive);
    auto request = focus.request(std::nullopt);
    assert(request.trigger == CameraFocusTrigger::Idle && request.afRegion == tap->region);
    assert(focus.requestMode(state, FocusControlMode::Continuous, 3));
    request = focus.request(std::nullopt);
    assert(request.trigger == CameraFocusTrigger::Idle && request.afRegion == tap->region);
}

void faceHysteresisAndTapOwnership() {
    CameraFocusControls focus;
    auto state = controls();
    auto g = geometry();
    state.faceDetections = {FaceDetection{0.4f, 0.4f, 0.2f, 0.2f, 80}};
    assert(focus.steerFaces(state, &g, true) == FaceFocusChange::Updated);
    assert(focus.request(std::nullopt).trigger == CameraFocusTrigger::Idle);  // Face tracking never starts a trigger.
    const auto initial = focus.request(std::nullopt).afRegion;
    state.faceDetections.front().x += 0.01f;
    assert(focus.steerFaces(state, &g, true) == FaceFocusChange::None);
    assert(focus.request(std::nullopt).afRegion == initial);
    state.faceDetections.front().x += 0.03f;
    assert(focus.steerFaces(state, &g, true) == FaceFocusChange::Updated);
    state.faceDetections.clear();
    assert(focus.steerFaces(state, &g, true) == FaceFocusChange::Cleared);
    assert(!focus.request(std::nullopt).afRegion);
    assert(focus.steerFaces(state, &g, true) == FaceFocusChange::None);
    state.faceDetections = {FaceDetection{0.4f, 0.4f, 0.2f, 0.2f, 80}};
    const auto tap = focus.planTap(state, g, {0.2f, 0.2f});
    focus.acceptTap(state, *tap, 100);
    assert(focus.steerFaces(state, &g, true) == FaceFocusChange::None);
    assert(focus.request(std::nullopt).afRegion == tap->region);
    focus.expireTap(state, 4100);
    assert(focus.steerFaces(state, &g, true) == FaceFocusChange::Updated);
    assert(focus.requestMode(state, FocusControlMode::Manual, 1));
    assert(focus.steerFaces(state, &g, true) == FaceFocusChange::None);
    assert(!focus.request(std::nullopt).afRegion);
    focus.reset(state);
    state.focusMode = FocusControlMode::Continuous;
    assert(focus.steerFaces(state, nullptr, true) == FaceFocusChange::None);
    assert(focus.steerFaces(state, &g, false) == FaceFocusChange::None);
    state.capabilities.maxAfRegions = 0;
    assert(focus.steerFaces(state, &g, true) == FaceFocusChange::None);
    // vivo-gated routes keep tap AF but never steer to faces (provider crash).
    state.capabilities.maxAfRegions = 1;
    state.capabilities.faceAfSteering = false;
    assert(focus.steerFaces(state, &g, true) == FaceFocusChange::None);
    assert(!focus.request(std::nullopt).afRegion);
}

void eyeTargetAndFallback() {
    CameraFocusControls focus;
    auto state = controls();
    auto g = geometry();
    FaceDetection face{0.4f, 0.4f, 0.2f, 0.2f, 80};
    face.id = 7;
    face.eyes[0] = std::array<float, 2>{0.45f, 0.46f};
    face.eyes[1] = std::array<float, 2>{0.55f, 0.46f};
    state.faceDetections = {face};
    assert(focus.steerFaces(state, &g, true) == FaceFocusChange::Updated);
    assert(state.faceDetections[0].afTarget && state.faceDetections[0].afEye == face.eyes[0]);
    const auto eyeRegion = *focus.afRegion();
    const auto faceRegion = *faceFocusRegion(g, face);
    assert(eyeRegion[2] - eyeRegion[0] < faceRegion[2] - faceRegion[0]);
    // Ranking changes do not switch identities.
    auto other = face;
    other.id = 8;
    other.score = 99;
    state.faceDetections = {other, face};
    assert(focus.steerFaces(state, &g, true) == FaceFocusChange::None);
    assert(!state.faceDetections[0].afTarget && state.faceDetections[1].afTarget);
    // Eye movement must update even when the face rectangle stays still.
    state.faceDetections[1].eyes[0] = std::array<float, 2>{0.47f, 0.46f};
    assert(focus.steerFaces(state, &g, true) == FaceFocusChange::Updated);
    state.faceDetections[1].eyes[0].reset();
    assert(focus.steerFaces(state, &g, true) == FaceFocusChange::Updated);
    assert(state.faceDetections[1].afEye == face.eyes[1]);
    state.faceDetections[1].eyes = {};
    assert(focus.steerFaces(state, &g, true) == FaceFocusChange::Updated);
    assert(!state.faceDetections[1].afEye && state.faceDetections[1].afTarget);
    assert(focus.afRegion() == faceRegion);
    const auto tap = focus.planTap(state, g, {0.2f, 0.2f});
    focus.acceptTap(state, *tap, 100);
    focus.steerFaces(state, &g, true);
    assert(!state.faceDetections[1].afTarget && !state.faceDetections[1].afEye);
    assert(focus.afRegion() == tap->region);
}

void smallEyeMotionAndSwitch() {
    CameraFocusControls focus;
    auto state = controls();
    auto g = geometry();
    g.activeArray = g.preCorrectionActiveArray = {0, 0, 8000, 6000, true};
    FaceDetection face{.4f, .4f, .02f, .03f, 90};
    face.id = 1;
    face.eyes[0] = std::array<float, 2>{.405f, .41f};
    state.faceDetections = {face};
    assert(focus.steerFaces(state, &g, true) == FaceFocusChange::Updated);
    state.faceDetections[0].eyes[0] = std::array<float, 2>{.409f, .41f};
    assert(focus.steerFaces(state, &g, true) == FaceFocusChange::Updated);
    assert((*focus.afRegion())[2] >= 3272);
    // A nearby replacement eye must bypass motion hysteresis.
    state.faceDetections[0].eyes[0].reset();
    state.faceDetections[0].eyes[1] = std::array<float, 2>{.4091f, .41f};
    assert(focus.steerFaces(state, &g, true) == FaceFocusChange::Updated);
    assert(state.faceDetections[0].afEye == state.faceDetections[0].eyes[1]);
}

void spotMeteringOwnership() {
    CameraSpotMeteringControls spot;
    auto state = controls();
    auto g = geometry();
    assert(!spot.region(state, &g));
    assert(spot.requestTarget(state, true, {0.5f, 0.5f}));
    assert(*spot.region(state, &g) == (CameraMeteringRegion{538, 1075, 662, 1325, 1000}));
    assert(!spot.region(state, nullptr));
    state.capabilities.maxAeRegions = 0;
    assert(!spot.region(state, &g));
    state.capabilities.maxAeRegions = 1;
    state.exposureMode = ExposureControlMode::ShutterPriority;
    assert(!spot.region(state, &g));
    assert(!spot.requestTarget(state, true, {0, 0}));
    assert(spot.point().x == 0.5f);
    assert(spot.requestTarget(state, false, {std::numeric_limits<float>::quiet_NaN(), 0}));
    assert(!state.spotAeActive);
    state.exposureMode = ExposureControlMode::Auto;
    assert(!spot.requestTarget(state, true, {std::numeric_limits<float>::infinity(), 0}));
    assert(!state.spotAeActive);
    assert(spot.requestTarget(state, true, {-2, 2}));
    assert(spot.point().x == 0 && spot.point().y == 1);
}

void sharedRequestCadence() {
    auto state = controls();
    state.capabilities.halShutterPrioritySupported = true;
    assert(cameraTargetFpsRange(state, false) == (std::array<int32_t, 2>{15, 30}));
    state.autoMinFps = 30;
    assert(!cameraTargetFpsRange(state, false));
    state.exposureMode = ExposureControlMode::ShutterPriority;
    assert(cameraTargetFpsRange(state, true) == (std::array<int32_t, 2>{5, 30}));
    state.autoMinFps = 15;
    assert(cameraTargetFpsRange(state, true) == (std::array<int32_t, 2>{15, 30}));
    auto request = CameraRequestProvenance::from(state, 1);
    assert(request.targetFpsMin == 15 && request.targetFpsMax == 30);  // Actual floor, not raw capability minimum.
    state.capabilities.priorityAeTargetFpsMax = 10;
    assert(cameraTargetFpsRange(state, true) == (std::array<int32_t, 2>{10, 10}));
    state.recordingFps = 24;
    assert(cameraTargetFpsRange(state, true) == (std::array<int32_t, 2>{24, 24}));
    request = CameraRequestProvenance::from(state, 2);
    assert(request.targetFpsMin == 24 && request.targetFpsMax == 24);
    CameraResultState results;
    rawrcam::metadata::FrameMetadataSnapshot frame;
    frame.exposureTimeNs = request.requestedExposureTimeNs;
    frame.sensitivity = request.requestedSensitivity;
    CameraControlResult result;
    result.targetFpsRange = cameraTargetFpsRange(state, true);
    const auto audit = results.observe(state, frame, result, &request, 2, false);
    assert(audit && !audit->fpsMismatch && !audit->fallbackToAuto);
    const auto oldMaxDuration = state.capabilities.maxFrameDurationNs;
    state.capabilities.maxFrameDurationNs = 0;
    assert(cameraBracketFrameDuration(state, 10000000) == 33333333);
    state.capabilities.frameRate = 24;
    assert(cameraBracketFrameDuration(state, 10000000) == 41666666);
    assert(cameraBracketFrameDuration(state, 100000000) == 100000000);
    state.capabilities.maxFrameDurationNs = 50000000;
    assert(cameraBracketFrameDuration(state, 100000000) == 50000000);
    state.capabilities.maxFrameDurationNs = oldMaxDuration;
    state.capabilities.frameRate = 30;
    assert(cameraTargetFpsRange(state, true) == (std::array<int32_t, 2>{30, 30}));
    request = CameraRequestProvenance::from(state, 3);
    assert(request.targetFpsMin == 30 && request.targetFpsMax == 30);
    state.capabilities.frameRate = 0;
    state.recordingFps = 0;
    state.exposureMode = ExposureControlMode::Manual;
    assert(!cameraTargetFpsRange(state, false));
    state.exposureMode = ExposureControlMode::Auto;
    state.capabilities.priorityAeTargetFpsMax = 0;
    assert(cameraTargetFpsRange(state, false) == (std::array<int32_t, 2>{15, 30}));
}

void highRateVideoCadence() {
    auto state = controls();
    state.videoPreviewFps = 60;
    auto& caps = state.capabilities;
    caps.aeTargetFpsRanges = {{15, 30}, {30, 30}};
    state.videoMode = true;
    assert(!cameraSupportsFixedFps(caps, 60));
    assert(!cameraCanTryVideoFps(caps, 60, false));
    assert(cameraCanTryVideoFps(caps, 60, true));
    assert(cameraVideoHint(caps, 60, true) == 60);
    assert(!cameraVideoHint(caps, 30, true));
    assert(!cameraVideoHint(caps, 60, false));
    assert(!cameraCanTryVideoFps(caps, 48, true) && !cameraVideoHint(caps, 48, true));  // No longer offered.
    state.recordingFps = 60;
    state.unlistedVideoFps = cameraVideoHint(caps, 60, true);
    assert(cameraTryVideoRecordIntent(state));
    state.rawrAeActive = true;
    assert(!cameraTryVideoRecordIntent(state));
    caps.frontFacing = true;
    assert(cameraTryVideoRecordIntent(state));
    state.rawrAeActive = false;
    caps.frontFacing = false;
    assert(cameraTargetFpsRange(state, false) == (std::array<int32_t, 2>{60, 60}));
    assert(cameraVideoFramePeriodNs(state, false) == 16'666'666);
    assert(cameraVideoExposureMaxNs(state, false) == 16'466'666);  // The frame duration keeps the full period.
    state.unlistedVideoFps = 0;
    state.recordingFps = 0;
    caps.manualExposureSupported = true;
    assert(cameraCanTryVideoFps(caps, 60, false));
    assert(!cameraCanTryVideoFps(caps, 24, true));
    assert(!cameraTargetFpsRange(state, false));
    state.recordingFps = 60;
    assert(!cameraTargetFpsRange(state, true));
    state.unlistedVideoFps = 60;
    assert(cameraTargetFpsRange(state, false) == (std::array<int32_t, 2>{60, 60}));
    state.recordingFps = 0;
    assert(!cameraTargetFpsRange(state, false));
    state.unlistedVideoFps = 0;

    caps.aeTargetFpsRanges.push_back({30, 60});
    caps.aeTargetFpsRanges.push_back({15, 60});
    assert(!cameraSupportsFixedFps(caps, 60));
    assert(cameraTargetFpsRange(state, false) == (std::array<int32_t, 2>{30, 60}));
    state.recordingFps = 60;
    assert(cameraTargetFpsRange(state, true) == (std::array<int32_t, 2>{30, 60}));
    state.recordingFps = 0;

    caps.aeTargetFpsRanges.push_back({60, 60});
    assert(!cameraVideoHint(caps, 60, true));
    assert(cameraSupportsFixedFps(caps, 60));
    const std::array<int32_t, 2> fast{60, 60};
    for (auto mode : {ExposureControlMode::Auto, ExposureControlMode::Manual,
                      ExposureControlMode::IsoPriority, ExposureControlMode::ShutterPriority}) {
        state.exposureMode = mode;
        for (int recording : {0, 60, 0}) {
            state.recordingFps = recording;
            const auto request = CameraRequestProvenance::from(state, 1);
            assert(request.targetFpsMin == 60 && request.targetFpsMax == 60);
            assert(cameraTargetFpsRange(state, false) == fast);
        }
    }
    state.exposureMode = ExposureControlMode::Auto;
    state.videoMode = false;
    assert(cameraVideoFramePeriodNs(state, true) == 0);
    assert(cameraVideoExposureMaxNs(state, true) == 0);
    assert(cameraTargetFpsRange(state, false) == (std::array<int32_t, 2>{15, 30}));
    state.videoMode = true;
    caps.frameRate = 30;
    assert(cameraVideoFramePeriodNs(state, false) == 0);
    assert(!cameraSupportsFixedFps(caps, 60));
    assert(!cameraCanTryVideoFps(caps, 60, true));
    assert(cameraTargetFpsRange(state, false) == (std::array<int32_t, 2>{30, 30}));
    caps.frameRate = 0;
    caps.exposureTimeMinNs = 17'000'000;
    assert(!cameraSupportsFixedFps(caps, 60));
    assert(!cameraCanTryVideoFps(caps, 60, true));
}

void verifySensorClock() {
    for (uint64_t period : {16'666'667ULL, 20'000'000ULL, 20'833'333ULL, 33'330'677ULL}) {
        CameraVideoRateProbe rate;
        for (int i = 1; i <= 6; ++i) rate.observe(1, i * period);
        assert(rate.locked() == (period < 17'000'000));
    }
    // Long first transition followed by the 14/35 mm and 85 mm periods
    // from the V2454DA diagnostic bundle.
    for (uint64_t period : {16'666'667ULL, 16'668'541ULL}) {
        CameraVideoRateProbe lens;
        uint64_t time = 1'000'000'000;
        lens.observe(1, time);
        lens.observe(1, time += 33'333'333);
        for (int i = 0; i < 3; ++i) lens.observe(1, time += period);
        assert(lens.locked());
    }
    CameraVideoRateProbe probe;
    probe.firstSerial = 10;
    for (int i = 1; i <= 6; ++i) probe.observe(9, i * 16'666'667ULL);
    assert(probe.intervals == 0 && !probe.locked());
    uint64_t now = 1'000'000'000;
    for (int i = 0; i < 10; ++i) probe.observe(10, now += 33'333'333);
    assert(!probe.locked());
    for (int i = 0; i < 5; ++i) probe.observe(11, now += 20'000'000);
    assert(!probe.locked());
    probe.observe(12, now += 16'683'333);
    probe.observe(12, now);
    probe.observe(13, now += 16'683'333);
    assert(!probe.locked());
    probe.observe(14, now += 16'683'333);
    assert(probe.locked());
}

int main() {
    regionGeometry();
    modeAndManualFocus();
    tapLeavesManualFocus();
    heldTapRegionOutlivesTheTap();
    tapSequenceAndExpiry();
    lockedTapAndModeCleanup();
    faceHysteresisAndTapOwnership();
    eyeTargetAndFallback();
    smallEyeMotionAndSwitch();
    spotMeteringOwnership();
    sharedRequestCadence();
    highRateVideoCadence();
    verifySensorClock();
    std::cout << "CAMERA_FOCUS_CONTROLS_PASS\n";
}
