#pragma once

#include <array>
#include <iomanip>
#include <istream>
#include <limits>
#include <ostream>
#include <string>

#include "camera/CameraWhiteBalanceControls.h"
#include "camera/ExposureIntent.h"

namespace rawrcam::camera {

struct WhiteBalanceIntent {
    WhiteBalanceControlMode mode = WhiteBalanceControlMode::Auto;
    int32_t temperatureK = 5200;
    int32_t tint = 0;

    void remember(const CameraControlState& state) {
        mode = state.whiteBalanceMode;
        if (mode == WhiteBalanceControlMode::ManualTempTint) {
            temperatureK = state.requestedWhiteBalanceTemperatureK;
            tint = state.requestedWhiteBalanceTint;
        }
    }

    void restore(CameraControlState& state) const {
        state.whiteBalanceMode = whiteBalanceModeSupported(state.capabilities, mode) ? mode : WhiteBalanceControlMode::Auto;
        state.requestedWhiteBalanceTemperatureK = temperatureK;
        state.requestedWhiteBalanceTint = tint;
        // A saved temperature/tint is not relative to another mode or sensor's AWB entry.
        state.hasManualWhiteBalanceEntryGains = false;
        state.manualWbFallbackFrames = 0;
    }
};

struct CaptureControlIntent {
    ExposureIntent exposure;
    WhiteBalanceIntent whiteBalance;
};

// Stable on-disk order: rear Photo, rear Video, front Photo, front Video.
// Physical lenses, renamed profiles and alternate sensor modes share the same settings.
class CaptureControlMemory {
   public:
    CaptureControlIntent& forCapture(bool front, bool video) { return slots_[(front ? 2 : 0) + (video ? 1 : 0)]; }

    void write(std::ostream& out) const {
        out << "capture-controls-v2\n" << std::setprecision(std::numeric_limits<double>::max_digits10);
        for (const auto& [exposure, wb] : slots_) {
            out << static_cast<int>(exposure.mode) << ' ' << exposure.shutterNs << ' ' << exposure.angle.value_or(0)
                << ' ' << exposure.iso << ' ' << exposure.ev << ' ' << static_cast<int>(wb.mode)
                << ' ' << wb.temperatureK << ' ' << wb.tint << '\n';
        }
    }

    bool read(std::istream& in) {
        std::string version;
        if (!(in >> version) || (version != "exposure-v1" && version != "capture-controls-v2")) return false;
        const bool hasWhiteBalance = version == "capture-controls-v2";
        // Reject partial or invalid files without altering any of the current choices.
        std::array<CaptureControlIntent, 4> loaded{};
        for (auto& [exposure, wb] : loaded) {
            int mode;
            double angle;
            if (!(in >> mode >> exposure.shutterNs >> angle >> exposure.iso >> exposure.ev) ||
                mode < 0 || mode > static_cast<int>(ExposureControlMode::IsoPriority) ||
                exposure.shutterNs < 0 || exposure.iso < 0 || !std::isfinite(exposure.ev) ||
                !std::isfinite(angle) || angle < 0 || angle > 360) return false;
            exposure.mode = static_cast<ExposureControlMode>(mode);
            if (angle > 0) exposure.angle = angle;
            if (hasWhiteBalance) {
                int wbMode;
                if (!(in >> wbMode >> wb.temperatureK >> wb.tint) ||
                    wbMode < static_cast<int>(WhiteBalanceControlMode::Auto) ||
                    wbMode > static_cast<int>(WhiteBalanceControlMode::ManualTempTint) ||
                    wb.temperatureK < 2000 || wb.temperatureK > 10000 || wb.tint < -50 || wb.tint > 50) return false;
                wb.mode = static_cast<WhiteBalanceControlMode>(wbMode);
            }
        }
        slots_ = loaded;
        return true;
    }

   private:
    std::array<CaptureControlIntent, 4> slots_{};
};

}  // namespace rawrcam::camera
