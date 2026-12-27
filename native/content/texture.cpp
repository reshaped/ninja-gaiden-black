#include "content/texture.h"

#include <algorithm>
#include <array>
#include <bit>
#include <string>

namespace ngb::content
{
namespace
{

using Pixel = std::array<uint8_t, 4>;

struct Format {
    unsigned code;
    unsigned bytes; // per texel, or per DXT block
    bool linear;
    bool compressed;
};

Format format(Record header, unsigned code)
{
    // map each linear code to its swizzled counterpart in d3d8types.h
    switch (code) {
    case 0x10:
        return {2, 2, true, false};
    case 0x11:
        return {5, 2, true, false};
    case 0x12:
        return {6, 4, true, false};
    case 0x13:
        return {0, 1, true, false};
    case 0x17:
        return {0x28, 2, true, false};
    case 0x37:
        return {0x27, 2, true, false};
    case 0x1b:
        return {1, 1, true, false};
    case 0x1c:
        return {3, 2, true, false};
    case 0x1d:
        return {4, 2, true, false};
    case 0x1e:
        return {7, 4, true, false};
    case 0x1f:
        return {0x19, 1, true, false};
    case 0x20:
        return {0x1a, 2, true, false};
    case 0x3f:
        return {0x3a, 4, true, false};
    case 0x40:
        return {0x3b, 4, true, false};
    case 0x41:
        return {0x3c, 4, true, false};
    case 0:
    case 1:
    case 0x0b:
    case 0x19:
        return {code, 1, false, false};
    case 2:
    case 3:
    case 4:
    case 5:
    case 0x1a:
    case 0x27:
    case 0x28:
        return {code, 2, false, false};
    case 6:
    case 7:
    case 0x3a:
    case 0x3b:
    case 0x3c:
        return {code, 4, false, false};
    case 0x0c:
        return {code, 8, false, true};
    case 0x0e:
    case 0x0f:
        return {code, 16, false, true};
    default:
        header.fail(12, "unsupported texture format " + std::to_string(code));
    }
}

uint8_t five(unsigned value)
{
    value &= 31;
    return uint8_t((value << 3) | (value >> 2));
}

Pixel rgb565(unsigned word)
{
    auto g = (word >> 5) & 63;
    return {five(word >> 11), uint8_t((g << 2) | (g >> 4)), five(word), 255};
}

Pixel argb(Record source, size_t at)
{
    return {source.u8(at + 2), source.u8(at + 1), source.u8(at),
            source.u8(at + 3)};
}

Pixel texel(unsigned code, Record data, size_t at, Record palette)
{
    auto first = data.u8(at);
    switch (code) {
    case 0:
        return {first, first, first, 255};
    case 1:
        return {first, first, first, first};
    case 2:
    case 3: {
        auto w = data.u16(at);
        return {five(w >> 10), five(w >> 5), five(w),
                uint8_t(code == 3 || (w & 0x8000) ? 255 : 0)};
    }
    case 4: {
        auto w = data.u16(at);
        return {uint8_t(((w >> 8) & 15) * 17), uint8_t(((w >> 4) & 15) * 17),
                uint8_t((w & 15) * 17), uint8_t((w >> 12) * 17)};
    }
    case 5:
        return rgb565(data.u16(at));
    case 6:
        return argb(data, at);
    case 7:
        return {data.u8(at + 2), data.u8(at + 1), first, 255};
    case 0x0b:
        return argb(palette, first * 4);
    case 0x19:
        return {255, 255, 255, first};
    case 0x1a:
        return {first, first, first, data.u8(at + 1)};
    case 0x27: {
        // L6V5U5. store signed slopes biased to byte 128 so filtering
        // interpolates across zero before the environment lookup
        auto w = data.u16(at);
        auto slope = [](int bits) {
            int v = (bits & 15) - (bits & 16);
            return uint8_t(std::max(0, 128 + v * 127 / 15));
        };
        auto light = w >> 10;
        return {slope(w), slope(w >> 5), uint8_t((light << 2) | (light >> 4)),
                255};
    }
    case 0x28:
        // V8U8 uses two signed bytes
        return {uint8_t(first ^ 128), uint8_t(data.u8(at + 1) ^ 128), 255, 255};
    case 0x3a:
        return {first, data.u8(at + 1), data.u8(at + 2), data.u8(at + 3)};
    case 0x3b:
        return {data.u8(at + 1), data.u8(at + 2), data.u8(at + 3), first};
    case 0x3c:
        return {data.u8(at + 3), data.u8(at + 2), data.u8(at + 1), first};
    default:
        data.fail(at, "invalid texel format");
    }
}

void put(Image &image, unsigned x, unsigned y, const Pixel &pixel)
{
    size_t offset = size_t(y * image.width + x) * 4;
    std::copy(pixel.begin(), pixel.end(), image.rgba.data() + offset);
}

void decode_block(Image &image, unsigned x, unsigned y, unsigned code,
                  Record block)
{
    const bool dxt1 = code == 0x0c;
    const size_t at = dxt1 ? 0 : 8;
    unsigned a = block.u16(at);
    unsigned b = block.u16(at + 2);
    Pixel colors[4] = {rgb565(a), rgb565(b), {0, 0, 0, 255}, {}};
    bool three = dxt1 && a <= b;
    for (size_t i = 0; i < 3; ++i) {
        unsigned c = colors[0][i];
        unsigned d = colors[1][i];
        if (three) {
            colors[2][i] = uint8_t((c + d) / 2);
        } else {
            colors[2][i] = uint8_t((2 * c + d) / 3);
            colors[3][i] = uint8_t((c + 2 * d) / 3);
            colors[3][3] = 255;
        }
    }
    uint64_t alpha = 0;
    uint8_t values[8]{};
    if (!dxt1) {
        alpha = block.u32(0) | (uint64_t(block.u32(4)) << 32);
    }
    if (code == 0x0f) {
        values[0] = block.u8(0);
        values[1] = block.u8(1);
        values[7] = 255;
        unsigned n = values[0] > values[1] ? 7 : 5;
        for (unsigned i = 1; i < n; i++) {
            values[i + 1] = uint8_t(((n - i) * values[0] + i * values[1]) / n);
        }
        alpha >>= 16;
    }
    auto indices = block.u32(at + 4);
    for (unsigned i = 0; i < 16; i++) {
        auto pixel = colors[(indices >> (2 * i)) & 3];
        if (code == 0x0e) {
            pixel[3] = uint8_t(((alpha >> (4 * i)) & 15) * 17);
        } else if (code == 0x0f) {
            pixel[3] = values[(alpha >> (3 * i)) & 7];
        }
        unsigned u = x + (i % 4);
        unsigned v = y + (i / 4);
        if (u < image.width && v < image.height) {
            put(image, u, v, pixel);
        }
    }
}

// render/swizzler.cpp stops interleaving once it runs out of bits on an axis
size_t swizzled(unsigned x, unsigned y, unsigned width, unsigned height)
{
    size_t address = 0;
    unsigned shift = 0;
    for (unsigned bit = 1; bit < width || bit < height; bit <<= 1) {
        if (bit < width) {
            address |= unsigned((x & bit) != 0) << shift++;
        }
        if (bit < height) {
            address |= unsigned((y & bit) != 0) << shift++;
        }
    }
    return address;
}

} // namespace

Image texture_image(const XprResource &texture,
                    std::span<const std::byte> palette, unsigned level,
                    unsigned face)
{
    auto head = texture.header;
    if (texture.kind != ResourceKind::texture) {
        head.fail(0, "expected a texture");
    }
    uint32_t bits = head.u32(12);
    uint32_t size = head.u32(16);
    auto fmt = format(head, (bits >> 8) & 255);
    auto mips = (bits >> 16) & 15;
    bool cube = bits & 4;
    if (((bits >> 4) & 15) != 2 || (bits >> 28) || face >= (cube ? 6U : 1U) ||
        level >= mips) {
        head.fail(12, "invalid texture dimension, face or mip level");
    }
    unsigned width = 1U << ((bits >> 20) & 15);
    unsigned height = 1U << ((bits >> 24) & 15);
    unsigned pitch = ((size >> 24) + 1) * 64;
    if (fmt.linear) {
        width = (size & 4095) + 1;
        height = ((size >> 12) & 4095) + 1;
        if (width * fmt.bytes > pitch || cube || mips != 1) {
            head.fail(16, "invalid linear texture layout");
        }
    } else if (size || width > 4096 || height > 4096 ||
               (cube && width != height) ||
               mips > unsigned(std::bit_width(std::max(width, height)))) {
        head.fail(12, "invalid swizzled or compressed layout");
    }
    size_t start = 0;
    size_t length = 0;
    size_t total = 0;
    for (unsigned i = 0; i < mips; i++) {
        unsigned w = std::max(1U, width >> i);
        unsigned h = std::max(1U, height >> i);
        size_t n = fmt.linear ? size_t(pitch) * h : size_t(w) * h * fmt.bytes;
        if (fmt.compressed) {
            n = size_t((w + 3) / 4) * ((h + 3) / 4) * fmt.bytes;
        }
        if (i == level) {
            start = total;
            length = n;
        }
        total += n;
    }
    size_t stride = (total + 127) & ~size_t(127);
    texture.data.slice(0, cube ? 5 * stride + total : total);
    auto data = texture.data.slice(start + face * stride, length);
    width = std::max(1U, width >> level);
    height = std::max(1U, height >> level);
    Image result{width, height, {}};
    result.rgba.resize(size_t(width) * height * 4);
    if (fmt.compressed) {
        size_t at = 0;
        for (unsigned y = 0; y < height; y += 4) {
            for (unsigned x = 0; x < width; x += 4) {
                decode_block(result, x, y, fmt.code, data.slice(at, fmt.bytes));
                at += fmt.bytes;
            }
        }
    } else {
        Record entries(palette, "palette");
        for (unsigned y = 0; y < height; y++) {
            for (unsigned x = 0; x < width; x++) {
                size_t at = fmt.linear
                                ? y * pitch + x * fmt.bytes
                                : swizzled(x, y, width, height) * fmt.bytes;
                put(result, x, y, texel(fmt.code, data, at, entries));
            }
        }
    }
    return result;
}

} // namespace ngb::content
