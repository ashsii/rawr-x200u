#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace rawrcam::color::rawr_ae {

// Finds 50 Hz mains flicker for rawr AE's Auto anti-flicker.
//
// Lamps on 50 Hz mains pulse at 100 Hz. A rolling shutter reads each row a
// little later, so the pulse is a wave over the rows that moves from frame to
// frame by a step the sensor timestamps give exactly. Row averages of recent
// frames are fitted at that one frequency. The scene itself, a pan and shake
// are not at it; shake that is (hand tremor is near the 10 Hz alias) moves the
// rows together, a standing wave and not a travelling one.
//
// The result is the lamp's own depth (0..1 of the light), whatever part of it
// the shutter averages out. A shutter of whole periods averages out all of it,
// and 60 Hz mains stand still at 24/30/60 fps: the fit then has nothing to go
// on and says so (Unknown), it never reports "none".
class FlickerDetector {
   public:
    static constexpr std::size_t kRows = 64;
    static constexpr std::int64_t kPeriodNs = 10'000'000;

    struct Frame {
        const float* rowLogEv = nullptr;  // kRows mean log2 lumas, top to bottom
        std::uint32_t samples = 0;        // identifies the meter's geometry
        std::uint64_t timestampNs = 0;
        double shutterNs = 0.0;
        double logExposure = 0.0;  // log2(shutter x ISO) the frame got
    };
    enum class Verdict { Unknown, Clear, Flicker };
    struct Measurement {
        Verdict verdict = Verdict::Unknown;
        float depth = 0.0f;  // fitted lamp depth
        float noise = 0.0f;  // the same fit beside the mains frequency
        float bands = 0.0f;  // what the shutters used leave of the depth
    };
    struct Guard {
        bool active = false;   // keep the shutter at whole periods
        bool probing = false;  // ... but slightly off them, to look again
        bool changed = false;  // active changed with this frame
        Measurement measured;
    };

    // Significant: the lamp is this deep and the shutters used leave bands of
    // 1%. Below kClearDepth no shutter of 10 ms or more leaves 1.6%.
    static constexpr float kFlickerDepth = 0.08f, kVisibleBands = 0.01f, kClearDepth = 0.07f;
    // How far a finding must stand out from what the scene does beside the
    // mains frequency: over all frames, over the first few, and to act at once.
    static constexpr float kMargin = 4.0f, kEarlyMargin = 6.0f, kSureMargin = 8.0f;
    // A wave running over the rows has little of the opposite one in it; shake has as much.
    static constexpr float kOpposite = 0.4f;

    // One metered frame. Recording never looks again: what is found stays on
    // until the clip ends.
    Guard update(const Frame& f, bool recording) noexcept {
        Guard g;
        if (!f.rowLogEv || !f.timestampNs || !(f.shutterNs > 0.0) || !std::isfinite(f.logExposure)) return guard(g);
        if (active_ && recording) {
            // Nothing to decide, nothing to spend.
            if (count_ || probing_) restart();
            nextProbeNs_ = f.timestampNs + interval_;
            return guard(g);
        }
        push(f);
        const auto now = f.timestampNs;
        // Other light (a lamp switched off, a walk outside) is worth a look
        // before the interval is over.
        if (active_ && !probing_ && std::abs(lightNow() - lightEv_) > kOtherLightEv)
            nextProbeNs_ = std::min(nextProbeNs_, lookedNs_ + kFirstProbeNs);
        if (active_ && !probing_ && blind(f.shutterNs) && now >= nextProbeNs_) {
            probing_ = true;
            probeEndNs_ = now + kProbeNs;
        }
        const bool due = ++sinceFit_ >= kFitEvery;
        // Whole periods with no probe running: there is nothing to see.
        if (due && sensitive_ >= kEarlyFrames) {
            sinceFit_ = 0;
            g.measured = measure();
            const bool full = count_ == kFrames;
            // A finding close to the margin must hold for a second fit.
            const bool found = g.measured.verdict == Verdict::Flicker;
            const bool sure = g.measured.depth >= kSureMargin * g.measured.noise || seen_;
            seen_ = found;
            if (found && sure) {
                g.changed = !active_;
                if (!active_ || probing_) backOff(now);
                active_ = true;
            } else if (g.measured.verdict == Verdict::Clear && full && active_) {
                g.changed = true;
                active_ = probing_ = false;
                interval_ = kFirstProbeNs;
            }
        }
        if (probing_ && now >= probeEndNs_) backOff(now);
        return guard(g);
    }

