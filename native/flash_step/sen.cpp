#include "sen.h"
#include <CoreGraphics/CoreGraphics.h>
#include <stdexcept>
#include <vector>

namespace ngb::flash
{
namespace
{
// 閃, drawn on a 200 by 120 grid. Keep the two openings on each side
// wide enough to read at HUD size.
CGPathRef brush()
{
    auto path = CGPathCreateMutable();
    auto move = [&](int x, int y) { CGPathMoveToPoint(path, nullptr, x, y); };
    auto line = [&](int x, int y) {
        CGPathAddLineToPoint(path, nullptr, x, y);
    };
    auto curve = [&](int cx, int cy, int x, int y) {
        CGPathAddQuadCurveToPoint(path, nullptr, cx, cy, x, y);
    };
    auto close = [&] { CGPathCloseSubpath(path); };

    move(51, 11);
    curve(58, 10, 67, 17);
    curve(63, 34, 62, 48);
    curve(59, 81, 54, 101);
    line(54, 94);
    line(51, 107);
    line(51, 103);
    line(47, 115);
    curve(43, 111, 42, 102);
    line(44, 92);
    line(41, 101);
    line(45, 83);
    curve(51, 55, 52, 23);
    line(49, 11);
    close();
    move(47, 69);
    line(46, 84);
    line(41, 95);
    close();

    move(56, 16);
    curve(79, 12, 88, 7);
    line(91, 7);
    curve(99, 9, 102, 13);
    line(99, 18);
    curve(97, 28, 93, 43);
    line(91, 49);
    line(84, 49);
    line(84, 42);
    line(88, 18);
    curve(72, 23, 61, 23);
    close();

    move(58, 32);
    curve(73, 27, 79, 26);
    line(84, 29);
    line(89, 29);
    line(80, 33);
    line(61, 37);
    close();

    move(56, 46);
    curve(70, 41, 83, 40);
    line(91, 42);
    line(88, 46);
    curve(71, 49, 61, 53);
    close();

    move(106, 11);
    curve(113, 11, 118, 15);
    curve(115, 28, 114, 38);
    line(111, 47);
    line(107, 50);
    line(103, 47);
    line(103, 42);
    curve(107, 19, 105, 15);
    close();

    move(110, 15);
    curve(133, 12, 146, 5);
    curve(155, 5, 164, 14);
    line(160, 21);
    line(157, 37);
    line(156, 57);
    line(154, 74);
    line(154, 68);
    line(153, 90);
    curve(153, 109, 141, 116);
    line(134, 109);
    line(121, 103);
    curve(130, 104, 136, 102);
    curve(139, 98, 140, 85);
    line(147, 16);
    curve(134, 19, 114, 22);
    close();
    move(156, 70);
    line(154, 99);
    line(154, 87);
    close();

    move(112, 30);
    curve(124, 26, 132, 24);
    line(138, 27);
    line(135, 29);
    line(138, 29);
    curve(129, 32, 113, 36);
    close();

    move(107, 43);
    curve(128, 36, 139, 37);
    line(149, 41);
    line(146, 44);
    curve(121, 46, 109, 50);
    close();

    move(94, 53);
    curve(101, 53, 105, 55);
    line(109, 59);
    line(107, 63);
    curve(96, 87, 67, 99);
    line(73, 94);
    line(58, 103);
    curve(83, 83, 91, 64);
    curve(93, 58, 92, 54);
    close();
    move(65, 100);
    line(79, 92);
    line(71, 98);
    close();

    move(101, 63);
    curve(111, 77, 136, 88);
    line(128, 91);
    line(131, 92);
    line(121, 94);
    curve(118, 94, 111, 85);
    line(99, 68);
    close();
    return path;
}

// Rasterize each size separately so the fine strokes survive at 40 by 24.
std::vector<uint8_t> paint(int scale)
{
    const int width = 40 * scale, height = 24 * scale;
    const CGFloat units = scale / 5.;
    std::vector<uint8_t> pixels(width * height * 4);
    auto space = CGColorSpaceCreateDeviceRGB();
    auto ctx = CGBitmapContextCreate(pixels.data(), width, height, 8, width * 4,
                                     space, kCGImageAlphaPremultipliedLast);
    if (!ctx) {
        CGColorSpaceRelease(space);
        throw std::runtime_error("Could not draw the Flash Step mark");
    }
    CGContextTranslateCTM(ctx, 0, height);
    CGContextScaleCTM(ctx, units, -units);
    const auto path = brush();

    // A dark rim under the light keeps the strokes distinct against sky.
    CGContextSetLineJoin(ctx, kCGLineJoinRound);
    CGContextSetLineWidth(ctx, 4);
    CGContextSetRGBStrokeColor(ctx, .045, .065, .1, 1);
    CGContextAddPath(ctx, path);
    CGContextStrokePath(ctx);
    CGContextSaveGState(ctx);
    auto blue = CGColorCreateGenericRGB(.09, .8, 1, .92);
    CGContextSetShadowWithColor(ctx, CGSizeZero, 6 * units, blue);
    CGColorRelease(blue);
    CGContextSetRGBFillColor(ctx, .17, .88, 1, 1);
    CGContextAddPath(ctx, path);
    CGContextFillPath(ctx);
    CGContextRestoreGState(ctx);

    const CGFloat stops[] = {0, .34, .57, .85, 1};
    const CGFloat colors[] = {.43, .92, 1,   1,   .93, 1, 1,   1,   1, 1,
                              1,   1,   .67, .97, 1,   1, .37, .91, 1, 1};
    auto fill = CGGradientCreateWithColorComponents(space, colors, stops, 5);
    CGContextAddPath(ctx, path);
    CGContextClip(ctx);
    CGContextDrawLinearGradient(ctx, fill, {96, 5}, {109, 114},
                                kCGGradientDrawsBeforeStartLocation |
                                    kCGGradientDrawsAfterEndLocation);
    CGGradientRelease(fill);
    CGPathRelease(path);
    CGContextRelease(ctx);
    CGColorSpaceRelease(space);
    return pixels;
}
} // namespace

frame::Texture sen_texture()
{
    return frame::make_texture(160, 96, paint(4), {paint(2), paint(1)});
}
} // namespace ngb::flash
