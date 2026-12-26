#include <cassert>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>

#include "camera/CameraCadencePolicy.h"
#include "camera/CameraControlSerialization.h"
#include "camera/CaptureControlMemory.h"
#include "camera/TapFocusPolicy.h"

using namespace rawrcam::camera;
constexpr int64_t kMinNs = 100000;
constexpr int64_t kMaxNs = 1000000000;

void angleIntent() {
    CameraCadencePolicy policy;
    assert(policy.shutterChoices(kMinNs, kMaxNs).empty());
    assert(!policy.selectShutterAngle(180, kMinNs, kMaxNs));
    policy.setVideoMode(true, 24);
    const auto choices = policy.shutterChoices(kMinNs, kMaxNs);
    assert(choices.size() == 12);
    assert(choices.front().exposureTimeNs == kMinNs && choices.back().degrees == 360);
    assert(choices[9].exposureTimeNs == 20833333);
    assert(choices.back().exposureTimeNs == 41466666);
    assert(policy.selectShutterAngle(270, kMinNs, kMaxNs));
    assert(policy.heldExposure(10000000, kMinNs, kMaxNs) == 31250000);
    policy.setVideoMode(true, 30);
    assert(policy.shutterAngle() == 270);
    assert(policy.heldExposure(31250000, kMinNs, kMaxNs) == 25000000);
    policy.setVideoMode(true, 24);
    assert(policy.heldExposure(25000000, kMinNs, kMaxNs) == 31250000);
    policy.setRecordingFps(60);
    assert(policy.heldExposure(31250000, kMinNs, kMaxNs) == 12500000);
    policy.setPhotoFloor(10);
    policy.setVideoMode(true, 30);
    assert(policy.heldExposure(12500000, kMinNs, kMaxNs) == 12500000);
    policy.setRecordingFps(0);
    assert(policy.heldExposure(12500000, kMinNs, kMaxNs) == 25000000);
    policy.setVideoMode(false, 30);
    assert(!policy.shutterAngle());
    assert(policy.previewFloor() == 10);
    assert(policy.heldExposure(800000000, kMinNs, kMaxNs) == 800000000);
}

void angleLegality() {
    CameraCadencePolicy policy;
    policy.setVideoMode(true, 30);
    policy.bindShutter(16000000, kMinNs, kMaxNs);
    assert(policy.shutterAngle() == 180);
    assert(!policy.selectShutterAngle(std::numeric_limits<double>::quiet_NaN(), kMinNs, kMaxNs));
    assert(!policy.selectShutterAngle(std::numeric_limits<double>::infinity(), kMinNs, kMaxNs));
    assert(!policy.selectShutterAngle(-1, kMinNs, kMaxNs));
    assert(!policy.selectShutterAngle(361, kMinNs, kMaxNs));
    assert(!policy.selectShutterAngle(100, kMinNs, kMaxNs));
    assert(policy.shutterAngle() == 180);  // rejected input keeps accepted intent
    const auto bounded = policy.shutterChoices(10000000, 20000000);
    assert(bounded.size() == 3 && bounded[0].exposureTimeNs == 10000000 && bounded[1].degrees == 135 && bounded[2].degrees == 180);
    assert(!policy.selectShutterAngle(360, 10000000, 20000000));
    assert(!policy.selectShutterAngle(45, 10000000, 20000000));
    assert(policy.shutterChoices(40000000, kMaxNs).empty());  // minimum exceeds frame period
    policy.bindShutter(40000000, 40000000, kMaxNs);
    assert(!policy.shutterAngle());
    assert(policy.heldExposure(40000000, 40000000, kMaxNs) == 40000000);
    assert(policy.shutterChoices(0, kMaxNs).empty());
    assert(policy.shutterChoices(20, 10).empty());
    policy.setVideoMode(true, 0);
    assert(policy.videoFps() == 30);
    policy.bindShutter(1000000000, kMinNs, kMaxNs);
    assert(policy.shutterAngle() == 360);
    policy.clearShutterAngle();
    assert(policy.heldExposure(1000000000, kMinNs, kMaxNs) == 33133333);
    assert(policy.selectShutterAngle(180, kMinNs, kMaxNs));
    policy.setVideoMode(true, 60);
    // A held angle outside a new sensor range moves to a legal native choice.
    assert(policy.resolveHeldExposure(16666666, 10000000, kMaxNs) == 10000000);
    assert(policy.shutterAngle() == 216);
}

