#pragma once

#include <vulkan/vulkan.h>

#include <cstdint>

namespace tonemap {

// These VkFormats describe the bytes in a linear storage buffer, not a VkImage.
inline constexpr bool videoYuv(VkFormat format) {
    return format == VK_FORMAT_G8_B8R8_2PLANE_420_UNORM ||
           format == VK_FORMAT_G10X6_B10X6R10X6_2PLANE_420_UNORM_3PACK16;
}

struct VideoYuvLayout {
    uint32_t yStrideWords = 0, cOffsetWords = 0, cStrideWords = 0, swapUV = 0;

    // The shader writes complete 32-bit words, including at the right edge
    // of an 8-bit crop whose width is even but not a multiple of four.
    bool fits(VkFormat format, uint32_t width, uint32_t height, VkDeviceSize bytes) const {
        if (!videoYuv(format) || !width || !height || ((width | height) & 1u)) return false;
        const uint64_t row = format == VK_FORMAT_G8_B8R8_2PLANE_420_UNORM ? (uint64_t(width) + 3) / 4 : width / 2;
        const uint64_t end = cOffsetWords + uint64_t(height / 2 - 1) * cStrideWords + row;
        return yStrideWords >= row && cStrideWords >= row && uint64_t(height) * yStrideWords <= cOffsetWords &&
               swapUV <= 1 && end <= bytes / 4 && end <= UINT32_MAX;
    }
};
static_assert(sizeof(VideoYuvLayout) == 16);

struct VideoYuvTarget {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceSize bytes = 0;
    VideoYuvLayout layout{};
};

}  // namespace tonemap