    // Forgets the frames, not the finding: another lens is still in the same light.
    void restart() noexcept {
        forget();
        probing_ = false;
        interval_ = kFirstProbeNs;
        nextProbeNs_ = 0;
    }
    void reset() noexcept {
        restart();
        active_ = false;
    }

    // Share of the lamp's depth a shutter leaves in the picture, signed.
    static double leftover(double shutterNs) noexcept {
        const double x = kPi * shutterNs / double(kPeriodNs);
        return x < 1e-6 ? 1.0 : std::sin(x) / x;
    }

    // Fits the frames held now.
    [[nodiscard]] Measurement measure() const noexcept {
        Measurement m;
        if (count_ < kEarlyFrames) return m;
        const std::uint64_t last = frames_[(next_ + kFrames - 1) % kFrames].timestampNs;
        const std::uint64_t first = frames_[(next_ + kFrames - count_) % kFrames].timestampNs;
        const double span = double(last - first) * 1e-9;
        if (!(span > 0.0)) return m;
        const Fit mains = fit(kRippleHz, first, span);
        if (!mains.valid) return m;
        // Two and a half resolution steps away on each side: the scene's own
        // movement at the mains frequency lies between them.
        const double beside = 2.5 / span;
        const Fit below = fit(kRippleHz - beside, first, span), above = fit(kRippleHz + beside, first, span);
        const bool full = count_ == kFrames;
        if (full ? !below.valid && !above.valid : !below.valid || !above.valid) return m;
        const auto weights = rowWeights(below, above);
        const Peak peak = strongestWave(mains, weights);
        const double lower = below.valid ? strongestWave(below, weights).depth : 0.0;
        const double upper = above.valid ? strongestWave(above, weights).depth : 0.0;
        m.depth = float(peak.depth);
        m.noise = float(!above.valid ? lower : !below.valid ? upper : std::sqrt(lower * upper));
        m.bands = float(peak.depth * mains.leftover);
        const float margin = full ? kMargin : kEarlyMargin;
        if (m.depth >= kFlickerDepth && m.bands >= kVisibleBands && m.depth >= margin * m.noise &&
            peak.opposite <= kOpposite * peak.depth)
            m.verdict = Verdict::Flicker;
        else if (full && m.depth < kClearDepth && m.noise < kClearDepth)
            m.verdict = Verdict::Clear;
        return m;
    }

   private:
    static constexpr double kPi = 3.14159265358979323846;
    static constexpr double kRippleHz = 100.0;
    static constexpr std::size_t kFrames = 24, kEarlyFrames = 12, kFitEvery = 4;
    // Leaves under 2% of the lamp: no use fitting.
    static constexpr double kBlind = 0.02;
    static constexpr std::uint64_t kProbeNs = 1'500'000'000, kFirstProbeNs = 4'000'000'000, kLastProbeNs = 32'000'000'000;
    static constexpr double kOtherLightEv = 1.0;
    // Bands over the frame's height: a quarter to four (2.5 to 40 ms readout).
    static constexpr std::size_t kSlopes = 16;

    struct Slot {
        std::array<float, kRows> rows;
        std::uint64_t timestampNs;
        double leftover, middleNs, logExposure, lightEv;
        bool sensitive;
    };
    struct Fit {
        bool valid = false;
        double leftover = 0.0;  // rms over the frames fitted
        std::array<float, kRows> re{}, im{};
    };
    struct Peak {
        double depth = 0.0, opposite = 0.0;
    };
    struct Waves {
        std::array<std::array<float, kRows>, kSlopes> c, s;
    };
    static const Waves& waves() noexcept {
        static const Waves table = [] {
            Waves w;
            for (std::size_t k = 0; k < kSlopes; ++k)
                for (std::size_t r = 0; r < kRows; ++r) {
                    const double a = 2.0 * kPi * 0.25 * double(k + 1) * (double(r) + 0.5) / double(kRows);
                    w.c[k][r] = float(std::cos(a));
                    w.s[k][r] = float(std::sin(a));
                }
            return w;
        }();
        return table;
    }
    static bool blind(double shutterNs) noexcept { return std::abs(leftover(shutterNs)) < kBlind; }

