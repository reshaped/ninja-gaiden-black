// The icon that an app folder names and holds. It asks for the shape and the
// sizes that macOS wants and says nothing about the picture, which comes from
// the user's disc.
//
//     bundle_icon NGB.app
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace
{
void need(bool holds, const std::string &what)
{
    if (!holds) {
        throw std::runtime_error(what);
    }
}

// Where Info.plist says that the icon is.
CFURLRef icon_of(const std::string &app)
{
    auto folder = CFURLCreateFromFileSystemRepresentation(
        nullptr, reinterpret_cast<const UInt8 *>(app.data()),
        CFIndex(app.size()), true);
    auto bundle = CFBundleCreate(nullptr, folder);
    need(bundle, app + " is no app");
    auto name =
        CFBundleGetValueForInfoDictionaryKey(bundle, CFSTR("CFBundleIconFile"));
    need(name && CFGetTypeID(name) == CFStringGetTypeID() &&
             CFStringGetLength(CFStringRef(name)) > 0,
         "Info.plist names no icon");
    auto file = CFBundleCopyResourceURL(bundle, CFStringRef(name),
                                        CFSTR("icns"), nullptr);
    need(file, "The app does not hold the icon that Info.plist names");
    return file;
}

struct Pixels {
    size_t side;
    std::vector<uint8_t> rgba;

    const uint8_t *at(size_t x, size_t y) const
    {
        return &rgba[(y * side + x) * 4];
    }
};

Pixels pixels(CGImageRef image)
{
    size_t side = CGImageGetWidth(image);
    need(side == CGImageGetHeight(image), "A picture is not square");
    Pixels out{side, std::vector<uint8_t>(side * side * 4)};
    auto space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    auto to =
        CGBitmapContextCreate(out.rgba.data(), side, side, 8, side * 4, space,
                              uint32_t(kCGImageAlphaPremultipliedLast));
    need(to, "macOS made no bitmap");
    CGContextDrawImage(to, CGRectMake(0, 0, side, side), image);
    CGContextRelease(to);
    CGColorSpaceRelease(space);
    return out;
}

// The corner of the canvas and the corner of the body's square are clear, the
// middle of each side is not, and the middle holds more than one color.
void check_shape(const Pixels &picture)
{
    const size_t side = picture.side, last = side - 1;
    const std::string size = std::to_string(side);
    const size_t inset = side * 112 / 1024;
    for (size_t in : {size_t(0), inset}) {
        for (size_t x : {in, last - in}) {
            for (size_t y : {in, last - in}) {
                need(picture.at(x, y)[3] < 128,
                     "A corner at " + size + " is not clear");
            }
        }
    }
    const size_t edge = side * 128 / 1024;
    for (auto [x, y] :
         {std::pair(edge, side / 2), std::pair(last - edge, side / 2),
          std::pair(side / 2, edge), std::pair(side / 2, last - edge)}) {
        need(picture.at(x, y)[3] == 255, "A side at " + size + " is missing");
    }
    uint8_t low[3] = {255, 255, 255}, high[3] = {};
    for (size_t y = side / 4; y < side * 3 / 4; ++y) {
        for (size_t x = side / 4; x < side * 3 / 4; ++x) {
            const auto *pixel = picture.at(x, y);
            need(pixel[3] == 255, "The middle at " + size + " is not solid");
            for (int k = 0; k < 3; ++k) {
                low[k] = std::min(low[k], pixel[k]);
                high[k] = std::max(high[k], pixel[k]);
            }
        }
    }
    int range = 0;
    for (int k = 0; k < 3; ++k) {
        range = std::max(range, high[k] - low[k]);
    }
    need(range > 32, "The middle at " + size + " is empty");
}

// How many pixels a point has in a picture of the file.
int density(CGImageSourceRef source, size_t index)
{
    auto all = CGImageSourceCopyPropertiesAtIndex(source, index, nullptr);
    need(all, "A picture has no properties");
    auto dots = CFDictionaryGetValue(all, kCGImagePropertyDPIWidth);
    int value = 0;
    need(dots && CFNumberGetValue(CFNumberRef(dots), kCFNumberIntType, &value),
         "A picture has no resolution");
    CFRelease(all);
    return value / 72;
}

void check(const std::string &app)
{
    auto source = CGImageSourceCreateWithURL(icon_of(app), nullptr);
    need(source && CGImageSourceGetCount(source) > 0 &&
             CFEqual(CGImageSourceGetType(source), CFSTR("com.apple.icns")),
         "The icon is no icon file");
    std::set<std::pair<size_t, int>> sizes;
    for (size_t i = 0; i < CGImageSourceGetCount(source); ++i) {
        auto image = CGImageSourceCreateImageAtIndex(source, i, nullptr);
        need(image, "The icon holds a picture that macOS cannot read");
        auto picture = pixels(image);
        CGImageRelease(image);
        check_shape(picture);
        sizes.emplace(picture.side, density(source, i));
    }
    // 16, 32, 128, 256 and 512 points at one and at two pixels a point.
    for (size_t points : {16, 32, 128, 256, 512}) {
        for (int each : {1, 2}) {
            const std::string size = std::to_string(points) + " points at " +
                                     std::to_string(each) + " pixels a point";
            bool held = sizes.contains({points * each, each});
            if (points <= 32 && each == 1) {
                // macOS 27 shows such a picture on a grey plate.
                need(!held, "The icon must leave " + size + " to macOS");
            } else {
                need(held, "The icon lacks " + size);
            }
        }
    }
}
} // namespace

int main(int count, char **words)
{
    if (count != 2) {
        std::fprintf(stderr, "bundle_icon NGB.app\n");
        return 2;
    }
    try {
        check(words[1]);
    } catch (const std::exception &error) {
        std::fprintf(stderr, "bundle_icon: %s\n", error.what());
        return 1;
    }
    std::puts("The app names its icon, and all sizes have the shape.");
}