// A shutter as long as the frame made the sensor drop from 60 to 59.44 fps.
// 14/35 mm needed 0.156 ms between exposures, the most of any lens.
void readoutMargin() {
    for (int fps : {24, 25, 30, 60}) {
        const int64_t period = 1000000000 / fps;
        const int64_t longest = longestVideoExposureNs(period);
        assert(longest + 156000 < period && longest > period * 98 / 100);
        CameraCadencePolicy policy;
        policy.setVideoMode(true, fps);
        for (int recording : {0, fps}) {
            policy.setRecordingFps(recording);
            const auto choices = policy.shutterChoices(kMinNs, kMaxNs);
            assert(choices.back().degrees == 360 && choices.back().exposureTimeNs == longest);
            assert(choices[choices.size() - 2].degrees == 270);
            assert(choices[choices.size() - 2].exposureTimeNs == static_cast<int64_t>(1000000000.0 / fps * 0.75));
            assert(policy.capExposure(period) == longest && policy.capExposure(longest) == longest);
            policy.bindShutter(period, kMinNs, kMaxNs);  // A shutter saved by an older version.
            assert(policy.shutterAngle() == 360 && policy.heldExposure(period, kMinNs, kMaxNs) == longest);
        }
    }
    assert(longestVideoExposureNs(0) == 0);
    CameraCadencePolicy photo;
    assert(photo.capExposure(1000000000) == 1000000000);
}

void fastAngles() {
    CameraCadencePolicy policy;
    policy.setVideoMode(true, 30);
    for (double angle : {22.5, 11.25, 5.625, 2.8125, 1.40625}) {
        assert(policy.selectShutterAngle(angle, kMinNs, kMaxNs));
        assert(policy.heldExposure(0, kMinNs, kMaxNs) ==
               static_cast<int64_t>((1000000000.0 / 30) * (angle / 360)));
    }
    const auto fastest = policy.shutterChoices(123457, kMaxNs).front();
    assert(policy.selectShutterAngle(fastest.degrees, 123457, kMaxNs));
    assert(policy.heldExposure(0, 123457, kMaxNs) == 123457);
    policy.setVideoMode(true, 60);
    assert(policy.resolveHeldExposure(123457, 123457, kMaxNs) == 123457);
    const auto duplicate = policy.shutterChoices(520833, kMaxNs);
    assert(duplicate[0].exposureTimeNs == 520833);
    assert(duplicate[1].exposureTimeNs > 520833);
}