    Guard guard(Guard g) const noexcept {
        g.active = active_;
        g.probing = probing_;
        return g;
    }
    void backOff(std::uint64_t now) noexcept {
        if (std::abs(lightNow() - lightEv_) > kOtherLightEv) interval_ = kFirstProbeNs;
        lightEv_ = lightNow();
        lookedNs_ = now;
        probing_ = false;
        nextProbeNs_ = now + interval_;
        interval_ = std::min(interval_ * 2, kLastProbeNs);
    }
    // Scene light of the latest frame: its rows, exposure taken out.
    [[nodiscard]] double lightNow() const noexcept { return frames_[(next_ + kFrames - 1) % kFrames].lightEv; }
    void forget() noexcept {
        count_ = next_ = sensitive_ = sinceFit_ = 0;
        seen_ = false;
    }
    void push(const Frame& f) noexcept {
        if (count_ > 0) {
            const Slot& p = frames_[(next_ + kFrames - 1) % kFrames];
            // Another geometry, a gap or a jump in exposure: the rows no longer compare.
            if (f.samples != samples_ || f.timestampNs <= p.timestampNs || f.timestampNs - p.timestampNs > 250'000'000 ||
                std::abs(f.logExposure - p.logExposure) > 0.25)
                forget();
        }
        samples_ = f.samples;
        Slot& s = frames_[next_];
        if (count_ == kFrames && s.sensitive) --sensitive_;
        float light = 0.0f;
        for (std::size_t r = 0; r < kRows; ++r) light += (s.rows[r] = float(double(f.rowLogEv[r]) - f.logExposure));
        s.lightEv = double(light) / double(kRows);
        s.timestampNs = f.timestampNs;
        s.logExposure = f.logExposure;
        s.middleNs = 0.5 * f.shutterNs;
        s.leftover = leftover(f.shutterNs);
        s.sensitive = std::abs(s.leftover) >= kBlind;
        if (s.sensitive) ++sensitive_;
        next_ = (next_ + 1) % kFrames;
        count_ = std::min(count_ + 1, kFrames);
    }

