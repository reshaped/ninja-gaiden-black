#include "disc_picture.h"
#include "metal/renderer.h"

#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <stdexcept>

bool picture_device()
{
    @autoreleasepool {
        return MTLCreateSystemDefaultDevice() != nil;
    }
}

namespace
{
void write_image(const std::filesystem::path &path, unsigned width,
                 unsigned height, std::vector<uint8_t> &bytes)
{
    if (bytes.size() != size_t(width) * height * 4) {
        throw std::runtime_error("invalid frame readback extent");
    }
    for (size_t i = 3; i < bytes.size(); i += 4) {
        bytes[i] = 255;
    }
    auto url =
        [NSURL fileURLWithPath:[NSString stringWithUTF8String:path.c_str()]];
    auto dest = CGImageDestinationCreateWithURL(
        (__bridge CFURLRef)url, CFSTR("public.png"), 1, nullptr);
    if (!dest) {
        throw std::runtime_error("cannot open picture");
    }
    auto space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    auto ctx = CGBitmapContextCreate(bytes.data(), width, height, 8, width * 4,
                                     space, kCGImageAlphaNoneSkipLast);
    auto image = ctx ? CGBitmapContextCreateImage(ctx) : nullptr;
    if (image) {
        CGImageDestinationAddImage(dest, image, nullptr);
    }
    bool ok = image && CGImageDestinationFinalize(dest);
    CGImageRelease(image);
    CGContextRelease(ctx);
    CGColorSpaceRelease(space);
    CFRelease(dest);
    if (!ok) {
        throw std::runtime_error("cannot write picture");
    }
}

// The game showed this movie one texel to a pixel, so each of its texels must
// reach the pixel in its place.
void check_movie(const ngb::frame::Frame &frame,
                 const std::vector<uint8_t> &pixels)
{
    const auto &draw = frame.draws().front();
    const auto &image = *draw.state.texture;
    if (image.width != frame.width() || image.height != frame.height() ||
        image.rgba.size() != pixels.size()) {
        throw std::runtime_error("movie frame is not the size of the screen");
    }
    size_t wrong = 0, lit = 0;
    for (size_t i = 0; i < pixels.size(); i += 4) {
        wrong += std::memcmp(&pixels[i], &image.rgba[i], 3) != 0;
        lit += image.rgba[i] || image.rgba[i + 1] || image.rgba[i + 2];
    }
    std::printf("Movie frame, %zu of %zu texels lit, %zu pixels differ\n", lit,
                pixels.size() / 4, wrong);
    if (!lit || wrong) {
        throw std::runtime_error("movie texels missed their pixels");
    }
}

// Compare a shadow buffer with the same triangles filled by hand, and write it
// as a picture, the nearest texels brightest and those no caster covers black.
void show_shadow(ngb::Renderer &renderer, const ShadowPass &shadow,
                 const std::filesystem::path &path)
{
    const auto &pass = *shadow.pass;
    const auto depths = renderer.depths(pass);
    const auto report = check_shadow(shadow, depths);
    std::vector<uint8_t> pixels(depths.size() * 4);
    const double span = std::max(report.deepest - report.nearest, 1.0);
    for (size_t i = 0; i < depths.size(); ++i) {
        const double steps = std::nearbyint(depths[i] * double(0xffffff));
        if (steps < 0xffffff) {
            const double gray = 255 - 191 * (steps - report.nearest) / span;
            std::fill_n(&pixels[4 * i], 3, uint8_t(std::lround(gray)));
        }
    }
    write_image(path, pass.width(), pass.height(), pixels);
    std::printf("%s, %zu strips, %u triangles, %u of %zu texels covered at "
                "depths %.0f to %.0f, %u loosely known, %u wrong, worst by "
                "%.1f\n",
                path.c_str(), pass.draws().size(), report.triangles,
                report.covered, depths.size(), report.nearest, report.deepest,
                report.loose, report.wrong, report.worst);
    if (!report.covered || report.wrong) {
        throw std::runtime_error("shadow buffer differs from its casters");
    }
}

Area bright_area(ngb::Renderer &renderer, const ngb::frame::Frame &frame,
                 unsigned width, unsigned height)
{
    renderer.submit(frame);
    const auto pixels = renderer.display_pixels(width, height);
    Area area{width, height, 0, 0};
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width; ++x) {
            if (pixels.at((size_t(y) * width + x) * 4) >= 128) {
                area.left = std::min(area.left, x);
                area.top = std::min(area.top, y);
                area.right = std::max(area.right, x + 1);
                area.bottom = std::max(area.bottom, y + 1);
            }
        }
    }
    if (area.left >= area.right) {
        throw std::runtime_error("nothing bright in the window");
    }
    return area;
}

