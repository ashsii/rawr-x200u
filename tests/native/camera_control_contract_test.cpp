#include "camera/CameraControlSerialization.h"
#include "camera/CameraCadencePolicy.h"
#include "camera/CameraAePriority.h"
#include <cassert>
#include <string>

static void highRateContract() {
    using namespace rawrcam::camera;
    CameraControlState state{};
    CameraCadencePolicy cadence;
    state.videoMode = true;
    state.capabilities.exposureTimeMinNs = 36'260;
    state.capabilities.exposureTimeMaxNs = 33'024'215'041;
    // Neither the measured camera cadence nor the exposure result should be
    // replaced by the selected rate.
    state.unlistedVideoFps = 60;
    state.appliedRawFps = 60;
    state.measuredViewfinderFps = 59.9375;
    state.appliedExposureTimeNs = 2'777'775;
    for (const auto fps : {30, 60}) {
        cadence.setVideoMode(true, fps);
        cadence.setRecordingFps(fps);
        state.videoPreviewFps = cadence.videoFps();
        state.recordingFps = fps;
        state.shutterAngleChoices = cadence.shutterChoices(
            state.capabilities.exposureTimeMinNs, state.capabilities.exposureTimeMaxNs);
        const auto json = serializeCameraControlState(state);
        // A full-frame shutter leaves the sensor its readout margin.
        const auto longest = std::to_string(fps == 30 ? 33'133'333 : 16'466'666);
        assert(json.find("\"videoPreviewFps\":" + std::to_string(fps) + ",") != std::string::npos);
        assert(json.find("\"recordingFps\":" + std::to_string(fps) + ",") != std::string::npos);
        assert(json.find("\"recordingExposureLimitNs\":" + longest + ",") != std::string::npos);
        assert(json.find("\"degrees\":360,\"exposureTimeNs\":" + longest + "}") != std::string::npos);
        assert(json.find("\"appliedExposureTimeNs\":2777775,") != std::string::npos);
        assert(json.find("\"appliedRawFps\":60,") != std::string::npos);
        assert(json.find("\"measuredViewfinderFps\":59.9375") != std::string::npos);
    }
}

static void deviceShutterPriorityContract() {
    using namespace rawrcam::camera;
    CameraControlState state{};
    state.exposureMode = ExposureControlMode::ShutterPriority;
    state.capabilities.manualExposureSupported = true;
    // Manual sensor support alone does not mean Device AE can own ISO in S.
    assert(camera2_priority::forRequest(state) == camera2_priority::kOff);
    state.capabilities.halShutterPrioritySupported = true;
    assert(camera2_priority::forRequest(state) == camera2_priority::kSensorExposureTimePriority);
    assert(!camera2_priority::usesRawrPair(state));
}

int main() {
    highRateContract();
    deviceShutterPriorityContract();
    rawrcam::camera::CameraControlState s{};
    s.capabilities.generation = 7;
    s.capabilities.cameraId = "5";
    s.capabilities.lensId = "tele";
    s.capabilities.profileLenses = {{"tele", "D85", "5", ""}, {"crop", "Z170", "0", "5"}};
    s.capabilities.sensitivityMin = 50;
    s.capabilities.sensitivityMax = 6400;
    s.capabilities.exposureTimeMinNs = 100000;
    s.capabilities.exposureTimeMaxNs = 30000000000LL;
    s.capabilities.evMinSteps = -6;
    s.capabilities.evMaxSteps = 6;
    s.capabilities.evStepNumerator = 1;
    s.capabilities.evStepDenominator = 3;
    s.capabilities.tapAfSupported = true;
    s.capabilities.manualFocusSupported = true;
    s.capabilities.minimumFocusDistance = 10.0f;
    s.requestedSensitivity = 200;
    s.requestedExposureTimeNs = 10000000;
    s.appliedSensitivity = 196;
    s.appliedExposureTimeNs = 9999992;
    s.appliedPostRawSensitivityBoost = 150;
    s.appliedRawFps = 30.0;
    s.measuredViewfinderFps = 29.85;
    const std::string json = rawrcam::camera::serializeCameraControlState(s);
    assert(json.find("\"generation\":7") != std::string::npos);
    assert(json.find("\"frontFacing\":false") != std::string::npos);
    s.capabilities.frontFacing = true;
    assert(rawrcam::camera::serializeCameraControlState(s).find("\"frontFacing\":true") != std::string::npos);
    assert(json.find("\"cameraId\":\"5\"") != std::string::npos);
    assert(json.find(R"({"id":"tele","label":"D85","cameraId":"5","physicalCameraId":""})") != std::string::npos);
    assert(json.find(R"({"id":"crop","label":"Z170","cameraId":"0","physicalCameraId":"5"})") != std::string::npos);
    assert(json.find("\"appliedSensitivity\":196") != std::string::npos);
    assert(json.find("\"appliedPostRawSensitivityBoost\":150") != std::string::npos);
    assert(json.find("\"appliedRawFps\":30") != std::string::npos);
    assert(json.find("\"measuredViewfinderFps\":29.85") != std::string::npos);
    assert(json.find("\"tapAfSupported\":true") != std::string::npos);
    assert(json.find("rawAutoExposure") == std::string::npos);
    // A refused lens profile is reported, quotes and all, and is empty otherwise.
    assert(json.find("\"profileError\":\"\"") != std::string::npos);
    s.capabilities.profileError = "invalid \"opMode\" for lens X";
    const std::string refused = rawrcam::camera::serializeCameraControlState(s);
    assert(refused.find("\"profileError\":\"invalid \\\"opMode\\\" for lens X\"") != std::string::npos);
    return 0;
}
