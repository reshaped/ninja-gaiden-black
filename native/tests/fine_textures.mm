// Enlarged textures and their grain, on images made here. No disc is needed.
#include "metal/renderer.h"
#include "metal/textures.h"
#include "tests/metal.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <functional>
#include <random>

using namespace ngb;
using namespace ngb::frame;

// Metal cannot be made to fail on demand, so this stands in for its commands.
@interface Commands : NSObject
@property MTLCommandBufferStatus status;
@property(copy) NSError *error;
@end
@implementation Commands
@end

using Pixels = std::vector<uint8_t>;
constexpr uint32_t texels = 32, scale = 8, side = texels * scale;

static Pixels image(const std::function<Color(float, float)> &color,
                    uint32_t width = texels, uint32_t height = texels)
{
    Pixels result;
    for (uint32_t y = 0; y < height; ++y) {
        for (uint32_t x = 0; x < width; ++x) {
            for (const float part : color(float(x) + 0.5F, float(y) + 0.5F)) {
                result.push_back(uint8_t(std::lround(part * 255)));
            }
        }
    }
    return result;
}

static Pixels noise(uint32_t width = texels, uint32_t height = texels,
                    unsigned range = 128)
{
    std::minstd_rand random(7);
    return image(
        [&](float, float) {
            const float grey = float(random() % range + 128 - range / 2) / 255;
            return Color{grey, grey, grey, 1};
        },
        width, height);
}

struct Drawing {
    State state;
    uint32_t width = side;
    float start = 0; // of the image on the picture, in its own widths
    int pictures = 1;
};

static Pixels draw(Renderer &renderer, const Drawing &drawing, bool fine)
{
    renderer.quality({.antialias = false, .fine_textures = fine});
    const float end = drawing.start + 1;
    Vertex corners[] = {{-1, 1, 0.5F, drawing.start, drawing.start},
                        {1, 1, 0.5F, end, drawing.start},
                        {-1, -1, 0.5F, drawing.start, end},
                        {1, -1, 0.5F, end, end}};
    for (auto &corner : corners) {
        if (drawing.state.screen) {
            corner.x = (corner.x + 1) / 2 * float(drawing.width);
            corner.y = (1 - corner.y) / 2 * float(drawing.width);
        }
        corner.mask_u = corner.u;
        corner.mask_v = corner.v;
        corner.extra_uv = {corner.u, corner.v, corner.u, corner.v};
    }
    for (int i = 0; i < drawing.pictures; ++i) {
        Builder b(drawing.width, drawing.width);
        b.draw(drawing.state, corners);
        renderer.submit(b.finish());
    }
    return renderer.readback();
}

static State surface(Pixels pixels, uint32_t width = texels,
                     uint32_t height = texels)
{
    State s;
    s.primitive = Primitive::strip;
    s.filter = Filter::linear;
    s.address = Address::repeat;
    s.stage_count = 1;
    s.stages[0] = {Combine::texture, Combine::texture};
    s.texture = make_texture(width, height, pixels);
    return s;
}

// Without grain, and with a color that hides what was there.
static State smooth(Pixels pixels)
{
    State s = surface(std::move(pixels));
    s.blend = Blend::alpha;
    return s;
}

static double difference(const Pixels &a, const Pixels &b)
{
    assert(a.size() == b.size());
    double sum = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        sum += std::abs(int(a[i]) - int(b[i]));
    }
    return sum / double(a.size());
}

// A slanted line and a round hole come closer to what they stand for.
static void edges(Renderer &renderer)
{
    const auto line = [](float x, float y) {
        const float white = std::clamp(0.4F * x - y + 10, 0.F, 1.F);
        return Color{white, white, white, 1};
    };
    const auto exact = image(
        [&](float x, float y) {
            return line(x / scale, y / scale)[0] >= 0.5F ? white
                                                         : Color{0, 0, 0, 1};
        },
        side, side);
    const State s = [&] {
        State clamped = smooth(image(line));
        clamped.address = Address::clamp;
        return clamped;
    }();
    const double before = difference(draw(renderer, {s}, false), exact);
    const double after = difference(draw(renderer, {s}, true), exact);
    std::printf("line: %.3f from the true one, was %.3f\n", after, before);
    assert(after < 0.74 * before);

    // No rim beside it is brighter or darker than both of its sides.
    State soft = smooth(image([&](float x, float y) {
        const float grey = line(x, y)[0] >= 0.5F ? 0.75F : 0.25F;
        return Color{grey, grey, grey, 1};
    }));
    soft.address = Address::clamp;
    const auto rims = draw(renderer, {soft}, true);
    for (size_t i = 0; i < rims.size(); i += 4) {
        assert(rims[i] >= 64 && rims[i] <= 191);
    }

    const auto inside = [](float x, float y, float size) {
        const float half = size / 2;
        return std::hypot(x - half, y - half) < 0.35F * size;
    };
    State hole = surface(image([&](float x, float y) {
        return inside(x, y, texels) ? Color{1, 1, 1, 0} : white;
    }));
    hole.alpha_test = true;
    hole.alpha_ref = 128;
    size_t wrong[2]{}, open[2]{}, size = 0;
    for (const bool fine : {false, true}) {
        const auto pixels = draw(renderer, {hole}, fine);
        size = 0;
        for (uint32_t i = 0; i < side * side; ++i) {
            const bool round =
                inside(float(i % side) + 0.5F, float(i / side) + 0.5F, side);
            size += round;
            open[fine] += pixels[4 * i] == 0;
            wrong[fine] += round != (pixels[4 * i] == 0);
        }
    }
    std::printf("hole: %zu pixels, of %zu, was %zu. %zu wrong, was %zu\n",
                open[1], size, open[0], wrong[1], wrong[0]);
    assert(wrong[1] < wrong[0]);
    assert(std::abs(double(open[1]) - double(size)) < 0.02 * double(size));
}