void exposureAcrossLensesAndCaptureModes() {
    CameraCadencePolicy cadence;
    CameraControlState state;
    auto& caps = state.capabilities;
    caps.exposureTimeMinNs = kMinNs;
    caps.exposureTimeMaxNs = kMaxNs;
    caps.sensitivityMin = 50;
    caps.sensitivityMax = 6400;
    caps.manualExposureSupported = caps.shutterPrioritySupported = caps.isoPrioritySupported = true;
    caps.evStepNumerator = 1;
    caps.evStepDenominator = 3;
    caps.evMinSteps = -12;
    caps.evMaxSteps = 12;

    CaptureControlMemory memory;
    auto& photo = memory.forCapture(false, false).exposure;
    auto& video = memory.forCapture(false, true).exposure;
    state.exposureMode = ExposureControlMode::ShutterPriority;
    state.requestedExposureTimeNs = 10000000;  // 1/100 s
    photo.selectMode(state, cadence);
    photo.ev = 1.0;
    caps.exposureTimeMaxNs = 5000000;
    caps.evStepDenominator = 6;
    photo.restore(state, cadence);
    assert(state.requestedExposureTimeNs == 5000000 && state.requestedEvSteps == 6);
    // Adding an ISO lock on this lens must not replace the original shutter with the clamp.
    state.exposureMode = ExposureControlMode::Manual;
    state.requestedSensitivity = 800;
    photo.selectMode(state, cadence);
    caps.exposureTimeMaxNs = kMaxNs;
    caps.sensitivityMax = 400;
    photo.restore(state, cadence);
    assert(state.requestedExposureTimeNs == 10000000 && state.requestedSensitivity == 400);

    cadence.setVideoMode(true, 24);
    video.restore(state, cadence);
    assert(state.exposureMode == ExposureControlMode::Auto && state.requestedEvSteps == 0);
    state.exposureMode = ExposureControlMode::ShutterPriority;
    assert(cadence.selectShutterAngle(180, kMinNs, kMaxNs));
    state.requestedExposureTimeNs = 20833333;
    video.selectMode(state, cadence);
    caps.shutterPrioritySupported = false;
    video.restore(state, cadence);
    assert(state.exposureMode == ExposureControlMode::Auto);
    caps.shutterPrioritySupported = true;
    video.restore(state, cadence);
    assert(state.exposureMode == ExposureControlMode::ShutterPriority && cadence.shutterAngle() == 180);

    cadence.setVideoMode(false, 30);
    caps.sensitivityMax = 6400;
    photo.restore(state, cadence);
    assert(state.exposureMode == ExposureControlMode::Manual && !cadence.shutterAngle());
    assert(state.requestedExposureTimeNs == 10000000 && state.requestedSensitivity == 800);
    // Double-tapping SS in M releases the shutter but keeps ISO locked.
    state.exposureMode = ExposureControlMode::IsoPriority;
    photo.selectMode(state, cadence);
    photo.restore(state, cadence);
    assert(photo.shutterNs == 0 && state.exposureMode == ExposureControlMode::IsoPriority);
    assert(state.requestedSensitivity == 800);
    cadence.setVideoMode(true, 30);
    video.restore(state, cadence);
    assert(cadence.shutterAngle() == 180 && state.requestedExposureTimeNs == 16666666);
}

void savedExposureByFacingAndMode() {
    CaptureControlMemory memory;
    CameraCadencePolicy cadence;
    CameraControlState state;
    state.capabilities.shutterPrioritySupported = true;
    state.capabilities.exposureTimeMinNs = kMinNs;
    state.capabilities.exposureTimeMaxNs = kMaxNs;
    const auto selectShutter = [&](bool front, bool video, int64_t ns) {
        cadence.setVideoMode(video, 30);
        state.exposureMode = ExposureControlMode::ShutterPriority;
        state.requestedExposureTimeNs = 16666666;  // Metered value at the start of a drag.
        auto& slot = memory.forCapture(front, video).exposure;
        slot.selectMode(state, cadence);
        if (video) cadence.bindShutter(ns, kMinNs, kMaxNs);
        state.requestedExposureTimeNs = ns;
        slot.rememberShutter(state, cadence);
    };
    selectShutter(false, false, 10000000);  // Rear Photo: 1/100 s
    selectShutter(false, true, 8333333);   // 90 degrees at 30 fps
    selectShutter(true, false, 5000000);
    selectShutter(true, true, 4166666);    // 45 degrees at 30 fps
    memory.forCapture(true, false).exposure.ev = -1.0 / 3;
    std::stringstream stored;
    memory.write(stored);
    CaptureControlMemory reopened;
    assert(reopened.read(stored));
    std::istringstream truncated("exposure-v1\n0 0 0 0 0\n");
    assert(!reopened.read(truncated));
    cadence.setVideoMode(false, 30);
    for (const auto* lens : {"main", "tele", "wide", "another-profile"}) {
        state.capabilities.lensId = lens;
        state.exposureMode = ExposureControlMode::Auto;
        state.requestedExposureTimeNs = 2000000;
        reopened.forCapture(false, false).exposure.restore(state, cadence);
        assert(state.exposureMode == ExposureControlMode::ShutterPriority && state.requestedExposureTimeNs == 10000000);
    }
    // Double-tapping SS resets this group only and must survive a cold start.
    state.exposureMode = ExposureControlMode::Auto;
    reopened.forCapture(false, false).exposure.selectMode(state, cadence);
    std::stringstream reset;
    reopened.write(reset);
    assert(memory.read(reset));
    const auto& rearPhoto = memory.forCapture(false, false).exposure;
    const auto& rearVideo = memory.forCapture(false, true).exposure;
    const auto& frontPhoto = memory.forCapture(true, false).exposure;
    const auto& frontVideo = memory.forCapture(true, true).exposure;
    assert(rearPhoto.mode == ExposureControlMode::Auto && rearPhoto.shutterNs == 0);
    assert(rearVideo.angle == 90 && rearVideo.shutterNs == 8333333);
    assert(frontPhoto.shutterNs == 5000000 && frontPhoto.ev == -1.0 / 3);
    assert(frontVideo.angle == 45 && frontVideo.shutterNs == 4166666);
}

