#pragma once

#include <algorithm>
#include <cstdint>

namespace rawrcam::video {

inline constexpr bool validVideoCadence(int fps, int intraFrames) {
    return (fps == 24 || fps == 30 || fps == 60) && intraFrames >= 1 && intraFrames <= std::max(60, 2 * fps);
}

inline int64_t videoTimeSlot(int64_t elapsedUs, int fps) {
    return (std::max<int64_t>(0, elapsedUs) * fps + 500'000) / 1'000'000;
}

// Round the absolute frame position, not the period: repeated 16,666 us
// intervals would insert a spurious gap after about 208 seconds at 60 fps.
// Preserve real gaps and advance at least one slot on jitter or reordering.
inline int64_t snapVideoElapsedUs(int64_t elapsedUs, int fps, int64_t& lastSlot) {
    const int64_t slot = videoTimeSlot(elapsedUs, fps);
    lastSlot = std::max(lastSlot + 1, slot);
    return (lastSlot * 1'000'000 + fps / 2) / fps;
}

// At 60 fps spend the monitor pass on alternate frames. Use sensor time so
// a late or missing frame doesn't cost another refresh (25 ms is 1.5 frames).
inline constexpr bool skipFastVideoMonitor(uint64_t previousNs, uint64_t currentNs) {
    return previousNs != 0 && currentNs > previousNs && currentNs - previousNs < 25'000'000;
}

}  // namespace rawrcam::video