// A tile that repeats shows no line where it begins again.
static void seams(Renderer &renderer)
{
    const auto whole = noise();
    Pixels rolled(whole.size());
    for (uint32_t y = 0; y < texels; ++y) {
        for (uint32_t x = 0; x < texels; ++x) {
            const uint32_t from =
                (y + texels / 2) % texels * texels + (x + texels / 2) % texels;
            std::copy_n(&whole[4 * from], 4, &rolled[4 * (y * texels + x)]);
        }
    }
    const auto plain = draw(renderer, {smooth(rolled)}, true);
    const auto moved = draw(renderer, {smooth(whole), side, 0.5F}, true);
    assert(difference(plain, moved) < 0.01);

    // A sky repeats too, but its two sides do not match. Its pieces meet there
    // on the screen, and grain would draw the line between them.
    const State sky = surface(image([](float x, float) {
        const float grey = x < texels / 2 ? 0.2F : 0.8F;
        return Color{grey, grey, grey, 1};
    }));
    const auto pixels = draw(renderer, {sky}, true);
    for (uint32_t i = 0; i < side * side; ++i) {
        if (const uint32_t x = i % side; x >= scale && x < 8 * scale) {
            assert(pixels[4 * i] == 51);
        }
    }
}

// How much each pixel differs from the one below it, on average, within two
// texels of the middle column.
static double fraying(const Pixels &pixels)
{
    double sum = 0;
    for (uint32_t y = 1; y < side; ++y) {
        for (uint32_t x = side / 2 - 2 * scale; x < side / 2 + 2 * scale; ++x) {
            const size_t i = 4 * (y * side + x);
            sum += std::abs(pixels[i] - pixels[i - 4 * side]);
        }
    }
    return sum / (4 * scale * (side - 1));
}

static void grain(Renderer &renderer)
{
    // It has no color, no brightness, and nothing to do on a flat surface.
    const Drawing rough{surface(noise(texels, texels, 48))};
    const auto before = draw(renderer, rough, false);
    const auto after = draw(renderer, rough, true);
    double sums[2]{}, steps[2]{};
    for (size_t i = 0; i < before.size(); i += 4) {
        sums[0] += before[i];
        sums[1] += after[i];
        assert(after[i] == after[i + 1] && after[i] == after[i + 2]);
        if (i % (side * 4)) {
            steps[0] += std::abs(before[i] - before[i - 4]);
            steps[1] += std::abs(after[i] - after[i - 4]);
        }
    }
    std::printf("grain: steps %.2f, were %.2f. mean %.2f, was %.2f\n",
                steps[1] / (side * side), steps[0] / (side * side),
                sums[1] / (side * side), sums[0] / (side * side));
    assert(steps[1] > 1.5 * steps[0]);
    assert(std::abs(sums[1] - sums[0]) < side * side);

    // The edge of a letter, a crack or a beam stays as it was painted.
    for (const float dark : {0.05F, 0.2F}) {
        State edge = surface(image([&](float x, float) {
            const float grey = x < texels / 2 ? dark : 0.6F;
            return Color{grey, grey, grey, 1};
        }));
        edge.address = Address::clamp;
        const double frayed = fraying(draw(renderer, {edge}, true));
        std::printf("edge from %.2f: steps along it %.3f\n", dark, frayed);
        assert(frayed < 0.8);
    }

    // What only lies on a surface leaves the grain to that surface.
    State thin = surface(noise());
    thin.depth_write = false;
    assert(draw(renderer, {thin}, true) ==
           draw(renderer, {smooth(noise())}, true));

    const Drawing flat{surface(
        image([](float, float) { return Color{0.5F, 0.25F, 0.75F, 1}; }))};
    assert(draw(renderer, flat, true) == draw(renderer, flat, false));
}

