#include "color/FlickerDetector.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

#include "color/RawrAutoExposure.h"

namespace {
using namespace rawrcam::color::rawr_ae;
constexpr double kPi = 3.14159265358979323846;

enum class Motion { Tripod, Handheld, Pan, Subjects };

// Row means of a textured scene through a rolling shutter under a pulsing lamp.
struct Scene {
    double fps = 30.0, readoutMs = 12.0, depth = 0.0, lampHz = 100.0;
    Motion motion = Motion::Tripod;
    double lightEv = 0.0;
    bool upwards = false;  // rows read bottom to top
    std::mt19937 rng;
    std::normal_distribution<double> normal{0.0, 1.0};
    std::vector<double> texture = std::vector<double>(4096);
    double tremor = 0.0;
    std::uint64_t frame = 0;

    explicit Scene(unsigned seed) : rng(seed) {
        double slow = 0.0, middle = 0.0, fine = 0.0;
        for (auto& t : texture) {  // about +-1 EV, hard edges included
            slow += (normal(rng) - slow) * 0.004;
            middle += (normal(rng) - middle) * 0.03;
            fine += (normal(rng) - fine) * 0.3;
            t = slow * 18.0 + middle * 4.0 + fine * 0.6;
        }
    }
    double at(double y) const {
        y = std::fmod(y * 1024.0 + 40960.0, 4096.0);
        const auto i = std::size_t(y);
        return texture[i] + (texture[(i + 1) % 4096] - texture[i]) * (y - double(i));
    }
    // One frame through the detector.
    FlickerDetector::Guard step(FlickerDetector& detector, double shutterNs, bool recording = false) {
        const double t = double(frame++) / fps + 20e-6 * normal(rng), shutter = shutterNs * 1e-9;
        double position = 0.0;
        if (motion != Motion::Tripod) {
            tremor += 0.25 * normal(rng);
            position = 0.008 * std::sin(2 * kPi * 0.9 * t) + 0.004 * std::sin(2 * kPi * 2.3 * t) +
                       0.0012 * std::sin(2 * kPi * 9.0 * t + tremor);
        }
        if (motion == Motion::Pan) position += 0.35 * t;
        constexpr std::size_t kRows = FlickerDetector::kRows;
        const double logExposure = std::log2(shutterNs * 800.0);
        float rows[kRows];
        for (std::size_t r = 0; r < kRows; ++r) {
            const double y = (double(r) + 0.5) / double(kRows);
            double v = 0.0;
            for (int k = 0; k < 4; ++k) v += 0.25 * at(position + (double(r) + 0.25 * k) / double(kRows));
            if (motion == Motion::Subjects)
                for (int k = 0; k < 3; ++k)
                    v += 0.12 * std::sin(2 * kPi * (0.4 + 0.9 * k) * t + double(r / 8 * 3 + std::size_t(k)) * 1.7);
            const double read = t + (upwards ? 1.0 - y : y) * readoutMs * 1e-3;
            const double x = kPi * lampHz * shutter;
            v += std::log2(1.0 + depth * std::sin(x) / x * std::cos(2 * kPi * lampHz * (read + shutter / 2) + 1.0));
            rows[r] = float(v + lightEv + logExposure - 40.0 + 0.003 * normal(rng));
        }
        return detector.update({rows, 129600, std::uint64_t(1e9 + t * 1e9), shutterNs, logExposure}, recording);
    }
};

struct Outcome {
    double foundAfter = -1.0;
    float depth = 0.0f;
};
Outcome watch(Scene scene, double shutterMs, double seconds) {
    FlickerDetector detector;
    const auto frames = std::uint64_t(seconds * scene.fps);
    while (scene.frame < frames) {
        const auto g = scene.step(detector, shutterMs * 1e6, true);
        if (g.active) {
            assert(g.changed && !g.probing);
            return {double(scene.frame) / scene.fps, g.measured.depth};
        }
    }
    return {};
}

// Auto at 60 fps in the dark: what the solver makes of the detector's word.
std::int64_t shutterFor(const FlickerDetector::Guard& g) {
    SolveRequest r;
    r.limits = Limits{50, 12800, 12800, 36'260, 16'466'666, 8'333'333, 2.0f};
    r.exposure = 16'666'666.0 * 12800.0 * 4.0;
    r.flickerPeriodNs = FlickerDetector::kPeriodNs;
    r.flickerSnap = !g.active ? FlickerSnap::Near : g.probing ? FlickerSnap::Probe : FlickerSnap::Whole;
    return solve(r).shutterNs;
}

struct Loop {
    Scene scene;
    FlickerDetector detector;
    FlickerDetector::Guard guard;
    int probes = 0, turnedOff = 0;
    double probing = 0.0;
    explicit Loop(unsigned seed) : scene(seed) {}
    // Runs up to `seconds`; stops early once active equals `until`. Returns the time taken.
    double run(double seconds, bool recording, int until = -1) {
        const auto frames = std::uint64_t(seconds * scene.fps);
        for (std::uint64_t n = 0; n < frames; ++n) {
            const auto before = guard;
            guard = scene.step(detector, double(shutterFor(before)), recording);
            probes += guard.probing && !before.probing;
            probing += guard.probing ? 1.0 / scene.fps : 0.0;
            turnedOff += before.active && !guard.active;
            assert(!recording || !guard.probing);
            if (until >= 0 && guard.active == (until == 1)) return double(n + 1) / scene.fps;
        }
        return seconds;
    }
};
}  // namespace

int main() {
    const Motion motions[] = {Motion::Tripod, Motion::Handheld, Motion::Pan, Motion::Subjects};
    struct Shot { double fps, shutterMs; };
    // A lamp is found quickly, with its depth, whatever the camera does.
    for (const auto motion : motions)
        for (const auto& shot : {Shot{30.0, 16.467}, Shot{30.0, 5.0}, Shot{60.0, 8.333}, Shot{60.0, 16.467}})
            for (unsigned seed = 1; seed <= 6; ++seed) {
                Scene s(seed);
                s.fps = shot.fps;
                s.depth = 0.3;
                s.motion = motion;
                const auto o = watch(s, shot.shutterMs, 3.0);
                assert(o.foundAfter > 0.0 && o.foundAfter < 1.5);
                assert(std::abs(o.depth - 0.3f) < 0.09f);
            }
    // Any readout time, either way up.
    for (const double readout : {5.0, 8.0, 16.0, 25.0})
        for (const bool upwards : {false, true}) {
            Scene s(3);
            s.depth = 0.3;
            s.readoutMs = readout;
            s.upwards = upwards;
            const auto o = watch(s, 16.467, 3.0);
            assert(o.foundAfter > 0.0 && std::abs(o.depth - 0.3f) < 0.05f);
        }
    // No lamp, one too faint to show, and 60 Hz mains (its bands stand still): nothing is found.
    struct Light { double depth, hz; };
    for (const auto motion : motions)
        for (const auto& light : {Light{0.0, 100.0}, Light{0.03, 100.0}, Light{0.5, 120.0}})
            for (const auto& shot : {Shot{30.0, 16.467}, Shot{60.0, 8.333}, Shot{24.0, 35.0}})
                for (unsigned seed = 1; seed <= 4; ++seed) {
                    Scene s(seed);
                    s.fps = shot.fps;
                    s.depth = light.depth;
                    s.lampHz = light.hz;
                    s.motion = motion;
                    assert(watch(s, shot.shutterMs, 10.0).foundAfter < 0.0);
                }
    // Whole periods hide the lamp: no finding either way.
    {
        Scene s(5);
        s.depth = 0.5;
        assert(watch(s, 10.0, 5.0).foundAfter < 0.0);
    }
    // Viewfinder: on with the lamp, off without it, and never off in between.
    for (const auto motion : motions)
        for (unsigned seed = 1; seed <= 3; ++seed) {
            Loop loop(seed);
            loop.scene.motion = motion;
            loop.run(5.0, false);
            assert(!loop.guard.active && shutterFor(loop.guard) == 16'466'666);
            loop.scene.depth = 0.4;
            assert(loop.run(3.0, false, 1) < 2.0);
            assert(shutterFor(loop.guard) == 10'000'000);
            loop.run(120.0, false);
            assert(loop.guard.active && loop.turnedOff == 0);
            // Looks again now and then, less and less often: 4, 8, 16, then every 32 s.
            assert(loop.probes >= 4 && loop.probes <= 7 && loop.probing < 0.05 * 120.0);
            // The lamp goes out and takes light with it: noticed at once, not at the next look.
            loop.scene.depth = 0.0;
            loop.scene.lightEv = -2.0;
            assert(loop.run(40.0, false, 0) < 8.0);
            assert(shutterFor(loop.guard) == 16'466'666);
        }
    // Same light level, only steady now: found out at the next look.
    {
        Loop loop(2);
        loop.scene.depth = 0.4;
        loop.run(30.0, false);
        loop.scene.depth = 0.0;
        assert(loop.guard.active && loop.run(40.0, false, 0) < 36.0);
    }
    // Recording: may turn on, never looks again, stays on until the clip ends.
    {
        Loop loop(4);
        loop.scene.motion = Motion::Handheld;
        loop.run(4.0, true);
        assert(!loop.guard.active);
        loop.scene.depth = 0.4;
        assert(loop.run(3.0, true, 1) < 2.0);
        loop.scene.depth = 0.0;
        loop.scene.lightEv = -2.0;
        loop.run(60.0, true);
        assert(loop.guard.active && loop.probes == 0);
        assert(loop.run(40.0, false, 0) < 8.0);
    }
    // A probe under way ends when recording starts; another lens keeps the finding but looks first.
    {
        Loop loop(6);
        loop.scene.depth = 0.4;
        assert(loop.run(3.0, false, 1) < 2.0);
        while (!loop.guard.probing) loop.run(1.0 / 30.0, false);
        loop.run(1.0, true);
        assert(loop.guard.active && !loop.guard.probing);
        loop.detector.restart();
        loop.run(2.0 / 30.0, false);
        assert(loop.guard.active && loop.guard.probing);
        loop.detector.reset();
        loop.scene.depth = 0.0;
        loop.run(1.0, false);
        assert(!loop.guard.active);
    }
    // Bright light needs no probe: shutters under a period see the lamp directly.
    {
        Scene s(7);
        s.depth = 0.4;
        FlickerDetector d;
        FlickerDetector::Guard g;
        for (int i = 0; i < 60; ++i) g = s.step(d, 4e6);
        assert(g.active && !g.probing);
        s.depth = 0.0;
        for (int i = 0; i < 60; ++i) {
            g = s.step(d, 4e6);
            assert(!g.probing);
        }
        assert(!g.active);
    }
    // Nothing usable in, nothing out.
    {
        FlickerDetector d;
        assert(!d.update({}, false).active);
        assert(d.measure().verdict == FlickerDetector::Verdict::Unknown);
    }
    std::puts("flicker_detector_test OK");
}
