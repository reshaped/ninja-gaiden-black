#pragma once

#include "content/xpr.h"

namespace ngb::content
{

struct Image {
    uint32_t width;
    uint32_t height;
    std::vector<uint8_t> rgba;
};

// palette entries are Xbox A8R8G8B8 words in little-endian order
Image texture_image(const XprResource &texture,
                    std::span<const std::byte> palette = {}, unsigned level = 0,
                    unsigned face = 0);

} // namespace ngb::content