// Each of these is the same picture with fine textures and without.
static void untouched(Renderer &renderer)
{
    const auto same = [&](const char *what, const Drawing &drawing) {
        const double apart = difference(draw(renderer, drawing, true),
                                        draw(renderer, drawing, false));
        if (apart > 0) {
            std::printf("%s changes by %.3f\n", what, apart);
        }
        assert(apart == 0);
    };
    Drawing drawing{surface(noise())};
    drawing.state.screen = true;
    same("the screen", drawing);
    drawing = {surface(noise())};
    drawing.state.filter = Filter::nearest;
    same("a hard filter", drawing);
    // A panel in front of the world. Its clear texels keep their color to
    // themselves only in the image as it came.
    drawing = {smooth(noise())};
    drawing.state.depth_test = false;
    same("a panel", drawing);
    same("a ramp", {surface(noise(texels, 8), texels, 8)});
    drawing = {surface(noise())};
    drawing.state.projector = identity;
    same("a cast light", drawing);

    // The flat first image has no grain. The slopes and the image that they
    // move are to stay.
    const auto flat =
        image([](float, float) { return Color{0.2F, 0.2F, 0.2F, 1}; });
    drawing = {surface(flat)};
    drawing.state.bump = true;
    drawing.state.stage_count = 3;
    drawing.state.layers[0] = make_texture(texels, texels, noise());
    drawing.state.layers[1] = make_texture(texels, texels, noise());
    same("a map of slopes", drawing);

    // A far surface shows the mix of the game's smaller levels that it asks
    // for, or none of them.
    for (const uint32_t width : {texels / 4, texels * 3 / 8, texels * 7 / 10}) {
        for (const auto filter : {MipFilter::linear, MipFilter::none}) {
            drawing = {surface(noise()), width};
            drawing.state.stages[0].mips = filter;
            drawing.state.texture = make_texture(
                texels, texels, noise(),
                {noise(texels / 2, texels / 2), noise(texels / 4, texels / 4)});
            same(filter == MipFilter::none ? "a far surface without levels"
                                           : "a far surface",
                 drawing);
        }
    }
}

// A slanted floor shows no line where one level gives way to the next.
static void levels(Renderer &renderer)
{
    const auto dark = [](float, float) { return Color{0, 0, 0, 1}; };
    const auto light = [](float, float) { return white; };
    Drawing drawing{surface(image(light)), texels * 7 / 10};
    drawing.state.texture = make_texture(texels, texels, image(light),
                                         {image(dark, texels / 2, texels / 2)});
    const auto pixels = draw(renderer, drawing, true);
    assert(pixels[0] > 64 && pixels[0] < 192);
}

// An image is sharp from its first picture on. One that the game writes over
// in every fourth picture never is, and one that it wrote over once is again
// after a while.
static void changing(Renderer &renderer)
{
    const auto show = [&](uint64_t revision, int pictures, bool fine) {
        Drawing drawing{surface({noise()})};
        drawing.state.texture =
            make_texture(texels, texels, noise(), {}, revision);
        drawing.pictures = pictures;
        return draw(renderer, drawing, fine);
    };
    const auto soft = show(1, 1, false), sharp = show(1, 1, true);
    assert(soft != sharp && show(1, 10, true) == sharp);
    assert(show(2, 8, true) == soft && show(2, 9, true) == sharp);

    const Vertex corners[] = {{-1, 1, 0.5F, 0, 0},
                              {1, 1, 0.5F, 1, 0},
                              {-1, -1, 0.5F, 0, 1},
                              {1, -1, 0.5F, 1, 1}};
    const auto last = [&](bool fine) {
        renderer.quality({.antialias = false, .fine_textures = fine});
        State s;
        for (int i = 0; i < 16; ++i) {
            if (i % 4 == 0) {
                s = surface(noise());
                s.texture = make_texture(texels, texels, noise(), {}, 2 + i);
            }
            Builder b(side, side);
            b.draw(s, corners);
            renderer.submit(b.finish());
        }
        return renderer.readback();
    };
    assert(last(true) == last(false));
}

// One that Metal fails at is not shown from then on.
static void failing()
{
    auto image = [MTLCreateSystemDefaultDevice()
        newTextureWithDescriptor:
            [MTLTextureDescriptor
                texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                             width:2
                                            height:2
                                         mipmapped:NO]];
    for (const bool fails : {false, true}) {
        Commands *commands = [Commands new];
        commands.status = MTLCommandBufferStatusScheduled;
        Enlargement larger{image, (id<MTLCommandBuffer>)(id)commands};
        assert(larger.get() == image && larger.commands);
        commands.status = fails ? MTLCommandBufferStatusError
                                : MTLCommandBufferStatusCompleted;
        for (int i = 0; i < 2; ++i) {
            assert(larger.get() == (fails ? nil : image) && !larger.commands);
        }
    }
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        ShaderInput shaders;
        if (!shaders.parse(argc, argv)) {
            return 2;
        }
        if (!MTLCreateSystemDefaultDevice()) {
            std::puts("Metal device unavailable");
            return 77;
        }
        Renderer renderer(shaders.directory, shaders.mode);
        edges(renderer);
        seams(renderer);
        grain(renderer);
        untouched(renderer);
        levels(renderer);
        changing(renderer);
        failing();
        std::puts("fine textures ok");
    }
    return 0;
}