    // Least squares, Hann weighted, over the frames held: every row is an
    // offset with a slow drift plus the lamp at `hz` as its shutter saw it.
    // The weights are the same for all rows, so a row costs two dot products.
    Fit fit(double hz, std::uint64_t firstNs, double span) const noexcept {
        constexpr std::size_t N = 5;
        std::array<std::array<double, N>, kFrames> basis;
        std::array<double, kFrames> weight;
        double a[N][N + 2] = {}, total = 0.0, sum = 0.0;
        for (std::size_t i = 0; i < count_; ++i) {
            const Slot& s = at(i);
            const double t = double(s.timestampNs - firstNs) * 1e-9, u = 2.0 * t / span - 1.0;
            const double turns = hz * (t + s.middleNs * 1e-9);
            const double phase = 2.0 * kPi * (turns - std::floor(turns));
            basis[i] = {1.0, u, u * u, s.leftover * std::cos(phase), s.leftover * std::sin(phase)};
            weight[i] = 0.54 + 0.46 * std::cos(kPi * u);
            total += weight[i] * s.leftover * s.leftover;
            sum += weight[i];
            for (std::size_t r = 0; r < N; ++r)
                for (std::size_t c = 0; c < N; ++c) a[r][c] += weight[i] * basis[i][r] * basis[i][c];
        }
        const double lamp = a[3][3] + a[4][4];
        if (!(lamp > 0.0)) return {};
        a[3][N] = a[4][N + 1] = 1.0;
        // The normal matrix is symmetric positive definite: elimination needs no
        // pivoting. A lamp column the offset and drift already explain has no
        // pivot left (bands that stand still).
        for (std::size_t p = 0; p < N; ++p) {
            if (!(a[p][p] > (p < 3 ? 1e-9 : 0.02 * lamp))) return {};
            for (std::size_t r = 0; r < N; ++r) {
                if (r == p) continue;
                const double q = a[r][p] / a[p][p];
                for (std::size_t c = p; c < N + 2; ++c) a[r][c] -= q * a[p][c];
            }
        }
        Fit out;
        out.valid = true;
        out.leftover = std::sqrt(total / sum);
        for (std::size_t i = 0; i < count_; ++i) {
            double x = 0.0, y = 0.0;
            for (std::size_t r = 0; r < N; ++r) {
                x += a[r][N] / a[r][r] * basis[i][r];
                y += a[r][N + 1] / a[r][r] * basis[i][r];
            }
            const float px = float(x * weight[i]), py = float(y * weight[i]);
            const auto& rows = at(i).rows;
            for (std::size_t r = 0; r < kRows; ++r) {
                out.re[r] += px * rows[r];
                out.im[r] += py * rows[r];
            }
        }
        return out;
    }
    // A row with a hard edge in it jumps with every shake. What each row does
    // beside the mains frequency says how far to trust it at that frequency.
    static std::array<float, kRows> rowWeights(const Fit& below, const Fit& above) noexcept {
        std::array<float, kRows> power{}, smooth{};
        for (std::size_t r = 0; r < kRows; ++r)
            power[r] = below.re[r] * below.re[r] + below.im[r] * below.im[r] + above.re[r] * above.re[r] +
                       above.im[r] * above.im[r];
        for (std::size_t r = 0; r < kRows; ++r) {
            const std::size_t from = r < 2 ? 0 : r - 2, to = std::min(kRows, r + 3);
            for (std::size_t i = from; i < to; ++i) smooth[r] += power[i];
            smooth[r] /= float(to - from);
        }
        auto sorted = smooth;
        std::nth_element(sorted.begin(), sorted.begin() + kRows / 2, sorted.end());
        const float typical = sorted[kRows / 2] + 1e-12f;
        float sum = 0.0f;
        for (auto& w : smooth) sum += (w = 1.0f / (w + typical));
        for (auto& w : smooth) w /= sum;
        return smooth;
    }
    static Peak strongestWave(const Fit& f, const std::array<float, kRows>& weights) noexcept {
        // The strongest wave over the rows, and the one running the other way.
        const Waves& w = waves();
        double best = -1.0, other = 0.0;
        for (std::size_t k = 0; k < kSlopes; ++k) {
            float rc = 0.0f, rs = 0.0f, ic = 0.0f, is = 0.0f;
            for (std::size_t r = 0; r < kRows; ++r) {
                const float c = weights[r] * w.c[k][r], s = weights[r] * w.s[k][r];
                rc += f.re[r] * c;
                rs += f.re[r] * s;
                ic += f.im[r] * c;
                is += f.im[r] * s;
            }
            const double down = std::hypot(rc + is, ic - rs), up = std::hypot(rc - is, ic + rs);
            if (std::max(down, up) > best) {
                best = std::max(down, up);
                other = std::min(down, up);
            }
        }
        constexpr double kLn2 = 0.69314718055994530942;  // log2 ripple to a share of the light
        return {best * kLn2, other * kLn2};
    }
    // i-th oldest frame held.
    [[nodiscard]] const Slot& at(std::size_t i) const noexcept {
        return frames_[(next_ + kFrames - count_ + i) % kFrames];
    }

    std::array<Slot, kFrames> frames_{};
    std::size_t count_ = 0, next_ = 0, sensitive_ = 0, sinceFit_ = 0;
    std::uint32_t samples_ = 0;
    std::uint64_t interval_ = kFirstProbeNs, nextProbeNs_ = 0, probeEndNs_ = 0, lookedNs_ = 0;
    double lightEv_ = 0.0;
    bool active_ = false, probing_ = false, seen_ = false;
};

}  // namespace rawrcam::color::rawr_ae
