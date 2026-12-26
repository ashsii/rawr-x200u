#include <cassert>
#include <cstdint>

#include "video/VideoCadence.h"
#include "tonemap/VideoYuv.h"

using namespace rawrcam::video;

int main() {
    // Both full-width sensors and a partial 8x8 crop, with padded rows.
    for (auto format : {VK_FORMAT_G8_B8R8_2PLANE_420_UNORM, VK_FORMAT_G10X6_B10X6R10X6_2PLANE_420_UNORM_3PACK16}) {
        for (uint32_t width : {4096u, 4080u, 3840u, 1920u, 1442u}) {
            constexpr uint32_t height = 3072;
            const uint32_t row = format == VK_FORMAT_G8_B8R8_2PLANE_420_UNORM ? (width + 3) / 4 : width / 2;
            tonemap::VideoYuvLayout layout{row + 8, (row + 8) * height, row + 12, 0};
            const uint64_t size = 4ull * (layout.cOffsetWords + layout.cStrideWords * (height / 2 - 1) + row);
            assert(layout.fits(format, width, height, size));
            layout.swapUV = 1;
            assert(layout.fits(format, width, height, size));
            assert(!layout.fits(format, width, height, size - 1));
            assert(!layout.fits(format, width - 1, height, size));
            assert(!layout.fits(format, width, height - 1, size));
            assert(!layout.fits(VK_FORMAT_R8G8B8A8_UNORM, width, height, size));
            --layout.cOffsetWords;
            assert(!layout.fits(format, width, height, size));
            ++layout.cOffsetWords;
            layout.cStrideWords = row - 1;
            assert(!layout.fits(format, width, height, size));
        }
    }
    for (int fps : {24, 30, 60}) {
        for (int interval : {1, fps / 2, fps, 2 * fps}) assert(validVideoCadence(fps, interval));
        int64_t lastSlot = -1;
        // An hour on the sensor clock: no cumulative drift or false gaps.
        for (int64_t i = 0; i <= 3600 * fps; ++i) {
            const auto timestamp = snapVideoElapsedUs(i * 1'000'000 / fps, fps, lastSlot);
            assert(lastSlot == i);
            if (i % fps == 0) assert(timestamp == i / fps * 1'000'000);
        }
    }
    assert(!validVideoCadence(48, 48));  // No longer offered.
    assert(!validVideoCadence(60, 121));
    assert(!validVideoCadence(60, 0));
    assert(!validVideoCadence(30, 120));
    assert(!validVideoCadence(120, 120));
    int64_t slot = -1;
    assert(snapVideoElapsedUs(0, 60, slot) == 0);
    assert(snapVideoElapsedUs(1, 60, slot) == 16'667);
    assert(snapVideoElapsedUs(50'000, 60, slot) == 50'000);

    uint64_t lastMonitor = 0;
    for (uint64_t i = 0; i < 60; ++i) {
        const uint64_t now = 1'000'000'000 + i * 1'000'000'000 / 60;
        const bool skip = skipFastVideoMonitor(lastMonitor, now);
        assert(skip == (i % 2 == 1));
        if (!skip) lastMonitor = now;
    }
    assert(!skipFastVideoMonitor(lastMonitor, lastMonitor + 33'333'333));
}
