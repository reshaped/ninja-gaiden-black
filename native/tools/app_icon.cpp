// Draws the icon of NGB.app from the title logo on the user's own disc.
//
//     app_icon DISC ICON.icns
//
// The build runs this. Neither the logo nor the icon belongs in Git.
#include "content/disc.h"
#include "content/texture.h"

#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>
#include <strings.h>
#include <type_traits>
#include <vector>

namespace
{
using ngb::content::Image;
using ngb::content::ResourceKind;

// The title's sprites are this member of demo.afs, and the logo with the ninja
// is this texture of theirs. Its palette comes right after it.
constexpr size_t title_member = 4;
constexpr size_t logo_texture = 9;
constexpr uint32_t logo_size = 512;

// The square of the logo that holds the ninja and none of the lettering.
constexpr unsigned ninja_x = 82, ninja_y = 30, ninja_side = 274;

// Apple's grid for an icon has a body of 824 on a canvas of 1024. macOS puts a
// grey plate behind an icon with another shape.
constexpr unsigned canvas = 1024;
constexpr unsigned body = 824;
constexpr double margin = (canvas - body) / 2.;
constexpr double corner = body * .225;
constexpr double fade_low = 60, fade_high = 150;

struct Release {
    void operator()(const void *object) const
    {
        CFRelease(object);
    }
};
template <class T>
using Owned = std::unique_ptr<std::remove_pointer_t<T>, Release>;

template <class T> Owned<T> own(T object, const char *what)
{
    if (!object) {
        throw std::runtime_error(std::string("macOS made no ") + what);
    }
    return Owned<T>(object);
}

Image logo(const ngb::content::Disc &disc)
{
    auto archives = disc.archives();
    auto demo =
        std::find_if(archives.begin(), archives.end(), [](const auto &archive) {
            return strcasecmp(archive.path.c_str(), "demo.afs") == 0;
        });
    if (demo == archives.end()) {
        throw std::runtime_error("The disc has no demo.afs");
    }
    auto bytes =
        disc.read_member(size_t(demo - archives.begin()), title_member);
    ngb::content::XprView pack(bytes);
    size_t number = 0;
    for (size_t i = 0; i + 1 < pack.resources.size(); ++i) {
        const auto &texture = pack.resources[i];
        if (texture.kind != ResourceKind::texture || number++ != logo_texture) {
            continue;
        }
        const auto &palette = pack.resources[i + 1];
        if (palette.kind != ResourceKind::palette) {
            break;
        }
        auto image = texture_image(texture, palette.data.bytes());
        if (image.width != logo_size || image.height != logo_size) {
            break;
        }
        return image;
    }
    throw std::runtime_error("demo.afs does not hold the logo where the "
                             "North American disc has it");
}

// The cubic filter of Mitchell and Netravali. A softer one blurs the ninja at
// three times his size, and a sharper one draws rings around him.
double weight(double distance)
{
    double x = std::abs(distance);
    if (x < 1) {
        return (7 * x * x * x - 12 * x * x + 16 / 3.) / 6;
    }
    return x < 2 ? (-7 * x * x * x + 36 * x * x - 60 * x + 32) / 18 : 0;
}

std::array<double, 4> weights(double t)
{
    return {weight(1 + t), weight(t), weight(1 - t), weight(2 - t)};
}

// The ninja on black, as large as the body. The glow of the lettering reaches
// into the square from below, so the picture fades out above it.
std::vector<uint8_t> enlarged(const Image &art)
{
    std::vector<uint8_t> out(size_t(body) * body * 4, 255);
    auto place = [](unsigned at, unsigned from) {
        return from + (at + .5) * ninja_side / body - .5;
    };
    for (unsigned y = 0; y < body; ++y) {
        double down = place(y, ninja_y);
        auto rows = weights(down - std::floor(down));
        double light =
            std::clamp((body - y - fade_low) / (fade_high - fade_low), 0., 1.);
        for (unsigned x = 0; x < body; ++x) {
            double across = place(x, ninja_x);
            auto columns = weights(across - std::floor(across));
            std::array<double, 3> sum{};
            for (unsigned j = 0; j < 4; ++j) {
                for (unsigned i = 0; i < 4; ++i) {
                    size_t row = size_t(std::floor(down)) + j - 1;
                    size_t column = size_t(std::floor(across)) + i - 1;
                    const auto *pixel =
                        &art.rgba[(row * art.width + column) * 4];
                    double part = light * rows[j] * columns[i] * pixel[3] / 255;
                    for (unsigned k = 0; k < 3; ++k) {
                        sum[k] += part * pixel[k];
                    }
                }
            }
            for (unsigned k = 0; k < 3; ++k) {
                out[(size_t(y) * body + x) * 4 + k] =
                    uint8_t(std::lround(std::clamp(sum[k], 0., 255.)));
            }
        }
    }
    return out;
}

// The corners of the system bend sooner and more gently than an arc does.
// These are its own curves for one corner, in units of the radius, along the
// side that comes in and the side that goes out.
Owned<CGPathRef> outline()
{
    constexpr double start = 1.528665;
    constexpr double curves[3][3][2] = {
        {{1.088493, 0}, {.868407, 0}, {.631494, .074911}},
        {{.372824, .169060}, {.169060, .372824}, {.074911, .631494}},
        {{0, .868407}, {0, 1.088493}, {0, start}},
    };
    auto path = own(CGPathCreateMutable(), "path");
    constexpr double low = margin, high = margin + body;
    struct Corner {
        CGPoint at;
        CGVector in, out;
    };
    constexpr Corner corners[] = {
        {{high, low}, {-1, 0}, {0, 1}},
        {{high, high}, {0, -1}, {-1, 0}},
        {{low, high}, {1, 0}, {0, -1}},
        {{low, low}, {0, 1}, {1, 0}},
    };
    for (const auto &[at, in, out] : corners) {
        auto point = [&](double a, double b) {
            return CGPointMake(at.x + (in.dx * a + out.dx * b) * corner,
                               at.y + (in.dy * a + out.dy * b) * corner);
        };
        auto first = point(start, 0);
        if (CGPathIsEmpty(path.get())) {
            CGPathMoveToPoint(path.get(), nullptr, first.x, first.y);
        } else {
            CGPathAddLineToPoint(path.get(), nullptr, first.x, first.y);
        }
        for (const auto &curve : curves) {
            auto a = point(curve[0][0], curve[0][1]);
            auto b = point(curve[1][0], curve[1][1]);
            auto c = point(curve[2][0], curve[2][1]);
            CGPathAddCurveToPoint(path.get(), nullptr, a.x, a.y, b.x, b.y, c.x,
                                  c.y);
        }
    }
    CGPathCloseSubpath(path.get());
    return Owned<CGPathRef>(path.release());
}

Owned<CGColorRef> color(CGColorSpaceRef space, double grey, double alpha)
{
    const CGFloat parts[] = {grey, grey, grey, alpha};
    return own(CGColorCreate(space, parts), "color");
}

Owned<CGImageRef> draw(CGColorSpaceRef space, CGImageRef art, unsigned pixels)
{
    auto owner =
        own(CGBitmapContextCreate(nullptr, pixels, pixels, 8, 0, space,
                                  uint32_t(kCGImageAlphaPremultipliedLast)),
            "bitmap");
    auto *to = owner.get();
    const double scale = double(pixels) / canvas;
    CGContextScaleCTM(to, scale, scale);
    CGContextSetInterpolationQuality(to, kCGInterpolationHigh);
    auto shape = outline();

    // A shadow ignores the scale of the context.
    CGContextSaveGState(to);
    auto shade = color(space, 0, .35);
    CGContextSetShadowWithColor(to, CGSizeMake(0, -10 * scale), 20 * scale,
                                shade.get());
    auto black = color(space, 0, 1);
    CGContextSetFillColorWithColor(to, black.get());
    CGContextAddPath(to, shape.get());
    CGContextFillPath(to);
    CGContextRestoreGState(to);

    // The rest covers what is there, so that the outline is smoothed once.
    CGContextAddPath(to, shape.get());
    CGContextClip(to);
    CGContextSetBlendMode(to, kCGBlendModeSourceAtop);
    CGContextDrawImage(to, CGRectMake(margin, margin, body, body), art);
    // The clip leaves the inner half of this line.
    auto edge = color(space, 1, .16);
    CGContextSetStrokeColorWithColor(to, edge.get());
    CGContextSetLineWidth(to, 6);
    CGContextAddPath(to, shape.get());
    CGContextStrokePath(to);
    return own(CGBitmapContextCreateImage(to), "picture");
}

void write(const Image &art, const std::string &path)
{
    auto space = own(CGColorSpaceCreateWithName(kCGColorSpaceSRGB), "space");
    auto pixels = enlarged(art);
    auto data = own(
        CFDataCreate(nullptr, pixels.data(), CFIndex(pixels.size())), "data");
    auto source = own(CGDataProviderCreateWithCFData(data.get()), "provider");
    auto ninja =
        own(CGImageCreate(body, body, 8, 32, size_t(body) * 4, space.get(),
                          uint32_t(kCGImageAlphaNoneSkipLast), source.get(),
                          nullptr, true, kCGRenderingIntentDefault),
            "image");

    // macOS shows five sizes in points, each at one and at two pixels a point.
    // The resolution tells the two apart where the pixels are the same. macOS
    // 27 puts the grey plate behind any picture for 16 and for 32 points at one
    // pixel a point, even behind its own. Without those two it makes both from
    // the larger ones and adds no plate.
    struct Size {
        unsigned points;
        int each;
    };
    constexpr Size sizes[] = {{16, 2},  {32, 2},  {128, 1}, {128, 2},
                              {256, 1}, {256, 2}, {512, 1}, {512, 2}};
    auto icon = own(CFDataCreateMutable(nullptr, 0), "data");
    auto file =
        own(CGImageDestinationCreateWithData(
                icon.get(), CFSTR("com.apple.icns"), std::size(sizes), nullptr),
            "icon file");
    for (auto [points, each] : sizes) {
        auto picture = draw(space.get(), ninja.get(), points * each);
        int dots = 72 * each;
        auto number =
            own(CFNumberCreate(nullptr, kCFNumberIntType, &dots), "number");
        const void *keys[] = {kCGImagePropertyDPIWidth,
                              kCGImagePropertyDPIHeight};
        const void *values[] = {number.get(), number.get()};
        auto resolution =
            own(CFDictionaryCreate(nullptr, keys, values, 2,
                                   &kCFTypeDictionaryKeyCallBacks,
                                   &kCFTypeDictionaryValueCallBacks),
                "dictionary");
        CGImageDestinationAddImage(file.get(), picture.get(), resolution.get());
    }
    if (!CGImageDestinationFinalize(file.get())) {
        throw std::runtime_error("macOS cannot write an icon file");
    }
    auto *out = std::fopen(path.c_str(), "wb");
    if (!out) {
        throw std::runtime_error("Cannot write " + path);
    }
    size_t size = size_t(CFDataGetLength(icon.get()));
    bool whole =
        std::fwrite(CFDataGetBytePtr(icon.get()), 1, size, out) == size;
    if (std::fclose(out) != 0 || !whole) {
        std::remove(path.c_str());
        throw std::runtime_error("Cannot write " + path);
    }
}
} // namespace

int main(int count, char **words)
{
    if (count != 3) {
        std::fprintf(stderr, "app_icon DISC ICON.icns\n");
        return 2;
    }
    try {
        write(logo(ngb::content::Disc(words[1])), words[2]);
    } catch (const std::exception &error) {
        std::fprintf(stderr, "app_icon: %s\n", error.what());
        return 1;
    }
}