// How many pixels of a picture some of its draws change. Leave those out and
// draw the rest again.
size_t changed_pixels(ngb::Renderer &renderer, const ngb::frame::Frame &frame,
                      const std::vector<uint8_t> &pixels, auto left_out)
{
    ngb::frame::Builder rest(frame.width(), frame.height());
    rest.clear(frame.clear());
    // Each image comes after the same draws, less those left out.
    auto boundary = frame.boundaries().begin();
    auto images_before = [&](size_t draws) {
        for (; boundary != frame.boundaries().end() && boundary->draws <= draws;
             ++boundary) {
            using Action = ngb::frame::Boundary::Action;
            const auto &from = boundary->nested;
            if (from && from->depth_only()) {
                rest.depth_image(from);
            } else if (from) {
                rest.image(from);
            } else if (boundary->action == Action::snapshot) {
                rest.snapshot();
            } else if (boundary->action == Action::read) {
                rest.kept(boundary->retained);
            } else {
                throw std::runtime_error("boundary that no source frame has");
            }
        }
    };
    size_t i = 0;
    for (const auto &draw : frame.draws()) {
        images_before(i);
        if (!left_out(draw, i++)) {
            rest.draw_mesh(draw.state, draw.geometry);
        }
    }
    renderer.submit(rest.finish());
    const auto other = renderer.readback();
    if (pixels.size() != other.size()) {
        throw std::runtime_error("mismatched control frame");
    }
    size_t changed = 0;
    for (size_t j = 0; j < pixels.size(); j += 4) {
        changed += std::memcmp(&pixels[j], &other[j], 3) != 0;
    }
    return changed;
}

// The window must give the whole picture the shape of the view the game
// projected into it, or everything in the view is stretched.
void check_shape(ngb::Renderer &renderer, const ngb::frame::Frame &frame,
                 float shape)
{
    ngb::frame::Builder blank(frame.width(), frame.height());
    blank.aspect(frame.aspect());
    blank.clear({1, 1, 1, 1});
    const auto area = bright_area(renderer, blank.finish(), 960, 640);
    const unsigned width = area.right - area.left;
    const unsigned height = area.bottom - area.top;
    std::printf("View %.4f wide, shown as %u by %u\n", shape, width, height);
    if (std::abs(width - shape * height) > 1) {
        throw std::runtime_error("window stretches the view");
    }
}
} // namespace

Area window_area(const ngb::frame::Frame &frame, unsigned width,
                 unsigned height, const char *shaders)
{
    @autoreleasepool {
        ngb::Renderer renderer([NSString stringWithUTF8String:shaders]);
        return bright_area(renderer, frame, width, height);
    }
}

void draw_picture(const ngb::frame::Frame &frame, const char *shaders)
{
    @autoreleasepool {
        static auto &renderer =
            *new ngb::Renderer([NSString stringWithUTF8String:shaders]);
        renderer.submit(frame);
    }
}

std::vector<uint8_t> frame_pixels(const ngb::frame::Frame &frame,
                                  const char *shaders)
{
    return frame_pixels(std::span(&frame, 1), shaders);
}

std::vector<uint8_t> frame_pixels(std::span<const ngb::frame::Frame> frames,
                                  const char *shaders)
{
    @autoreleasepool {
        ngb::Renderer renderer([NSString stringWithUTF8String:shaders]);
        auto quality = renderer.quality();
        quality.antialias = false;
        renderer.quality(quality);
        for (const auto &frame : frames) {
            renderer.submit(frame);
        }
        return renderer.readback();
    }
}

