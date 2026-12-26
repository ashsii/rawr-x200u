#include <cassert>
#include <iostream>
#include <string>
#include <vector>

#include "camera/CameraRouting.h"
#include "camera/SessionRecipe.h"
#include "camera/VivoDcg14.h"

using namespace rawrcam::camera;
using namespace rawrcam::camera::vivo_dcg14;

namespace {

// A table as the camera lists it. The rows given replace a plain 10-bit 30 fps mode.
std::vector<int32_t> table(int modes, const std::vector<std::pair<int, SensorMode>>& rows) {
    std::vector<int32_t> values = {modes, 3};
    for (int i = 0; i < modes; ++i) values.insert(values.end(), {4096, 3072, 30});
    for (const auto& [index, mode] : rows) {
        values[2 + index * 3] = int32_t(mode.width);
        values[3 + index * 3] = int32_t(mode.height);
        values[4 + index * 3] = int32_t(mode.fps);
    }
    return values;
}
std::vector<SensorMode> parsed(const std::vector<int32_t>& values) {
    return parseSensorModeTable(values.data(), values.size());
}
// PD2454C_A_17.2.13.3, as Rawr logged it (CAMERA_VENDOR_CHARACTERISTIC), and with the driver patch mounted.
const auto kStock35 = parsed(table(25, {{12, {4096, 2632, 30}}, {5, {4096, 2304, 60}}}));
const auto kStock14 = parsed(table(31, {{10, {4096, 2632, 30}}, {5, {4096, 2304, 60}}}));
const auto kStock85 = parsed(table(39, {{23, {4080, 2616, 30}}, {12, {4080, 2296, 60}}}));
const auto kPatched35 = parsed(table(25, {{12, {4096, 3072, 30}}, {5, {4096, 3072, 60}}}));
const auto kPatched14 = parsed(table(31, {{10, {4096, 3072, 30}}, {5, {4096, 3072, 60}}}));
const auto kPatched85 = parsed(table(39, {{23, {4080, 3072, 30}}, {12, {4080, 3072, 60}}}));

LensRoute lens(const char* id) {
    const auto route = routeForLens(builtInCameraProfile(kProfileId), id);
    assert(route);
    return *route;
}

void parsesOnlyWellFormedTables() {
    assert(kStock35.size() == 25 && kStock35[12].height == 2632 && kStock35[5].fps == 60);
    assert(parseSensorModeTable(nullptr, 10).empty());
    const std::vector<int32_t> shortened = {25, 3, 4096, 3072, 30};
    assert(parsed(shortened).empty());
    const std::vector<int32_t> otherRow = {1, 4, 4096, 3072, 30, 0};
    assert(parsed(otherRow).empty());
    const std::vector<int32_t> none = {0, 3};
    assert(parsed(none).empty());
}

void stockFirmwareKeepsTheOwnRoute() {
    for (const int fps : {0, 24, 30, 60}) {
        assert(!pickReadout("3", kStock35, fps));
        assert(!pickReadout("4", kStock14, fps));
        assert(!pickReadout("5", kStock85, fps));
    }
    assert(!pickReadout("3", {}, 0));
}

void picksTheReadoutForThePhotoOrVideoRate() {
    assert(pickReadout("3", kPatched35, 0)->mode == 12);
    assert(pickReadout("4", kPatched14, 0)->mode == 10);
    assert(pickReadout("5", kPatched85, 0)->mode == 23);
    for (const int fps : {24, 25, 30}) assert(pickReadout("3", kPatched35, fps)->mode == 12);
    for (const int fps : {48, 50, 60}) assert(pickReadout("3", kPatched35, fps)->mode == 5);
    assert(pickReadout("4", kPatched14, 60)->mode == 5);
    assert(pickReadout("5", kPatched85, 60)->mode == 12);
    assert(!pickReadout("3", kPatched35, 120));
    // The front camera and logical ids have no 14-bit readout.
    assert(!pickReadout("1", kPatched35, 0) && !pickReadout("0", kPatched35, 0));
    // The published driver for 15.0.19.7 widens the slow modes only, at 25 fps on the 14 and 35 mm.
    const auto older = parsed(table(25, {{12, {4096, 3072, 25}}, {5, {4096, 2304, 60}}}));
    assert(pickReadout("3", older, 0)->mode == 12 && pickReadout("3", older, 24)->mode == 12);
    assert(!pickReadout("3", older, 30) && !pickReadout("3", older, 60));
}

void eligibleLenses() {
    for (const char* id : {"14", "35", "85"}) assert(lensEligible(lens(id), false) && lensEligible(lens(id), true));
    // 50 / 200 MP lenses: their stills stay full size, their video is 14-bit.
    for (const char* id : {"H14", "Q35", "Q85", "F85"})
        assert(!lensEligible(lens(id), false) && lensEligible(lens(id), true));
    assert(!lensEligible(lens("SELF"), false) && !lensEligible(lens("SELF"), true));

    auto forced = lens("35");
    forced.vendorKeys.push_back({kForceSensorModeTag, CameraKeySetting::Type::Int32, CameraKeySetting::Scope::Session, {2}});
    assert(!lensEligible(forced, false));
    forced.vendorKeys.back().enabled = false;
    assert(lensEligible(forced, false));
    auto raw10 = lens("35");
    raw10.preferredStream.format = rawrcam::geometry::RawPixelFormat::Raw10;
    assert(!lensEligible(raw10, false));
    auto native = lens("35");
    native.cameraApi = CameraApi::Native;
    assert(!lensEligible(native, false));
    auto physical = lens("35");
    physical.physicalCameraId = "3";
    assert(!lensEligible(physical, false));
    auto fixedRate = lens("35");
    fixedRate.frameRate = 30;
    assert(!lensEligible(fixedRate, false));
    auto cropped = lens("35");
    cropped.cropBottom = 8;
    assert(!lensEligible(cropped, false));
}

void appliesTheTestedRecipe() {
    const auto own = lens("14");
    const auto route = applyReadout(own, *pickReadout("4", kPatched14, 0));
    assert(route.lensId == "14" && route.cameraId == "4");
    assert(route.preferredStream.width == 4096 && route.preferredStream.height == 3072);
    assert(effectiveCameraApi(route) == CameraApi::Java && !javaCameraApiConflict(route));
    assert(route.sessionParams == SessionParamsPolicy::Full && route.requestDefaults == RequestDefaults::Minimal);
    assert(route.startupDelayMs == 250 && route.vendorGate == "vivoFullSize");
    assert(route.gateHold == GateHold::UntilClosed && route.workarounds.keepTemplateEntries);
    assert(route.companionSize == std::make_pair(1920u, 1080u) && !route.companionTargeted && !route.companionPrivate);
    assert(route.frameRate == 0 && route.expects14Bit && !own.expects14Bit);
    const std::vector<std::pair<std::string, double>> keys = {
        {"vivo.control.forceSensorMode", 10},
        {"org.codeaurora.qcamera3.sessionParameters.EnableSHDR", 1},
        {"org.codeaurora.qcamera3.sessionParameters.EnableHDRDCGMode", 2},
        {"vivo.control.EnableDCGHDR", 1}};
    assert(route.vendorKeys.size() == keys.size());
    for (size_t i = 0; i < keys.size(); ++i) {
        const auto& key = route.vendorKeys[i];
        assert(key.enabled && key.tag == keys[i].first && key.values == std::vector<double>{keys[i].second});
        assert(key.type == CameraKeySetting::Type::Int32 && key.scope == CameraKeySetting::Scope::SessionAndRequest);
    }
    for (const bool capture : {false, true}) {
        const auto levels = staticLevelsForStream(route, capture);
        assert(levels && levels->blackRggb[0] == 1024.0f && levels->white == 16368.0f);
    }
    assert(staticLevelsForStream(applyReadout(lens("85"), *pickReadout("5", kPatched85, 0)), false)->white == 16382.0f);
    // The lens keeps what belongs to it.
    assert(route.distortion.has_value() == own.distortion.has_value() && route.distortion);
    assert(route.exposure.extended == own.exposure.extended && route.exposure.isoMax == own.exposure.isoMax);
    // The companion is configured, never dropped by a recovery path, and gets no request.
    const auto recipe = resolveSessionRecipe(route, RecipeInputs{false, false});
    assert(recipe.companion && !recipe.companion->detach && !recipe.companion->targeted);
}

void fullSizeLensRecordsLikeThePlainOne() {
    for (const auto& [full, plain, camera, modes] :
         {std::tuple{"Q35", "35", "3", &kPatched35}, std::tuple{"H14", "14", "4", &kPatched14},
          std::tuple{"F85", "85", "5", &kPatched85}}) {
        const auto a = applyReadout(lens(full), *pickReadout(camera, *modes, 60));
        const auto b = applyReadout(lens(plain), *pickReadout(camera, *modes, 60));
        assert(!a.photoStream && !a.separatePhotoSession && !requiresStillExposureGuard(a) && !photoOutputDngOnly(a));
        assert(!a.colourOrder && a.photoSensorLayoutBlock == 1 && !a.photoReduced && !a.photoPhaseFit);
        assert(a.vendorKeys.size() == b.vendorKeys.size() && a.vendorKeys[0].values == b.vendorKeys[0].values);
        assert(staticLevelsForStream(a, true)->white == staticLevelsForStream(b, true)->white);
        assert(a.preferredStream.width == b.preferredStream.width && a.preferredStream.height == b.preferredStream.height);
    }
}

void aFailedStartFallsBackThenRetriesOnce() {
    ReadoutHealth h;
    assert(h.allowed("3/12"));
    h.begin("3/12", 1);
    assert(h.configureRejected(1) && !h.configureRejected(1));
    assert(!h.allowed("3/12") && h.allowed("3/5"));
    h.userRetry();
    assert(h.allowed("3/12"));
    h.begin("3/12", 2);
    assert(h.deviceFailed(2, 100));
    h.userRetry();
    assert(!h.allowed("3/12"));  // The second failure is final for this process.
    h.forgetAll();
    assert(h.allowed("3/12"));
}

void silenceAndFailedFramesCount() {
    ReadoutHealth h;
    h.begin("4/10", 1);
    assert(!h.tick(1, 1'000'000));  // Not configured yet: opening the camera is not the readout's time.
    h.configured(1, 1000, 500'000'000);
    assert(!h.tick(1, 1000 + ReadoutHealth::kFirstFrameMs + 999));
    assert(!h.tick(2, 1'000'000));
    assert(h.tick(1, 1000 + ReadoutHealth::kFirstFrameMs + 1000));
    assert(!h.allowed("4/10"));

    ReadoutHealth failing;
    failing.begin("4/10", 1);
    assert(!failing.captureFailed(1, 0) && !failing.captureFailed(1, 0));  // One frame, several callbacks.
    assert(!failing.captureFailed(1, 1));
    assert(failing.captureFailed(1, 2));
}

void aSettledSessionIsLeftToTheOrdinaryRecovery() {
    ReadoutHealth h;
    h.begin("5/23", 7);
    h.configured(7, 0, 0);
    h.firstFrame(7, 500);
    assert(!h.tick(7, 1'000'000) && !h.captureFailed(7, 1) && !h.captureFailed(7, 2) && !h.captureFailed(7, 3));
    assert(!h.deviceFailed(7, 500 + ReadoutHealth::kSettleMs));
    assert(h.allowed("5/23"));
    // Lost right after the first frame: the readout itself is the suspect.
    h.begin("5/23", 8);
    h.firstFrame(8, 500);
    assert(h.deviceFailed(8, 1500) && !h.allowed("5/23"));
}

void tenBitFramesSwitchItOff() {
    ReadoutHealth h;
    h.begin("3/12", 1);
    for (int i = 1; i < ReadoutHealth::kTenBitFramesToReject; ++i) assert(!h.sampled(1, 1023));
    assert(!h.depthConfirmed(1));
    assert(h.sampled(1, 400));
    h.userRetry();
    assert(!h.allowed("3/12"));

    ReadoutHealth good;
    good.begin("3/12", 1);
    assert(!good.sampled(1, 0) && !good.sampled(1, 1100));
    assert(good.depthConfirmed(1));
    for (int i = 0; i < 20; ++i) assert(!good.sampled(1, 0));
    assert(good.reject(1) && !good.allowed("3/12"));  // e.g. 60 fps was not reached
}

}  // namespace

int main() {
    parsesOnlyWellFormedTables();
    stockFirmwareKeepsTheOwnRoute();
    picksTheReadoutForThePhotoOrVideoRate();
    eligibleLenses();
    appliesTheTestedRecipe();
    fullSizeLensRecordsLikeThePlainOne();
    aFailedStartFallsBackThenRetriesOnce();
    silenceAndFailedFramesCount();
    aSettledSessionIsLeftToTheOrdinaryRecovery();
    tenBitFramesSwitchItOff();
    std::cout << "vivo_dcg14_test passed\n";
}
