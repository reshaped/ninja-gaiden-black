#include "app_hunt.h"
#include "metal/renderer.h"

#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>
#include <algorithm>
#include <cstdint>
#include <vector>

struct HuntPictures::State {
    ngb::Renderer renderer;
};

HuntPictures::HuntPictures(const char *shaders, ngb::RenderQuality quality)
    : state(new State{ngb::Renderer([NSString stringWithUTF8String:shaders])})
{
    state->renderer.quality(quality);
}

HuntPictures::~HuntPictures() = default;

void HuntPictures::draw(const ngb::frame::Frame &frame)
{
    @autoreleasepool {
        state->renderer.submit(frame);
    }
}

Levels HuntPictures::levels()
{
    @autoreleasepool {
        const auto pixels = state->renderer.readback();
        Levels found{255, 0};
        for (size_t i = 0; i < pixels.size(); ++i) {
            if (i % 4 != 3) {
                found.low = std::min(found.low, int(pixels[i]));
                found.high = std::max(found.high, int(pixels[i]));
            }
        }
        return found;
    }
}

namespace
{
void write_image(const char *path, std::vector<uint8_t> pixels, size_t width)
{
    const size_t height = pixels.size() / 4 / width;
    for (size_t i = 3; i < pixels.size(); i += 4) {
        pixels[i] = 255;
    }
    auto url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
    auto file = CGImageDestinationCreateWithURL(
        (__bridge CFURLRef)url, CFSTR("public.png"), 1, nullptr);
    auto space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    auto context =
        CGBitmapContextCreate(pixels.data(), width, height, 8, width * 4, space,
                              kCGImageAlphaNoneSkipLast);
    auto image = CGBitmapContextCreateImage(context);
    if (file) {
        CGImageDestinationAddImage(file, image, nullptr);
        CGImageDestinationFinalize(file);
        CFRelease(file);
    }
    CGImageRelease(image);
    CGContextRelease(context);
    CGColorSpaceRelease(space);
}
} // namespace

void HuntPictures::write(const char *path)
{
    @autoreleasepool {
        write_image(path, state->renderer.readback(),
                    state->renderer.shown().width);
    }
}

void HuntPictures::write_shown(const char *path, unsigned width,
                               unsigned height)
{
    @autoreleasepool {
        write_image(path, state->renderer.display_pixels(width, height), width);
    }
}

void HuntPictures::write_part(const char *path, unsigned x, unsigned y,
                              unsigned width, unsigned height)
{
    @autoreleasepool {
        const auto all = state->renderer.readback();
        const auto pitch = size_t(state->renderer.shown().width) * 4;
        std::vector<uint8_t> part;
        for (unsigned row = 0; row < height; ++row) {
            const auto from = all.begin() + long((y + row) * pitch + 4UL * x);
            part.insert(part.end(), from, from + 4L * width);
        }
        write_image(path, std::move(part), width);
    }
}

unsigned HuntPictures::lines() const
{
    return state->renderer.shown().height;
}

double HuntPictures::drawing_time()
{
    @autoreleasepool {
        return state->renderer.drawing_time() * 1000;
    }
}