size_t redrawn_pixels(std::span<const ngb::frame::Frame> frames,
                      const char *shaders)
{
    @autoreleasepool {
        ngb::Renderer renderer([NSString stringWithUTF8String:shaders]);
        for (const auto &frame : frames) {
            renderer.submit(frame);
        }
        const auto pixels = renderer.readback();
        return changed_pixels(renderer, frames.back(), pixels,
                              [](const auto &, size_t) { return false; });
    }
}

size_t pixels_changed_by(const ngb::frame::Frame &frame,
                         std::span<const size_t> draws, const char *shaders)
{
    @autoreleasepool {
        ngb::Renderer renderer([NSString stringWithUTF8String:shaders]);
        renderer.submit(frame);
        return changed_pixels(
            renderer, frame, renderer.readback(), [&](const auto &, size_t i) {
                return std::binary_search(draws.begin(), draws.end(), i);
            });
    }
}

void save_frames(std::span<const ngb::frame::Frame> frames,
                 const char *directory, const char *shaders)
{
    @autoreleasepool {
        std::filesystem::create_directories(directory);
        ngb::Renderer renderer([NSString stringWithUTF8String:shaders]);
        for (size_t i = 0; i < frames.size(); ++i) {
            renderer.submit(frames[i]);
            auto pixels = renderer.readback();
            const auto name = std::to_string(100 + i).substr(1) + ".png";
            write_image(std::filesystem::path(directory) / name,
                        frames[i].width(), frames[i].height(), pixels);
        }
    }
}

std::vector<float> pass_depths(const ngb::frame::Frame &pass,
                               const char *shaders)
{
    @autoreleasepool {
        ngb::Renderer renderer([NSString stringWithUTF8String:shaders]);
        return renderer.depths(pass);
    }
}

void render_pictures(std::span<const Picture> pictures, const char *directory,
                     const char *shaders)
{
    @autoreleasepool {
        std::filesystem::create_directories(directory);
        ngb::Renderer renderer([NSString stringWithUTF8String:shaders]);
        std::vector<uint8_t> last;
        size_t buffers = 0, most = 0;
        for (const auto &picture : pictures) {
            const auto &frame = picture.frame;
            renderer.submit(frame);
            auto pixels = renderer.readback();
            if (last == pixels) {
                throw std::runtime_error(
                    "identical pictures at distinct observations");
            }
            last = pixels;
            if (picture.movie) {
                check_movie(frame, pixels);
            }
            // Measure the selected submissions on the GPU without changing
            // the source draw calls or any simulation memory.
            const auto visible = changed_pixels(
                renderer, frame, pixels, [&](const auto &, size_t i) {
                    return std::binary_search(picture.subject.begin(),
                                              picture.subject.end(), i);
                });
            if (!visible) {
                throw std::runtime_error(
                    "no visible pixels for the measured draws");
            }
            auto name = picture.screen ? std::string(picture.screen)
                                       : "turn-" + std::to_string(picture.turn);
            auto path = std::filesystem::path(directory) / (name + ".png");
            write_image(path, frame.width(), frame.height(), pixels);
            std::printf("%s, %zu %s pixels on %s\n", path.c_str(), visible,
                        picture.screen ? "sprite" : "player",
                        renderer.device().name.UTF8String);
            const auto shaded = changed_pixels(
                renderer, frame, pixels, [](const auto &draw, size_t) {
                    return draw.state.receiver.has_value();
                });
            std::printf("%zu pixels in the game's shadows\n", shaded);
            most = std::max(most, shaded);
            buffers += picture.shadows.size();
            for (const auto &shadow : picture.shadows) {
                show_shadow(renderer, shadow,
                            std::filesystem::path(directory) /
                                (name + "-" + shadow.name + ".png"));
            }
            if (picture.shape) {
                check_shape(renderer, frame, picture.shape);
            }
        }
        // The player can hang where the shadow falls on nothing, but not in all
        // the pictures of a run. The device alone changes a few pixels.
        if (buffers && most < 100) {
            throw std::runtime_error("no picture shows a shadow");
        }
    }
}