void upgradeExposureStore() {
    CaptureControlMemory memory;
    std::istringstream legacy("exposure-v1\n"
                              "1 10000000 0 400 0\n"
                              "2 16666666 180 0 0\n"
                              "0 0 0 0 1\n"
                              "3 0 0 800 -1\n");
    assert(memory.read(legacy));
    assert(memory.forCapture(false, false).exposure.shutterNs == 10000000);
    assert(memory.forCapture(false, true).exposure.angle == 180);
    assert(memory.forCapture(true, false).exposure.ev == 1);
    assert(memory.forCapture(true, true).exposure.iso == 800);
    for (bool front : {false, true}) {
        for (bool video : {false, true}) {
            assert(memory.forCapture(front, video).whiteBalance.mode == WhiteBalanceControlMode::Auto);
        }
    }
}

void tapFocus() {
    TapFocusPolicy policy;
    assert(!policy.shouldClear(100000));
    policy.acceptedTap(true, 100);
    assert(!policy.shouldClear(4099));
    assert(policy.shouldClear(4100));
    assert(!policy.shouldClear(4200));
    policy.acceptedTap(true, 5000);
    policy.acceptedTap(true, 8000);  // retap replaces deadline
    assert(!policy.shouldClear(9000));
    assert(!policy.shouldClear(11999));
    assert(policy.shouldClear(12000));
    policy.acceptedTap(true, 13000);
    policy.acceptedTap(false, 14000);  // locked AF does not auto-clear
    assert(!policy.shouldClear(100000));
    policy.acceptedTap(true, 100000);
    policy.clear();  // explicit clear / mode change / session retirement
    assert(!policy.shouldClear(104000));
}

CameraControlState snapshot() {
    CameraCadencePolicy policy;
    policy.setVideoMode(true, 24);
    policy.selectShutterAngle(270, kMinNs, kMaxNs);
    CameraControlState state;
    state.capabilities.cameraId = "0";
    state.capabilities.lensId = "main";
    state.videoMode = policy.videoMode();
    state.videoPreviewFps = policy.videoFps();
    state.tapAfActive = true;
    state.focusRequestId = 42;
    state.spotAeActive = true;
    state.requestedShutterAngleDegrees = policy.shutterAngle();
    state.shutterAngleChoices = policy.shutterChoices(kMinNs, kMaxNs);
    state.requestedExposureTimeNs = policy.heldExposure(10000000, kMinNs, kMaxNs);
    return state;
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--snapshot") {
        std::cout << serializeCameraControlState(snapshot());
        return 0;
    }
    angleIntent();
    angleLegality();
    fastAngles();
    readoutMargin();
    exposureAcrossLensesAndCaptureModes();
    savedExposureByFacingAndMode();
    upgradeExposureStore();
    tapFocus();
    std::cout << "CAMERA_INTERACTION_POLICY_PASS\n";
}
