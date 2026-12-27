// offscreen replay on an actual device. no camera, display or game required
#include "metal/renderer.h"
#include "tests/metal.h"

#include <cassert>
#include <cstdio>
#include <random>
#include <set>
#include <stdexcept>

@interface TestLayer : CAMetalLayer
@property(atomic) unsigned requests;
@property(atomic) bool broken;
@property(strong) dispatch_semaphore_t copying;
@property(strong) dispatch_semaphore_t entered;
@property(strong) dispatch_semaphore_t resume;
@end

@implementation TestLayer
- (id<CAMetalDrawable>)nextDrawable
{
    self.requests += 1;
    if (self.broken) {
        return (id<CAMetalDrawable>)self;
    }
    if (self.entered && self.requests == 1) {
        dispatch_semaphore_signal(self.entered);
        auto status = dispatch_semaphore_wait(
            self.resume, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC));
        assert(status == 0);
    }
    return self.entered ? [super nextDrawable] : nil;
}
- (id<MTLTexture>)texture
{
    if (self.copying) {
        dispatch_semaphore_signal(self.copying);
        auto status = dispatch_semaphore_wait(
            self.resume, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC));
        assert(status == 0);
    }
    // A drawable whose backing texture was lost before the display copy.
    return nil;
}
@end

using namespace ngb;
using namespace ngb::frame;

using Pixel = std::array<uint8_t, 4>;

constexpr Pixel red{255, 0, 0, 255};
constexpr Pixel green{0, 255, 0, 255};
constexpr Pixel blue{0, 0, 255, 255};
constexpr Pixel black{0, 0, 0, 255};
constexpr Vertex strip[] = {{-1, 1, 0.5F, 0, 0},
                            {1, 1, 0.5F, 1, 0},
                            {-1, -1, 0.5F, 0, 1},
                            {1, -1, 0.5F, 1, 1}};

static Pixel at(const std::vector<uint8_t> &pixels, size_t x, size_t y,
                size_t width = 8)
{
    size_t i = 4 * (x + width * y);
    return {pixels[i], pixels[i + 1], pixels[i + 2], pixels[i + 3]};
}

static Frame checker(bool indexed)
{
    Builder b(8, 8);
    constexpr uint8_t pixels[] = {255, 0, 0,   255, 0, 255, 0, 255,
                                  0,   0, 255, 255, 0, 0,   0, 255};
    State s;
    s.texture = make_texture(2, 2, pixels);
    if (indexed) {
        uint32_t indices[] = {0, 1, 2, 2, 1, 3};
        b.draw(s, strip, indices);
        indices[0] = 100;
    } else {
        s.primitive = Primitive::strip;
        b.draw(s, strip);
    }
    return b.finish();
}

static void sampling(Renderer &renderer)
{
    renderer.submit(checker(true));
    auto pixels = renderer.readback();
    assert(pixels.size() == 8 * 8 * 4);
    for (unsigned y = 0; y < 8; ++y) {
        for (unsigned x = 0; x < 8; ++x) {
            Pixel expected =
                y < 4 ? (x < 4 ? red : green) : (x < 4 ? blue : black);
            assert(at(pixels, x, y) == expected);
        }
    }
    renderer.submit(checker(false));
    assert(renderer.readback() == pixels);
}

static void shared_allocation(Renderer &renderer)
{
    // Two immutable assets can be subobjects of the same scene owner.
    // Their images must stay distinct.
    auto half = [](float center) {
        std::vector<Vertex> vertices(std::begin(strip), std::end(strip));
        for (auto &v : vertices) {
            v.x = v.x * 0.5F + center;
        }
        return MeshData(std::move(vertices), {});
    };
    struct Tiles {
        Image left, right;
        MeshData first, second;
    };
    auto tiles = std::make_shared<Tiles>(Tiles{{{}, 1, 1, {255, 0, 0, 255}},
                                               {{}, 1, 1, {0, 255, 0, 255}},
                                               half(-0.5F),
                                               half(0.5F)});
    Builder builder(8, 8);
    State state;
    state.primitive = Primitive::strip;
    state.texture = Texture(tiles, &tiles->left);
    builder.draw_mesh(state, Geometry(tiles, &tiles->first));
    state.texture = Texture(tiles, &tiles->right);
    builder.draw_mesh(state, Geometry(tiles, &tiles->second));
    renderer.submit(builder.finish());
    auto pixels = renderer.readback();
    assert(at(pixels, 1, 4) == red && at(pixels, 6, 4) == green);

    // Shared pictures have the same aliasing rules as textures.
    Builder left(8, 8), right(8, 8);
    left.clear({1, 0, 0, 1});
    right.clear({0, 1, 0, 1});
    auto pair = std::make_shared<std::pair<Frame, Frame>>(left.finish(),
                                                          right.finish());
    state.texture.reset();
    state.snapshot = builder.image({pair, &pair->first});
    builder.draw_mesh(state, Geometry(tiles, &tiles->first));
    state.snapshot = builder.image({pair, &pair->second});
    builder.draw_mesh(state, Geometry(tiles, &tiles->second));
    renderer.submit(builder.finish());
    pixels = renderer.readback();
    assert(at(pixels, 1, 4) == red && at(pixels, 6, 4) == green);
}

static Frame layered(bool split)
{
    Builder builder(8, 8);
    State state;
    state.primitive = Primitive::strip;
    state.texture = make_texture(1, 1, red);
    builder.draw(state, strip);
    // Somebody has to want an image, or it ends no pass.
    if (split) {
        builder.keep(builder.snapshot());
    }
    state.texture = make_texture(1, 1, green);
    state.world[12] = 1;
    state.world[14] = -0.25F;
    builder.draw(state, strip);
    if (split) {
        builder.keep(builder.snapshot());
    }
    state.texture = make_texture(1, 1, blue);
    state.world = identity;
    state.world[14] = 0.125F;
    builder.draw(state, strip); // behind both
    return builder.finish();
}

static void snapshots(Renderer &renderer)
{
    renderer.submit(layered(false));
    auto pixels = renderer.readback();
    assert(at(pixels, 1, 4) == red);
    assert(at(pixels, 6, 4) == green);
    renderer.submit(layered(true));
    assert(renderer.readback() == pixels);

    Builder b(8, 8);
    b.clear({0, 1, 0, 1});
    auto first = b.snapshot();
    State s;
    s.primitive = Primitive::strip;
    s.texture = make_texture(1, 1, blue);
    b.draw(s, strip);
    b.snapshot();
    s.texture.reset();
    s.snapshot = first;
    s.screen = true;
    s.depth_write = s.depth_test = false;
    s.blend = Blend::alpha;
    const Color half{1, 1, 1, 128.F / 255};
    Vertex rect[] = {{2, 2, 0, 0, 0, half},
                     {6, 2, 0, 0, 0, half},
                     {2, 6, 0, 0, 0, half},
                     {6, 6, 0, 0, 0, half}};
    b.draw(s, rect);
    renderer.submit(b.finish());
    pixels = renderer.readback();
    assert(at(pixels, 1, 1) == blue);
    assert(at(pixels, 6, 6) == blue);
    Pixel mixed = at(pixels, 2, 5);
    assert(mixed[0] == 0 && mixed[3] == 191);
    assert(mixed[1] >= 127 && mixed[1] <= 129);
    assert(mixed[2] >= 126 && mixed[2] <= 128);
}

static void stages(Renderer &renderer)
{
    Builder b(8, 8);
    State s;
    s.primitive = Primitive::strip;
    s.texture = make_texture(1, 1, red);
    s.layers[0] = make_texture(1, 1, Pixel{0, 255, 0, 128});
    s.stage_count = 2;
    s.stages[0] = {Combine::modulate, Combine::current};
    s.stages[1] = {Combine::blend_texture_alpha, Combine::current};
    b.draw(s, strip);
    renderer.submit(b.finish());
    auto mixed = at(renderer.readback(), 4, 4);
    assert(mixed[0] == 127 && mixed[1] == 128 && mixed[3] == 255);

    s.stage_count = 3;
    s.factor = {0.5F, 1, 1, 0.25F};
    s.stages[1] = {Combine::blend_factor_alpha, Combine::current};
    s.stages[2] = {Combine::modulate_factor, Combine::modulate_factor};
    b.draw(s, strip);
    renderer.submit(b.finish());
    assert((at(renderer.readback(), 4, 4) == Pixel{96, 64, 0, 64}));

    s.stage_count = 3;
    s.bump = true;
    s.layers[0] = make_texture(1, 1, Pixel{255, 128, 255, 255});
    // U=+1 displaces u from zero to a half
    constexpr uint8_t lookup[] = {0, 255, 0, 255, 0, 0, 255, 255};
    s.layers[1] = make_texture(2, 1, lookup);
    b.draw(s, strip);
    renderer.submit(b.finish());
    assert((at(renderer.readback(), 4, 4) == Pixel{255, 0, 255, 255}));

    // An untextured second stage scales the previous stage. The green
    // channel saturates, while the other three retain distinct scales.
    s = {};
    s.primitive = Primitive::strip;
    s.stage_count = 2;
    s.texture = make_texture(1, 1, Pixel{128, 200, 40, 96});
    s.factor = {0.25F, 1.F, 0.75F, 0.75F};
    s.stages[0] = {Combine::texture, Combine::texture};
    s.stages[1] = {Combine::modulate_factor_2x, Combine::modulate_factor_2x};
    b.draw(s, strip);
    renderer.submit(b.finish());
    assert((at(renderer.readback(), 4, 4) == Pixel{64, 255, 60, 144}));

    s.texture = make_texture(1, 1, Pixel{51, 26, 70, 19});
    s.stages[1] = {Combine::current_4x, Combine::current_4x};
    b.draw(s, strip);
    renderer.submit(b.finish());
    assert((at(renderer.readback(), 4, 4) == Pixel{204, 104, 255, 76}));

    // A queued mesh color takes the place of the vertex color. The vertex
    // color must not show, though the vertex alpha still does.
    s = {};
    s.primitive = Primitive::strip;
    s.stage_count = 1;
    s.texture = make_texture(1, 1, Pixel{255, 128, 255, 128});
    s.factor = {1, 0.5F, 0.4F, 0};
    s.stages[0] = {Combine::texture_factor, Combine::modulate};
    auto tinted = std::to_array(strip);
    for (auto &vertex : tinted) {
        vertex.color = {0, 0.2F, 1, .5F};
    }
    b.draw(s, tinted);
    renderer.submit(b.finish());
    assert((at(renderer.readback(), 4, 4) == Pixel{255, 64, 102, 64}));

    // Stage 29 material. Color blends by the second texture's alpha.
    // Opacity adds that texture times diffuse to the previous result.
    s = {};
    s.primitive = Primitive::strip;
    s.stage_count = 2;
    s.texture = make_texture(1, 1, Pixel{255, 0, 0, 64});
    s.layers[0] = make_texture(1, 1, Pixel{0, 255, 0, 128});
    s.stages[0] = {Combine::modulate, Combine::modulate};
    s.stages[1] = {Combine::blend_texture_alpha, Combine::multiply_add};
    auto faded = std::to_array(strip);
    for (auto &vertex : faded) {
        vertex.color = {1, 1, 1, .5F};
    }
    b.draw(s, faded);
    renderer.submit(b.finish());
    assert((at(renderer.readback(), 4, 4) == Pixel{127, 128, 0, 96}));

    // A stage part fading to another image. The factor's alpha blends the
    // second image over the first. Opacity is that image's alpha times the
    // vertex alpha, and the first image's alpha has no part in it.
    s.factor = {1, 1, 1, 0.25F};
    s.stages[1] = {Combine::blend_factor_alpha, Combine::texture_diffuse};
    b.draw(s, faded);
    renderer.submit(b.finish());
    assert((at(renderer.readback(), 4, 4) == Pixel{191, 64, 0, 64}));

    // force the last mip from a magnified first level
    s = {};
    s.primitive = Primitive::strip;
    s.stage_count = 1;
    s.stages[0] = {Combine::texture, Combine::current, 10};
    std::vector<uint8_t> level0(std::begin(lookup), std::end(lookup));
    std::vector<std::vector<uint8_t>> mips{{255, 0, 0, 255}};
    s.texture =
        std::make_shared<const Image>(ImageVersion{}, 2, 1, level0, mips);
    b.draw(s, strip);
    renderer.submit(b.finish());
    assert(at(renderer.readback(), 4, 4) == red);
    // no bias counts for a stage that reads only the first level
    s.stages[0].mips = MipFilter::none;
    b.draw(s, strip);
    renderer.submit(b.finish());
    assert(at(renderer.readback(), 4, 4) == at(level0, 1, 0));
}

static void stencil(Renderer &renderer)
{
    Builder b(8, 8);
    State state;
    state.primitive = Primitive::strip;
    state.stencil = Stencil::replace;
    state.stencil_ref = 1;
    state.texture = make_texture(1, 1, red);
    b.draw(state, strip);
    state.stencil = Stencil::invert;
    state.stencil_ref = 0;
    state.world[12] = 1;
    state.texture = make_texture(1, 1, blue);
    b.draw(state, strip);
    b.snapshot();
    state.world = identity;
    state.stencil = Stencil::equal_zero;
    state.stencil_ref = 2;
    state.texture = make_texture(1, 1, green);
    b.draw(state, strip);
    state.texture = make_texture(1, 1, blue);
    b.draw(state, strip);
    renderer.submit(b.finish());
    auto result = renderer.readback();
    assert(at(result, 1, 4) == red);
    assert(at(result, 6, 4) == green);

    // Seed the high bit. Replace only the low two bits on both sides,
    // then clear the entire byte on the right as a material draw does.
    state.stencil = Stencil::replace_all;
    state.stencil_ref = 0x80;
    state.texture = make_texture(1, 1, red);
    b.draw(state, strip);
    state.stencil = Stencil::replace;
    state.stencil_ref = 2;
    b.draw(state, strip);
    state.world[12] = 1;
    state.stencil = Stencil::replace_all;
    state.stencil_ref = 0;
    b.draw(state, strip);
    state.world = identity;
    state.stencil = Stencil::equal;
    state.texture = make_texture(1, 1, blue);
    b.draw(state, strip);
    state.stencil_ref = 0x82;
    state.texture = make_texture(1, 1, green);
    b.draw(state, strip);
    renderer.submit(b.finish());
    result = renderer.readback();
    assert(at(result, 1, 4) == green);
    assert(at(result, 6, 4) == blue);

    // Only the right half holds the whole reference byte. The left half
    // holds 0x7e, which matches it in the low two bits.
    auto draw = [&](Stencil test, uint8_t reference, Pixel color) {
        state.stencil = test;
        state.stencil_ref = reference;
        state.texture = make_texture(1, 1, color);
        b.draw(state, strip);
    };
    auto halves = [&] {
        draw(Stencil::replace_all, 0x7e, red);
        state.world[12] = 1;
        draw(Stencil::replace_all, 0xfe, red);
        state.world = identity;
    };
    // The first draw paints that half alone and zeroes its byte, so the
    // second paints nothing.
    halves();
    draw(Stencil::equal_zero_all, 0xfe, green);
    draw(Stencil::equal_zero_all, 0xfe, blue);
    renderer.submit(b.finish());
    result = renderer.readback();
    assert(at(result, 1, 4) == red);
    assert(at(result, 6, 4) == green);
    // All eight bits are zero there, and the other half keeps its own.
    halves();
    draw(Stencil::equal_zero_all, 0xfe, red);
    draw(Stencil::equal, 0, green);
    draw(Stencil::equal, 0x7e, blue);
    renderer.submit(b.finish());
    result = renderer.readback();
    assert(at(result, 1, 4) == blue);
    assert(at(result, 6, 4) == green);

    // A mark on the right leaves the color and the other seven bits there.
    draw(Stencil::replace_all, 0x7e, red);
    state.world[12] = 1;
    draw(Stencil::mark, 0x80, blue);
    state.world = identity;
    draw(Stencil::unmarked, 0x80, green);
    renderer.submit(b.finish());
    result = renderer.readback();
    assert(at(result, 1, 4) == green);
    assert(at(result, 6, 4) == red);
    draw(Stencil::replace_all, 0x7e, red);
    state.world[12] = 1;
    draw(Stencil::mark, 0x80, blue);
    state.world = identity;
    draw(Stencil::equal, 0xfe, blue);
    renderer.submit(b.finish());
    result = renderer.readback();
    assert(at(result, 1, 4) == red);
    assert(at(result, 6, 4) == blue);
}

static void depth_bias(Renderer &renderer)
{
    Builder b(8, 8);
    State s;
    s.primitive = Primitive::strip;
    s.texture = make_texture(1, 1, red);
    b.draw(s, strip);
    // A nearly coplanar decal. Only the left half has a bias.
    s.world[14] = 1.0e-7F;
    s.world[12] = -1;
    s.texture = make_texture(1, 1, blue);
    s.depth_offset = {-7, -7 / 4.0F};
    b.draw(s, strip);
    s.world[12] = 1;
    s.depth_offset = {};
    b.draw(s, strip);
    renderer.submit(b.finish());
    auto pixels = renderer.readback();
    assert(at(pixels, 2, 4) == blue);
    assert(at(pixels, 6, 4) == red);
}

// Cover the columns of an image 8 wide from left to right, at a depth that runs
// evenly between two.
static std::array<Vertex, 4> wall(float left, float right, float near,
                                  float far)
{
    const float x = left / 4 - 1, y = right / 4 - 1;
    return {{{x, 1, near}, {y, 1, far}, {x, -1, near}, {y, -1, far}}};
}

static void depth_pass(Renderer &renderer)
{
    auto pass = Builder::depth_pass(8, 4, 0.875F, 0);
    State s;
    s.primitive = Primitive::strip;
    // The second wall stands in front of the first in one column and behind it
    // in another. Behind the depth of the clear nothing shows.
    pass.draw(s, wall(0, 3, 0.5F, 0.5F));
    pass.draw(s, wall(2, 3, 0.25F, 0.25F));
    pass.draw(s, wall(1, 2, 0.75F, 0.75F));
    pass.draw(s, wall(3, 4, 1, 1));
    // The depth of this one gains 1/8 from each column to the next, and starts
    // half of that before the center of its first. One slope of its own pushes
    // it back by another 1/8.
    s.depth_offset = {0, 1};
    pass.draw(s, wall(5, 8, 0.25F, 0.625F));
    const auto drawn = std::make_shared<const Frame>(pass.finish());
    const auto &frame = *drawn;
    assert(frame.depth_only() && pass.finish().depth_only());
    constexpr std::array<float, 8> stored{0.5F,   0.5F,    0.25F,   0.875F,
                                          0.875F, 0.4375F, 0.5625F, 0.6875F};
    const auto depths = renderer.depths(frame);
    assert(depths.size() == 8 * 4);
    for (size_t i = 0; i < depths.size(); ++i) {
        assert(std::abs(depths[i] - stored[i % 8]) < 0x1p-22F);
    }

    // Look at it with a wall of its own size at one depth. The right end of the
    // wall can lie further along the image, and further away as well.
    struct Place {
        float left, right, depth, w = 1;
    };
    auto seen = [&](Filter filter, Place place) {
        Builder b(8, 4);
        b.clear({0, 0, 1, 1});
        State t;
        t.primitive = Primitive::strip;
        t.receiver.emplace(Receiver{b.depth_image(drawn),
                                    {0.2F, 0, 0.8F},
                                    {0.4F, 0.8F, 0},
                                    {0.6F, 0.2F, 0.8F}});
        t.filter = filter;
        auto corners = wall(0, 8, 0, 0);
        for (size_t i = 0; i < corners.size(); ++i) {
            const float w = i % 2 ? place.w : 1;
            corners[i].extra_uv = {(i % 2 ? place.right : place.left) * w,
                                   0.5F * w, place.depth * w, w};
        }
        b.draw(t, corners);
        renderer.submit(b.finish());
        return renderer.readback();
    };
    // Give the share of the light that reaches each column.
    using Row = std::array<float, 8>;
    auto expect = [&](Filter filter, Place place, Row light) {
        const auto pixels = seen(filter, place);
        for (size_t x = 0; x < light.size(); ++x) {
            const bool lit = light[x] >= 0.5F;
            const std::array<float, 4> color{
                0.2F + (lit ? 0.6F : light[x] * 0.4F),
                lit ? 0.2F : light[x] * 0.8F, lit ? 1 : 0.8F, 0};
            const auto pixel = at(pixels, x, 2);
            for (unsigned i = 0; i < 4; ++i) {
                assert(std::abs(float(pixel[i]) - 255 * color[i]) <= 1);
            }
        }
    };
    // A point as far as the image is on it, not behind it.
    expect(Filter::nearest, {0, 1, 0.5F}, {1, 1, 0, 1, 1, 0, 1, 1});
    expect(Filter::nearest, {0, 1, std::nextafter(0.5F, 1.0F)},
           {0, 0, 0, 1, 1, 0, 1, 1});
    // Two texels further along, the last two columns look past the image.
    expect(Filter::nearest, {0.25F, 1.25F, 0.96875F}, {0, 0, 0, 0, 0, 0, 1, 1});
    // Nothing lies beyond the greatest depth, so past the image there is light
    // however far the point is. Before the image starts, all points are lit.
    expect(Filter::nearest, {0.25F, 1.25F, 3}, {0, 0, 0, 0, 0, 0, 1, 1});
    expect(Filter::nearest, {0, 1, -3}, {1, 1, 1, 1, 1, 1, 1, 1});
    // Each column looks a quarter of a texel into the next one, whose answer it
    // mixes in by that much. The last mixes in the light outside.
    expect(Filter::linear, {0.03125F, 1.03125F, 0.59375F},
           {0, 0, 0.25F, 1, 0.75F, 0, 0.25F, 1});
    expect(Filter::linear, {0.03125F, 1.03125F, 0.96875F},
           {0, 0, 0, 0, 0, 0, 0, 0.25F});
    // The right end is three times as far away as the left. The columns look at
    // texels 1, 3, 4, 5, 6, 6, 7 and 7.
    expect(Filter::nearest, {0, 1, 0.5F, 3}, {1, 1, 1, 0, 1, 1, 1, 1});
    // Behind the light a point has no place in the image. The wall passes the
    // light between the fourth column and the fifth.
    expect(Filter::nearest, {0.5F, 0.5F, 0.96875F, -1},
           {0, 0, 0, 0, 1, 1, 1, 1});
    // Any vertex can bring its own w, and what it carries is divided by it.
    {
        Builder b(8, 4);
        State t;
        t.primitive = Primitive::strip;
        t.texture = make_texture(
            2, 1, std::array<uint8_t, 8>{255, 0, 0, 255, 0, 0, 255, 255});
        t.filter = Filter::nearest;
        auto corners = wall(0, 8, 0, 0);
        for (size_t i = 0; i < corners.size(); ++i) {
            const float w = i % 2 ? 3 : 1;
            corners[i].x *= w;
            corners[i].y *= w;
            corners[i].rhw = w;
            corners[i].u = i % 2;
        }
        b.draw(t, corners);
        renderer.submit(b.finish());
        const auto pixels = renderer.readback();
        // Halfway along the texture is three quarters along the wall.
        for (size_t x = 0; x < 8; ++x) {
            assert(at(pixels, x, 2) == (x < 6 ? red : blue));
        }
    }
    try {
        renderer.submit(frame);
        assert(false);
    } catch (const std::invalid_argument &) {
    }
}

// Two strips test one half of a mesh each, before and after a wall in front of
// some of its columns. Give the frame's counts for before, after, and for a
// strip that an image cuts in half.
static Frame tested(unsigned columns, bool ask = true)
{
    Builder b(8, 8);
    if (ask) {
        b.count();
    }
    State test;
    test.primitive = Primitive::strip;
    test.depth_write = false;
    auto half = [&](uint32_t counter, float left) {
        test.counter = counter;
        b.draw(test, wall(left, left + 4, 0.5F, 0.5F));
    };
    half(1, 0);
    half(1, 4);
    State s;
    s.primitive = Primitive::strip;
    s.texture = make_texture(1, 1, green);
    if (columns) {
        b.draw(s, wall(0, float(columns), 0.25F, 0.25F));
    }
    half(2, 0);
    // The other half goes into a pass of its own.
    b.keep(b.snapshot());
    half(2, 4);
    test.alpha_test = true;
    test.texture = make_texture(
        2, 1, std::array<uint8_t, 8>{255, 0, 0, 0, 255, 0, 0, 255});
    test.counter = 3;
    b.draw(test, strip);
    // This one lies behind the mesh, which hides nothing. Beside it nothing
    // covers the color that the mesh would leave.
    s.texture = make_texture(1, 1, blue);
    b.draw(s, wall(0, 7, 0.75F, 0.75F));
    return b.finish();
}

static void counts(Renderer &renderer)
{
    const auto quality = renderer.quality();
    for (const bool sharp : {false, true}) {
        renderer.quality({.antialias = false, .sharp = sharp});
        for (const unsigned columns : {0, 4, 8}) {
            const auto frame = tested(columns);
            assert(!frame.counts()->samples());
            renderer.submit(frame);
            // The answer comes as the second submission after this one gets the
            // same place in the queue, and not before.
            renderer.submit(checker(true));
            assert(!frame.counts()->samples());
            renderer.submit(checker(true));
            const auto *samples = frame.counts()->samples();
            assert(samples);
            const uint64_t left = 8 * (8 - columns);
            const uint64_t cut = 8 * std::min(4U, 8 - columns);
            assert((*samples == std::vector<uint64_t>{64, left, cut}));
            renderer.submit(frame);
            const auto pixels = renderer.readback();
            const auto shown = renderer.shown();
            for (unsigned x = 0; x < 8; ++x) {
                assert(at(pixels, (2 * x + 1) * shown.width / 16,
                          shown.height / 2 - 1,
                          shown.width) == (x < columns ? green
                                           : x < 7     ? blue
                                                       : black));
            }
        }
    }
    renderer.quality(quality);
    // Nobody asks here, and an image inside of another picture counts nothing.
    assert(!tested(4, false).counts());
    renderer.submit(tested(4, false));
    const auto inner = std::make_shared<const Frame>(tested(4));
    Builder outer(8, 8);
    outer.count();
    State s;
    s.primitive = Primitive::strip;
    s.snapshot = outer.image(inner);
    outer.draw(s, strip);
    const auto frame = outer.finish();
    renderer.submit(frame);
    const auto pixels = renderer.readback();
    assert(at(pixels, 1, 3) == green && at(pixels, 6, 3) == blue);
    assert(frame.counts()->samples()->empty() && !inner->counts()->samples());
}

// An image that an earlier frame kept, and a copy of that image. A renderer
// that has not drawn the earlier frame leaves out whatever shows either.
static void kept_images(Renderer &renderer, const ShaderInput &shaders)
{
    auto fill = [](Builder &b, Pixel color) {
        State s;
        s.primitive = Primitive::strip;
        s.texture = make_texture(1, 1, color);
        b.draw(s, strip);
    };
    auto show = [](Builder &b, uint32_t image) {
        State s;
        s.primitive = Primitive::strip;
        s.depth_test = false;
        s.snapshot = image;
        b.draw(s, strip);
    };
    Builder first(8, 8);
    fill(first, red);
    const auto token = first.keep(first.snapshot());
    renderer.submit(first.finish());
    const auto last = renderer.readback();
    Builder alone(8, 8);
    show(alone, alone.outer(1));
    bool refused = false;
    try {
        renderer.submit(alone.finish());
    } catch (const std::invalid_argument &) {
        refused = true;
    }
    assert(refused && renderer.readback() == last);
    Renderer other(shaders.directory, shaders.mode);
    for (int copies = 0; copies < 3; ++copies) {
        Builder b(8, 8);
        fill(b, green);
        auto image = b.kept(token);
        for (int i = 0; i < copies; ++i) {
            Builder copy(8, 8);
            show(copy, copy.outer(image));
            image = b.image(std::make_shared<const Frame>(copy.finish()));
        }
        show(b, image);
        const auto frame = b.finish();
        renderer.submit(frame);
        assert(at(renderer.readback(), 4, 4) == red);
        other.submit(frame);
        assert(at(other.readback(), 4, 4) == green);
        // As an image of its own it has something under the trail to show.
        Builder later(8, 8);
        fill(later, blue);
        later.snapshot();
        show(later, later.image(std::make_shared<const Frame>(frame)));
        const auto around = later.finish();
        renderer.submit(around);
        assert(at(renderer.readback(), 4, 4) == red);
        other.submit(around);
        assert(at(other.readback(), 4, 4) == green);
    }
}

// A renderer lets go of an image once no frame can ask for it.
static void kept_images_released(Renderer &renderer)
{
    constexpr unsigned side = 256;
    std::shared_ptr<const Capture> token;
    auto keep = [&](unsigned frames) {
        for (unsigned i = 0; i < frames; ++i) {
            @autoreleasepool {
                Builder b(side, side);
                b.clear({1, 0, 0, 1});
                token = b.keep(b.snapshot());
                renderer.submit(b.finish());
            }
        }
        renderer.drain();
        return renderer.device().currentAllocatedSize;
    };
    const auto before = keep(8);
    const auto after = keep(200);
    std::printf("Images kept by 200 frames, %zu bytes before and %zu after\n",
                size_t(before), size_t(after));
    assert(after < before + size_t(20) * side * side * 4);

    // Stop drawing the mirror. Even if nobody needs another shared image,
    // ordinary frames must retire its texture as soon as its owner is gone.
    assert(!renderer.picture_cache().pictures);
    {
        Builder mirror(side, side), b(side, side);
        mirror.clear({0, 1, 0, 1});
        auto image = std::make_shared<const Frame>(mirror.finish());
        State s;
        s.primitive = Primitive::strip;
        s.snapshot = b.image(image);
        b.draw(s, strip);
        renderer.submit(b.finish());
        const auto cache = renderer.picture_cache();
        assert(cache.pictures == 1 && cache.bytes >= side * side * 4);
    }
    renderer.submit(checker(true));
    renderer.drain();
    assert(!renderer.picture_cache().pictures &&
           !renderer.picture_cache().bytes);
}

static void dissolve(Renderer &renderer)
{
    Builder old(8, 8), b(8, 8);
    old.clear({1, 0, 0, 64.F / 255});

    // QUAD_BLEND_CONSTANT_ALPHA uses the same color for both texture
    // modulation and the blend constant. Stored alpha survives the mix.
    b.clear({0, 0, 1, 1});
    State s;
    s.primitive = Primitive::strip;
    s.snapshot = b.image(std::make_shared<const Frame>(old.finish()));
    s.blend = Blend::constant_alpha;
    s.blend_color = {1, 1, 1, 127.F / 255};
    s.stage_count = 1;
    s.stages[0] = {Combine::modulate, Combine::modulate};
    auto quad = std::to_array(strip);
    for (auto &vertex : quad) {
        vertex.color = s.blend_color;
    }
    b.draw(s, quad);
    renderer.submit(b.finish());
    auto pixel = at(renderer.readback(), 4, 3);
    assert(pixel[0] == 127 && pixel[1] == 0 && pixel[2] == 128);
    // 64 * (127 / 255)^2 + 255 * (128 / 255)
    assert(pixel[3] >= 143 && pixel[3] <= 145);
}

// The place in the image can come from the place in the world.
static void projected(Renderer &renderer)
{
    Builder seen(8, 8);
    seen.clear({0, 1, 0, 1});
    State s;
    s.primitive = Primitive::strip;
    s.texture = make_texture(1, 1, blue);
    s.world[12] = 1;
    seen.draw(s, strip);
    Builder b(8, 8);
    s = {};
    s.primitive = Primitive::strip;
    s.snapshot = b.image(std::make_shared<const Frame>(seen.finish()));
    // Project the left edge to u=1, the right edge to u=0.
    s.projector = identity;
    (*s.projector)[0] = -0.5F;
    (*s.projector)[12] = 0.5F;
    b.draw(s, strip);
    renderer.submit(b.finish());
    auto pixels = renderer.readback();
    assert(at(pixels, 1, 4) == blue);
    assert(at(pixels, 6, 4) == green);
}

static void fog(Renderer &renderer)
{
    Builder b(8, 8);
    State s;
    s.primitive = Primitive::strip;
    s.texture = make_texture(1, 1, red);
    s.view_projection[15] = 2;
    s.fog = Fog{{0, 0, 1, 1}, 3, 1, 3, 1};
    b.draw(s, strip);
    renderer.submit(b.finish());
    assert((at(renderer.readback(), 4, 4) == Pixel{128, 0, 128, 255}));

    // A highlight of a half on the red is cut at one before the fog takes its
    // half. Cut after it, the red would come to three quarters.
    auto shiny = std::to_array(strip);
    for (auto &v : shiny) {
        v.specular = {0.5F, 0.5F, 0.5F, 0};
    }
    b.draw(s, shiny);
    renderer.submit(b.finish());
    assert((at(renderer.readback(), 4, 4) == Pixel{128, 64, 191, 255}));
}

static void presentation(Renderer &renderer)
{
    Builder b(8, 8);
    b.aspect(Aspect::standard);
    b.clear({0.25F, 1, 0, 0.5F});
    ngb::frame::Gamma ramp{};
    ramp[64] = 128;
    ramp[255] = 254;
    b.gamma(ramp);
    renderer.submit(b.finish());
    auto raw = renderer.readback();
    assert((at(raw, 3, 1) == Pixel{64, 255, 0, 128}));
    auto scaled = renderer.display_pixels(8, 8);
    assert(at(scaled, 3, 0) == black);
    assert(at(scaled, 3, 7) == black);
    assert((at(scaled, 3, 1) == Pixel{128, 254, 0, 255}));
    assert(renderer.readback() == raw);
    // The next frame has its own ramp, which is the plain one here.
    b.clear({0.25F, 1, 0, 0.5F});
    renderer.submit(b.finish());
    auto plain = renderer.display_pixels(8, 8);
    assert((at(plain, 3, 3) == Pixel{64, 255, 0, 255}));
    assert(renderer.readback() == raw);
}

static void quality(Renderer &renderer)
{
    assert(renderer.quality() == RenderQuality{});
    for (unsigned invalid : {0, 3, 32}) {
        try {
            renderer.quality({.anisotropy = invalid});
            assert(false);
        } catch (const std::invalid_argument &) {
        }
    }
    // Composite a pixel-aligned HUD marker after the 3D silhouette. The
    // capture taken between them should retain its original pixel values.
    std::shared_ptr<const Capture> between;
    const auto scene = [&] {
        Builder b(96, 64);
        Vertex wedge[] = {{-1, -1, 0.5F}, {-1, 0.9F, 0.5F}, {1, -0.7F, 0.5F}};
        b.draw({}, wedge);
        between = b.keep(b.snapshot());
        State hud;
        hud.screen = true;
        hud.texture = make_texture(1, 1, red);
        hud.primitive = Primitive::strip;
        hud.filter = Filter::linear;
        Vertex box[] = {{2, 2, 0}, {8, 2, 0}, {2, 8, 0}, {8, 8, 0}};
        b.draw(hud, box);
        return b.finish();
    };
    State whole;
    whole.screen = true;
    whole.primitive = Primitive::strip;
    const Vertex corners[] = {
        {0, 0, 0, 0, 0}, {96, 0, 0, 1, 0}, {0, 64, 0, 0, 1}, {96, 64, 0, 1, 1}};
    const auto capture = [&] {
        Builder b(96, 64);
        whole.snapshot = b.kept(between);
        b.draw(whole, corners);
        renderer.submit(b.finish());
        return renderer.readback();
    };
    renderer.quality({false, 1});
    renderer.submit(scene());
    auto original = renderer.readback();
    auto raw = capture();
    renderer.quality({});
    renderer.submit(scene());
    auto smooth = renderer.readback();
    assert(raw == capture());
    unsigned changed = 0, markers = 0;
    for (size_t i = 0; i < smooth.size(); i += 4) {
        auto x = i / 4 % 96;
        auto y = i / 4 / 96;
        assert(original[i + 3] == smooth[i + 3]);
        if (x >= 2 && x < 8 && y >= 2 && y < 8) {
            assert(smooth[i] == 255 && smooth[i + 1] == 0 &&
                   smooth[i + 2] == 0);
            ++markers;
        } else {
            assert(smooth[i] == smooth[i + 1] && smooth[i] == smooth[i + 2]);
            assert(original[i] == 0 || original[i] == 255);
            if (smooth[i] != original[i]) {
                assert(smooth[i] > 0 && smooth[i] < 255);
                ++changed;
            }
        }
    }
    assert(markers == 36 && changed > 40 && changed < 500);
    // The same scene as an image that covers another picture has the pixels
    // that it was shown with.
    Builder over(96, 64);
    whole.snapshot = over.image(std::make_shared<const Frame>(scene()));
    over.draw(whole, corners);
    renderer.submit(over.finish());
    assert(renderer.readback() == smooth);
    // Following tests compare exact, unfiltered render target values.
    renderer.quality({false, 1});
}

// A frame of 8 by 8 on a display with 1080 lines, so 240 by 135 pixels for one.
constexpr RenderQuality sharp_test{
    .antialias = false, .sharp = true, .display = {1920, 1080}};

static uint8_t level(const std::vector<uint8_t> &pixels, double x, double y)
{
    assert(pixels.size() == size_t(1920) * 1080 * 4);
    return at(pixels, size_t(x * 240), size_t(y * 135), 1920)[0];
}

static void sharp_size(Renderer &renderer)
{
    const auto shown = [&](Extent display, Aspect aspect) {
        renderer.quality({.sharp = true, .display = display});
        Builder b(8, 8);
        b.aspect(aspect);
        b.draw({.primitive = Primitive::strip}, strip);
        renderer.submit(b.finish());
        const auto target = renderer.shown();
        assert(renderer.readback().size() ==
               size_t(target.width) * target.height * 4);
        return Extent{target.width, target.height};
    };
    // As many as the display shows, and never fewer than 1080 lines.
    assert((shown({3024, 1964}, Aspect::wide) == Extent{3024, 1701}));
    assert((shown({3024, 1964}, Aspect::standard) == Extent{2619, 1964}));
    assert((shown({640, 400}, Aspect::wide) == Extent{1920, 1080}));
    assert((shown({}, Aspect::standard) == Extent{1440, 1080}));
    assert((shown({7680, 4320}, Aspect::wide) == Extent{3840, 2160}));
}

static void sharp_pace(Renderer &renderer)
{
    // The answers stand for the time that the GPU took.
    __block double answer = 0;
    renderer.on_timed(^(double seconds) {
      assert(seconds > 0);
      return answer;
    });
    const auto quality = [&](bool steady) {
        renderer.quality(
            {.sharp = true, .display = {2560, 1440}, .steady = steady});
    };
    // How many lines the last of so many pictures has, or the first that has
    // another number of them.
    const auto lines = [&](int most) {
        uint32_t before = 0, now = 0;
        for (int i = 0; i < most && now == before; ++i) {
            renderer.submit(checker(true));
            now = renderer.shown().height;
            before = before ? before : now;
        }
        return now;
    };
    quality(true);
    assert(lines(1) == 1440);
    // Late pictures cost lines, and calm ones bring them back.
    answer = 0.02;
    assert(lines(20) == 1224);
    assert(lines(60) == 1080);
    answer = 0.001;
    assert(lines(300) == 1224);
    assert(lines(300) == 1440);
    // Nothing goes below 1080, however late they are.
    answer = 0.1;
    assert(lines(20) == 1224 && lines(60) == 1080);
    assert(lines(200) == 1080);
    // So the way back is no longer either.
    answer = 0.001;
    assert(lines(300) == 1224);
    // Another quality starts with all lines, and only a steady one gives them
    // up.
    quality(false);
    answer = 0.1;
    assert(lines(100) == 1440);
    renderer.on_timed(nil);
}

// White and black stripes across the picture, each a quarter of a pixel of the
// frame. One sample of them is white or black, and their average is gray.
static void draw_stripes(Builder &b)
{
    State s;
    s.screen = true;
    s.primitive = Primitive::strip;
    s.depth_test = s.depth_write = false;
    for (unsigned i = 0; i < 16; ++i) {
        const float x = 0.1F + float(i) / 2;
        const Vertex box[] = {
            {x, 0, 0}, {x + 0.25F, 0, 0}, {x, 8, 0}, {x + 0.25F, 8, 0}};
        b.draw(s, box);
    }
}

static void sharp_copies(Renderer &renderer)
{
    renderer.quality(sharp_test);
    const auto gray = [](int value) { return value >= 126 && value <= 129; };
    State copy;
    copy.primitive = Primitive::strip;
    copy.depth_test = copy.depth_write = false;
    // A copy of the picture's own size keeps every stripe.
    Builder whole(8, 8);
    draw_stripes(whole);
    const auto stripes = whole.snapshot();
    const auto token = whole.keep(stripes);
    copy.texture = make_texture(1, 1, black);
    whole.draw(copy, strip);
    copy.texture.reset();
    copy.snapshot = stripes;
    whole.draw(copy, strip);
    renderer.submit(whole.finish());
    auto pixels = renderer.readback();
    assert(level(pixels, 2.125, 4) == 255 && level(pixels, 2.375, 4) == 0);
    // A map of slopes moves places smoothly, even where the game takes single
    // texels of it.
    // Halfway between two slopes this one reaches the white texels.
    Builder air(8, 8);
    std::vector<uint8_t> image(8 * 4, 255);
    for (const size_t texel : {0, 1, 2}) {
        std::fill_n(image.begin() + texel * 4, 3, 0);
    }
    const uint8_t map[] = {128, 128, 0, 255, 192, 128, 0, 255};
    State hot = copy;
    hot.snapshot = 0;
    hot.stage_count = 1;
    hot.stages[0].rgb = hot.stages[0].alpha = Combine::texture;
    hot.texture = make_texture(8, 1, image);
    hot.layers[2] = make_texture(2, 1, map);
    hot.bend = Bend{{1, 0, 0, 0}, {}};
    std::array<Vertex, 4> above;
    std::ranges::copy(strip, above.begin());
    for (auto &v : above) {
        v.extra_uv = {0, 0, v.u, v.v};
        v.u = 0.25F;
    }
    air.draw(hot, above);
    renderer.submit(air.finish());
    pixels = renderer.readback();
    assert(level(pixels, 2.5, 4) == 0 && level(pixels, 3.7, 4) == 255);
    // A smaller pass gets the average, from an image of the frame around it and
    // from one that an earlier frame kept.
    const auto through = [&](auto &&look, bool drawn = false) {
        Builder b(8, 8);
        draw_stripes(b);
        const auto seen = b.snapshot();
        if (drawn) {
            State first = copy;
            first.snapshot = seen;
            b.draw(first, strip);
        }
        Builder small(4, 4);
        copy.snapshot = look(small, seen);
        small.draw(copy, strip);
        State shown = copy;
        shown.snapshot = b.image(std::make_shared<const Frame>(small.finish()));
        b.draw(shown, strip);
        renderer.submit(b.finish());
        const auto result = renderer.readback();
        return level(result, 2.125, 4);
    };
    for (const bool drawn : {false, true}) {
        assert(gray(through(
            [](Builder &small, uint32_t seen) { return small.outer(seen); },
            drawn)));
    }
    assert(gray(
        through([&](Builder &small, uint32_t) { return small.kept(token); })));
    // A copy of the screen is as much denser as the picture is, also with more
    // drawn over it. A filter of the screen is not.
    const auto whole_screen = [](float side) {
        return std::array<Vertex, 4>{{{0, 0, 0, 0, 0},
                                      {side, 0, 0, 1, 0},
                                      {0, side, 0, 0, 1},
                                      {side, side, 0, 1, 1}}};
    };
    State flat = copy;
    flat.snapshot = 0;
    flat.screen = true;
    for (const bool filtered : {false, true}) {
        Builder world(8, 8);
        const auto drawn = world.snapshot();
        Builder capture(4, 4);
        State take = flat;
        take.snapshot = capture.outer(drawn);
        take.filter = Filter::linear;
        if (filtered) {
            take.screen_filter = {ScreenFilter::Kind::lift, {0.5F, 0.5F}};
        }
        capture.draw(take, whole_screen(4));
        const Vertex more[] = {{3, 0, 0}, {4, 0, 0}, {3, 4, 0}, {4, 4, 0}};
        capture.draw(flat, more);
        State show = flat;
        show.filter = Filter::linear;
        show.snapshot =
            world.image(std::make_shared<const Frame>(capture.finish()));
        world.draw(show, whole_screen(8));
        renderer.submit(world.finish());
        const auto result = renderer.readback();
        // The strip begins at column 6. The filter that shows a coarse copy
        // reaches over the edge.
        assert(level(result, 7.5, 4) == 255);
        assert((level(result, 5.5, 4) > 0) == filtered);
    }
    // One sample in a coarse copy would miss a line that is as thin as a pixel
    // of the picture. The copy has the average of each area.
    Builder thin(8, 8);
    const float side = 4 + 1 / 240.0F;
    const Vertex line[] = {{4, 0, 0}, {side, 0, 0}, {4, 8, 0}, {side, 8, 0}};
    thin.draw(flat, line);
    const auto drawn = thin.snapshot();
    Builder coarse(2, 2);
    State take = flat;
    take.snapshot = coarse.outer(drawn);
    take.filter = Filter::linear;
    coarse.draw(take, whole_screen(2));
    State shown = flat;
    shown.snapshot = thin.image(std::make_shared<const Frame>(coarse.finish()));
    thin.draw(shown, whole_screen(8));
    renderer.submit(thin.finish());
    pixels = renderer.readback();
    const auto kept = [&](size_t x) { return at(pixels, x, 540, 1920)[0]; };
    assert(std::abs(kept(960) - 64) <= 1 && !kept(956) && !kept(964));
    // And so does a window with fewer pixels than the picture.
    renderer.submit([&] {
        Builder b(8, 8);
        draw_stripes(b);
        return b.finish();
    }());
    const auto window = renderer.display_pixels(16, 9);
    for (size_t x = 1; x < 16; ++x) {
        assert(gray(at(window, x, 4, 16)[0]));
    }
    // A window of its size shows each pixel as it is.
    assert(renderer.display_pixels(1920, 1080) == renderer.readback());
}

static void sharp_edges(Renderer &renderer)
{
    // The color of a clear texel does not show beside a shape.
    renderer.quality(sharp_test);
    State cut;
    cut.primitive = Primitive::strip;
    cut.depth_test = cut.depth_write = false;
    cut.blend = Blend::alpha;
    cut.filter = Filter::linear;
    cut.stage_count = 1;
    cut.stages[0] = {Combine::texture, Combine::texture};
    cut.texture = make_texture(
        2, 1, std::array<uint8_t, 8>{0, 0, 0, 255, 255, 255, 255, 0});
    const auto draw = [&] {
        Builder b(8, 8);
        b.draw(cut, strip);
        renderer.submit(b.finish());
        return renderer.readback();
    };
    for (unsigned x = 0; x < 8; ++x) {
        assert(level(draw(), x + 0.5, 4) == 0);
    }
    // But it does where the alpha comes from elsewhere.
    cut.stages[0].alpha = Combine::diffuse;
    assert(level(draw(), 7.5, 4) == 255);
    const int middle = level(draw(), 4, 4);
    assert(middle > 120 && middle < 135);

    // Several places in a pixel make steps between the levels of a slanted
    // edge. What lies on the screen comes after them, with its own depth.
    Vertex wedge[] = {{-1, -1, 0.5F}, {-1, 0.9F, 0.5F}, {1, -0.7F, 0.5F}};
    const auto steps = [&](unsigned samples) {
        auto quality = sharp_test;
        quality.samples = samples;
        renderer.quality(quality);
        Builder b(8, 8);
        b.draw({}, wedge);
        // This one lies on the screen too, but behind the world.
        State behind;
        behind.screen = true;
        behind.primitive = Primitive::strip;
        behind.texture = make_texture(1, 1, blue);
        const Vertex low[] = {
            {0, 6, 0.75F}, {1, 6, 0.75F}, {0, 7, 0.75F}, {1, 7, 0.75F}};
        b.draw(behind, low);
        State hud;
        hud.screen = true;
        hud.primitive = Primitive::strip;
        hud.depth_test = hud.depth_write = false;
        hud.texture = make_texture(1, 1, red);
        const Vertex box[] = {{6, 0, 0}, {7, 0, 0}, {6, 1, 0}, {7, 1, 0}};
        b.draw(hud, box);
        renderer.submit(b.finish());
        const auto pixels = renderer.readback();
        assert(at(pixels, 240 * 6, 0, 1920) == red);
        assert(
            (at(pixels, 120, 135 * 6 + 60, 1920) == Pixel{255, 255, 255, 255}));
        std::set<int> levels;
        for (size_t i = 1; i < pixels.size(); i += 4) {
            levels.insert(pixels[i]);
        }
        return levels.size();
    };
    assert(steps(1) == 2 && steps(2) == 3 && steps(4) == 5);
    auto quality = sharp_test;
    quality.antialias = true;
    renderer.quality(quality);
}

static void sharp_offsets(Renderer &renderer)
{
    // An offset by the slope counts between the frame's pixels, so it moves a
    // surface as far as in the original look. Each of these goes back by one
    // eighth of the depth from side to side for each pixel.
    const auto wins = [&](RenderQuality quality, float behind) {
        renderer.quality(quality);
        Vertex slanted[] = {
            {-1, 1, 0}, {1, 1, 0.5F}, {-1, -1, 0}, {1, -1, 0.5F}};
        Builder b(8, 8);
        State s;
        s.primitive = Primitive::strip;
        s.texture = make_texture(1, 1, red);
        b.draw(s, slanted);
        for (auto &v : slanted) {
            v.z += behind;
        }
        s.texture = make_texture(1, 1, green);
        s.depth_offset.slopes = -1;
        b.draw(s, slanted);
        renderer.submit(b.finish());
        const auto pixels = renderer.readback();
        const auto shown = renderer.shown();
        return at(pixels, shown.width / 2, shown.height / 2, shown.width) ==
               green;
    };
    for (const auto &quality :
         {RenderQuality{.antialias = false}, sharp_test}) {
        assert(wins(quality, 0.5F / 8 * 0.9F));
        assert(!wins(quality, 0.5F / 8 * 1.1F));
    }
}

static void sharp_counts(Renderer &renderer)
{
    std::minstd_rand random(1);
    std::vector<uint8_t> image(size_t(32) * 32 * 4, 255),
        half(16 * 16 * 4, 255);
    for (auto *level : {&image, &half}) {
        for (size_t i = 3; i < level->size(); i += 4) {
            (*level)[i] = uint8_t(random());
        }
    }
    const auto fence_image = make_texture(32, 32, image, {half});
    // The answers do not depend on how sharp the picture is, also where the
    // edges of what hides a mesh are slanted.
    const auto count = [&](RenderQuality quality, float slant) {
        renderer.quality(quality);
        Builder b(64, 48);
        b.count();
        State s;
        s.primitive = Primitive::strip;
        const Vertex edge[] = {{-1, 1, 0.25F},
                               {slant, 1, 0.25F},
                               {-1, -1, 0.25F},
                               {-slant / 3, -1, 0.25F}};
        b.draw(s, edge);
        // A fence, whose holes depend on how its image is read.
        State fence = s;
        fence.texture = fence_image;
        fence.alpha_test = true;
        fence.alpha_ref = 127;
        fence.filter = Filter::linear;
        fence.address = Address::repeat;
        // Near on the left and far on the right, so that both levels are read.
        const auto plank = [&](float x, float y, float w) {
            return Vertex{x * w, y * w, 0.3F * w, (x + 1) * 2, y,
                          white, 0,     0,        1,           w};
        };
        const Vertex planks[] = {plank(slant - 0.5F, 1, 1), plank(1, 1, 4),
                                 plank(slant - 0.5F, -1, 1), plank(1, -1, 4)};
        b.draw(fence, planks);
        b.keep(b.snapshot());
        State test = s;
        test.depth_write = false;
        test.counter = 1;
        const Vertex kite[] = {{-0.7F, 0.1F, 0.5F},
                               {0, 0.8F, 0.5F},
                               {0, -0.9F, 0.5F},
                               {0.6F, 0, 0.5F}};
        b.draw(test, kite);
        test.counter = 2;
        test.depth_test = false;
        b.draw(test, kite);
        const auto frame = b.finish();
        renderer.submit(frame);
        renderer.drain();
        return *frame.counts()->samples();
    };
    std::set<uint64_t> different;
    for (int i = -20; i < 20; ++i) {
        const float slant = float(i) * 0.031F;
        const auto own = count({.antialias = false}, slant);
        assert(own.size() == 2 && own[0] && own[0] < own[1]);
        different.insert(own[0]);
        auto finest = sharp_quality();
        finest.display = sharp_test.display;
        finest.steady = false;
        for (const auto &quality : {sharp_test, finest}) {
            assert(count(quality, slant) == own);
        }
    }
    assert(different.size() > 20);
}

static void reused_images(Renderer &renderer)
{
    for (const auto &quality : {RenderQuality{}, sharp_quality()}) {
        renderer.quality(quality);
        const auto picture = [&](const Pixel &color) {
            Builder b(8, 8);
            State s;
            s.primitive = Primitive::strip;
            s.texture = make_texture(1, 1, color);
            b.draw(s, strip);
            renderer.submit(b.finish());
        };
        for (int i = 0; i < 4; ++i) {
            picture(green);
        }
        const auto made = renderer.image_allocations();
        for (int i = 0; i < 20; ++i) {
            picture(i % 2 ? blue : green);
            assert(renderer.image_allocations() == made);
        }
        assert(at(renderer.readback(), 0, 0) == blue);
    }
}

// What a later frame can still ask for is not drawn over meanwhile.
static void held_images(Renderer &renderer)
{
    const auto fill = [](Builder &b, const Pixel &color) {
        State s;
        s.primitive = Primitive::strip;
        s.texture = make_texture(1, 1, color);
        b.draw(s, strip);
    };
    State whole;
    whole.primitive = Primitive::strip;
    whole.depth_test = whole.depth_write = false;
    // So small a pass takes the average of a sharp image.
    const auto averaged = [&](Builder &b, uint32_t image) {
        Builder small(2, 2);
        auto take = whole;
        take.snapshot = small.outer(image);
        small.draw(take, strip);
        return b.image(std::make_shared<const Frame>(small.finish()));
    };
    for (const auto &quality : {RenderQuality{}, sharp_quality()}) {
        renderer.quality(quality);
        const auto seen = [&](Builder &b, uint32_t image) {
            auto show = whole;
            show.snapshot = image;
            b.draw(show, strip);
            renderer.submit(b.finish());
            const auto shown = renderer.shown();
            return at(renderer.readback(), shown.width / 2, shown.height / 2,
                      shown.width);
        };
        Builder mirror(8, 8);
        fill(mirror, blue);
        const auto shared = std::make_shared<const Frame>(mirror.finish());
        Builder first(8, 8);
        fill(first, red);
        const auto kept = first.keep(first.snapshot());
        assert(seen(first, first.image(shared)) == blue);
        Builder second(8, 8);
        assert(seen(second, averaged(second, second.kept(kept))) == red);
        for (int i = 0; i < 8; ++i) {
            // The images of these are used again and again, also the averages.
            const Pixel color{uint8_t(30 * i), 0, 0, 255};
            Builder b(8, 8);
            fill(b, color);
            // A draw of this frame looks at the sharp image as well.
            auto show = whole;
            show.snapshot = b.snapshot();
            b.draw(show, strip);
            assert(seen(b, averaged(b, show.snapshot)) == color);
        }
        Builder third(8, 8);
        assert(seen(third, averaged(third, third.kept(kept))) == red);
        Builder fourth(8, 8);
        assert(seen(fourth, fourth.kept(kept)) == red);
        Builder last(8, 8);
        assert(seen(last, last.image(shared)) == blue);
    }
}

// Nor is a picture whose copy to the window is late.
static void held_for_display(const ShaderInput &shaders)
{
    Renderer renderer(shaders.directory, shaders.mode);
    for (int i = 0; i < 8; ++i) {
        renderer.submit(checker(true));
    }
    const auto made = renderer.image_allocations();
    auto layer = [TestLayer layer];
    layer.device = renderer.device();
    layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    layer.broken = true;
    layer.copying = dispatch_semaphore_create(0);
    layer.resume = dispatch_semaphore_create(0);
    renderer.submit(checker(true), layer);
    const auto status = dispatch_semaphore_wait(
        layer.copying, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC));
    assert(status == 0);
    for (int i = 0; i < 8; ++i) {
        renderer.submit(checker(true));
    }
    // One more image does its part.
    assert(renderer.image_allocations() == made + 1);
    dispatch_semaphore_signal(layer.resume);
    renderer.drain();
}

// Flat pictures side by side. The game's own pixels hide what is narrower than
// they are, and a dense picture must not show it.
static void sharp_joins(Renderer &renderer)
{
    renderer.quality(sharp_test);
    const Color half{1, 1, 1, 0.5F};
    // The left half of the image is for one part and the right half for
    // another, which is black.
    std::vector<uint8_t> image(size_t(16) * 4, 255);
    for (size_t i = 8; i < 16; ++i) {
        std::fill_n(image.begin() + long(i) * 4, 3, 0);
    }
    State part;
    part.screen = true;
    part.primitive = Primitive::strip;
    part.depth_test = part.depth_write = false;
    part.blend = Blend::alpha;
    part.filter = Filter::linear;
    part.texture = make_texture(16, 1, image);
    // Two mirrored halves of a white panel, both half clear. The first ends
    // and the second begins here.
    const auto row = [&](float end, float begin) {
        Builder b(8, 8);
        const Vertex left[] = {{0, 0, 0, 0, 0, half},
                               {end, 0, 0, 0.5F, 0, half},
                               {0, 8, 0, 0, 1, half},
                               {end, 8, 0, 0.5F, 1, half}};
        const Vertex right[] = {{begin, 0, 0, 0.5F, 0, half},
                                {8, 0, 0, 0, 0, half},
                                {begin, 8, 0, 0.5F, 1, half},
                                {8, 8, 0, 0, 1, half}};
        b.draw(part, left);
        b.draw(part, right);
        renderer.submit(b.finish());
        const auto pixels = renderer.readback();
        std::set<uint8_t> levels;
        for (size_t x = 0; x < 1920; ++x) {
            levels.insert(at(pixels, x, 540, 1920)[0]);
        }
        return levels;
    };
    const auto even = row(4, 4);
    assert(even.size() == 1 && std::abs(*even.begin() - 128) <= 1);
    assert(row(4.25F, 4) == even); // both cover a quarter of a pixel
    assert(row(3.8125F, 4) == even); // neither covers what lies between
    // What a part shows does not move with its edge, and a thin line keeps its
    // width.
    std::vector<uint8_t> step(size_t(8) * 4, 255);
    std::fill_n(step.begin(), 16, 0);
    part.texture = make_texture(8, 1, step);
    part.filter = Filter::nearest;
    part.blend = Blend::opaque;
    const auto border = [&](float left, float right) {
        Builder b(8, 8);
        const Vertex panel[] = {{left, 0, 0, 0, 0},
                                {right, 0, 0, 1, 0},
                                {left, 8, 0, 0, 1},
                                {right, 8, 0, 1, 1}};
        b.draw(part, panel);
        renderer.submit(b.finish());
        const auto pixels = renderer.readback();
        size_t white = 0, first = 1920;
        for (size_t x = 0; x < 1920; ++x) {
            if (at(pixels, x, 540, 1920)[0] == 255) {
                ++white;
                first = std::min(first, x);
            }
        }
        return std::pair{first, white};
    };
    assert((border(1.25F, 5.25F) == std::pair<size_t, size_t>{780, 420}));
    assert((border(2.25F, 3.25F) == std::pair<size_t, size_t>{660, 120}));
}

// What the finer grid of a sharp picture would show of the game's own tricks.
static void sharp_tricks(Renderer &renderer)
{
    // A rock on the left half before a black sky, and a layer of light on it
    // that ends one pixel further to the right.
    State sky;
    sky.primitive = Primitive::strip;
    sky.stencil = Stencil::replace;
    sky.texture = make_texture(1, 1, std::array<uint8_t, 4>{0, 0, 0, 255});
    State rock = sky;
    rock.texture = make_texture(1, 1, red);
    rock.stencil_ref = 254;
    State layer = rock;
    layer.texture = make_texture(1, 1, blue);
    layer.blend = Blend::add;
    layer.depth_write = false;
    for (const auto &quality :
         {RenderQuality{.antialias = false}, sharp_test}) {
        renderer.quality(quality);
        Builder b(8, 8);
        b.draw(sky, wall(0, 8, 0.75F, 0.75F));
        b.draw(rock, wall(0, 4, 0.5F, 0.5F));
        b.draw(layer, wall(0, 5, 0.25F, 0.25F));
        // A light in the air has no surface to end with.
        layer.stencil_ref = 0;
        b.draw(layer, wall(7, 8, 0.25F, 0.25F));
        layer.stencil_ref = 254;
        renderer.submit(b.finish());
        const auto pixels = renderer.readback();
        const size_t dense = renderer.shown().width / 8;
        const auto seen = [&](size_t x) {
            return std::array{pixels[4 * x], pixels[4 * x + 2]};
        };
        assert((seen(4 * dense - 1) == std::array<uint8_t, 2>{255, 255}));
        assert((seen(4 * dense) ==
                std::array<uint8_t, 2>{0, uint8_t(dense == 1 ? 255 : 0)}));
        assert((seen(8 * dense - 1) == std::array<uint8_t, 2>{0, 255}));
    }
    // Any other draw keeps its part beside the rock. Such a layer shows on
    // every surface with a mark, also with another one than its own.
    const auto shown = [&](const State &light, uint8_t mark, float past) {
        renderer.quality(sharp_test);
        Builder b(8, 8);
        b.draw(sky, wall(0, 8, 0.75F, 0.75F));
        rock.stencil_ref = mark;
        b.draw(rock, wall(0, 4, 0.5F, 0.5F));
        auto corners = wall(0, 5, 0.25F, 0.25F);
        if (light.screen) {
            corners = {
                {{0, 0, 0.25F}, {5, 0, 0.25F}, {0, 8, 0.25F}, {5, 8, 0.25F}}};
        }
        b.draw(light, corners);
        renderer.submit(b.finish());
        return at(renderer.readback(), size_t(240 * past), 0, 1920)[2] == 255;
    };
    State other = layer;
    other.blend = Blend::opaque;
    assert(shown(other, 254, 4.5F));
    other = layer;
    other.screen = true;
    assert(shown(other, 254, 4.5F));
    other = layer;
    other.depth_test = false;
    assert(shown(other, 254, 4.5F));
    other = layer;
    other.depth_write = true;
    assert(shown(other, 254, 4.5F));
    other = layer;
    other.stencil = Stencil::keep;
    assert(shown(other, 254, 4.5F));
    assert(!shown(layer, 254, 4.5F) && shown(layer, 254, 3.5F));
    assert(shown(layer, 1, 3.5F) && !shown(layer, 0, 3.5F));
    // A shadow has a soft edge as wide as the texels of the game's own image.
    // It lies where the game has its step, at the end of column four.
    renderer.quality(sharp_test);
    const auto light = [&](const State &caster, std::array<Vertex, 4> shape,
                           float near, float far) {
        auto pass = Builder::depth_pass(8, 8, 1, 0);
        pass.draw(caster, shape);
        Builder b(8, 8);
        State ground;
        ground.primitive = Primitive::strip;
        const auto depths =
            b.depth_image(std::make_shared<const Frame>(pass.finish()));
        ground.receiver.emplace(Receiver{depths, {}, {}, {2, 1, 1}});
        ground.filter = Filter::linear;
        auto corners = wall(0, 8, 0, 0);
        for (size_t i = 0; i < corners.size(); ++i) {
            corners[i].extra_uv = {float(i % 2), i < 2 ? 0.0F : 1.0F,
                                   i % 2 ? far : near, 1};
        }
        b.draw(ground, corners);
        renderer.submit(b.finish());
        const auto pixels = renderer.readback();
        // Four places in each pixel of the frame.
        std::array<int, 32> row{};
        for (unsigned x = 0; x < row.size(); ++x) {
            const auto pixel = at(pixels, 240 / 4 * x + 30, 540, 1920);
            row[x] = pixel[0];
            // The game asks for more red than there is.
            assert(row[x] == pixel[1]);
        }
        return row;
    };
    State caster;
    caster.primitive = Primitive::strip;
    const auto edge = light(caster, wall(0, 4, 0.25F, 0.25F), 0.5F, 0.5F);
    assert(edge[6] == 0 && edge[8] == 0 && edge[23] == 255);
    assert(std::abs(edge[15] + edge[16] - 255) <= 1);
    for (unsigned x = 9; x < 24; ++x) {
        assert(edge[x] >= edge[x - 1] && edge[x] - edge[x - 1] < 64);
    }
    // One slope pushes a caster back by what it gains along a texel of the
    // game's image, not along one of the denser image. The point lies a little
    // less than half as far behind the caster.
    caster.depth_offset = {0, 1};
    const auto slope = light(caster, wall(0, 8, 0.25F, 0.75F), 0.275F, 0.775F);
    assert(slope[16] > 192);
    // A fade that begins at the center of the first pixel covers all of it. One
    // that begins past the center covers none.
    renderer.quality(sharp_test);
    State fade;
    fade.screen = true;
    fade.primitive = Primitive::strip;
    fade.depth_test = fade.depth_write = false;
    const auto covered = [&](std::span<const Vertex> panel) {
        Builder b(8, 8);
        b.draw(fade, panel);
        renderer.submit(b.finish());
        return renderer.readback();
    };
    for (const float from : {0.5F, 0.75F}) {
        const Vertex panel[] = {
            {from, from, 0}, {8.5F, from, 0}, {from, 8.5F, 0}, {8.5F, 8.5F, 0}};
        const auto pixels = covered(panel);
        const int first = from > 0.5F ? 0 : 255;
        assert(level(pixels, 0, 4) == first && level(pixels, 4, 0) == first);
        assert(level(pixels, 4, 4) == 255);
    }
    // What begins outside the screen stays where it is.
    const Color black{0, 0, 0, 1};
    const Vertex wide[] = {
        {-8, 0, 0, 0, 0, black}, {8, 0, 0}, {-8, 8, 0, 0, 0, black}, {8, 8, 0}};
    assert(level(covered(wide), 0, 0) > 120);
}

static void single_level(Renderer &renderer)
{
    // This image brings one level, and no draw may give it others. A very high
    // LOD bias would show the smallest, which would be purple.
    std::vector<uint8_t> data;
    for (unsigned i = 0; i < 16 * 16; ++i) {
        auto c = i % 16 < 8 ? red : blue;
        data.insert(data.end(), c.begin(), c.end());
    }
    State s;
    s.texture = make_texture(16, 16, data);
    s.primitive = Primitive::strip;
    s.filter = Filter::linear;
    s.stage_count = 1;
    s.stages[0] = {Combine::texture, Combine::current, 10};
    Builder b(8, 8);
    b.draw(s, strip);
    auto scene = b.finish();
    for (unsigned anisotropy : {1, 8}) {
        renderer.quality({false, anisotropy});
        renderer.submit(scene);
        assert(at(renderer.readback(), 1, 1) == red);
    }
    renderer.quality({false, 1});
}

static void material_blends(Renderer &renderer)
{
    State state;
    state.primitive = Primitive::strip;
    state.blend_operation = BlendOperation::reverse_subtract;
    state.stage_count = 1;
    state.stages[0] = {Combine::factor, Combine::factor};
    state.factor = {0.25F, 0.125F, 0.5F, 0.5F};
    auto check = [&](Blend blend, Pixel expected) {
        Builder b(8, 8);
        b.clear({0.75F, 0.5F, 0.625F, 0.75F});
        state.blend = blend;
        b.draw(state, strip);
        renderer.submit(b.finish());
        auto result = at(renderer.readback(), 4, 4);
        for (unsigned i = 0; i < 4; ++i) {
            assert(std::abs(result[i] - expected[i]) <= 1);
        }
    };
    // Apply the selected source and destination factors to alpha as well.
    check(Blend::alpha, {64, 48, 16, 32});
    check(Blend::add, {159, 112, 96, 128});
    check(Blend::one_add, {128, 96, 32, 64});
    check(Blend::opaque, {64, 32, 128, 128});
    check(Blend::premultiplied, {32, 32, 0, 0});
    check(Blend::invert, {80, 48, 32, 64});
    check(Blend::shade, {0, 0, 16, 32});
    state.blend_color = {0.5F, 0.25F, 0.75F, 0.5F};
    check(Blend::constant_add, {159, 120, 64, 128});

    state.blend_operation = BlendOperation::add;
    check(Blend::opaque, {64, 32, 128, 128});
    check(Blend::alpha, {128, 80, 143, 159});
    check(Blend::add, {223, 143, 223, 255});
    check(Blend::one_add, {255, 159, 255, 255});
    check(Blend::premultiplied, {159, 96, 207, 223});
    check(Blend::constant_add, {223, 135, 255, 255});
    check(Blend::invert, {112, 80, 128, 128});
    check(Blend::shade, {96, 44, 143, 159});
}

static void delayed(Renderer &renderer)
{
    auto layer = [TestLayer layer];
    layer.device = renderer.device();
    layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    layer.drawableSize = CGSizeMake(8, 8);
    layer.entered = dispatch_semaphore_create(0);
    layer.resume = dispatch_semaphore_create(0);
    auto completed = dispatch_semaphore_create(0);
    __block Presentation observed{};
    renderer.on_presented(^(Presentation sample) {
      observed = sample;
      dispatch_semaphore_signal(completed);
    });
    for (bool cancel : {false, true}) {
        layer.requests = 0;
        auto previous = observed.generation;
        renderer.submit(checker(true), layer, 11);
        auto status = dispatch_semaphore_wait(
            layer.entered, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC));
        assert(status == 0);
        if (cancel) {
            renderer.cancel_presentation();
        }
        renderer.submit(layered(false), layer, 12);
        renderer.redisplay(layer);
        dispatch_semaphore_signal(layer.resume);
        renderer.drain();
        status = dispatch_semaphore_wait(
            completed, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC));
        assert(status == 0);
        // Acquisition consumes the newest compatible request. A generation
        // change must re-acquire even when the CAMetalLayer is reused.
        assert(layer.requests == (cancel ? 2U : 1U));
        assert(observed.tick == 12);
        assert(observed.revision == renderer.shown().revision);
        assert(observed.replaced == (cancel ? 1U : 2U));
        assert(!cancel || observed.generation > previous);
        // The test layer is detached, so a presentation time of zero is
        // normal. The game command and its drawable acquisition still ran.
        assert(observed.wait >= 0 && observed.gpu_end >= observed.gpu_start);
        assert(at(renderer.readback(), 6, 4) == green);
    }
    renderer.on_presented(nil);
}

static void failed_copy(const ShaderInput &shaders)
{
    Renderer renderer(shaders.directory, shaders.mode);
    renderer.quality({false, 1});
    auto layer = [TestLayer layer];
    layer.device = renderer.device();
    layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    layer.broken = true;
    __block unsigned reports = 0;
    renderer.on_picture_error(^(NSString *) {
      assert(false);
    });
    renderer.on_presentation_error(^(NSString *message) {
      ++reports;
      assert(
          [message containsString:@"Present picture at tick 41, revision 1"]);
      assert([message containsString:@"display drawable has no texture"]);
    });
    renderer.submit(checker(true), layer, 41);
    renderer.drain();
    assert(reports == 1 && renderer.presentation_error());
    // The display has stopped. The game history is still valid, and the
    // failed copy cannot be retried or reported twice.
    const auto shown = renderer.shown();
    renderer.redisplay(layer);
    renderer.drain();
    assert(reports == 1 && layer.requests == 1 && shown == renderer.shown());
    assert(at(renderer.readback(), 1, 1) == red);
}

static void shader_failures(const ShaderInput &shaders)
{
    auto files = NSFileManager.defaultManager;
    auto dir = [NSTemporaryDirectory()
        stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    BOOL made = [files createDirectoryAtPath:dir
                 withIntermediateDirectories:NO
                                  attributes:nil
                                       error:nil];
    assert(made);
    @try {
        if (shaders.mode == ShaderMode::source) {
            for (NSString *file in
                 @[ @"raster.metal", @"stages.h", @"combine.h" ]) {
                BOOL copied = [files
                    copyItemAtPath:[shaders.directory
                                       stringByAppendingPathComponent:file]
                            toPath:[dir stringByAppendingPathComponent:file]
                             error:nil];
                assert(copied);
            }
            Renderer raster(dir, ShaderMode::source);
            raster.quality({false, 1});
            sampling(raster);
            // Only the picture that asks for finer textures needs their shader.
            try {
                raster.quality({.fine_textures = true});
                assert(false);
            } catch (const std::runtime_error &) {
            }
        }
        auto path = [dir stringByAppendingPathComponent:@"default.metallib"];
        BOOL wrote = [@"broken library" writeToFile:path
                                         atomically:YES
                                           encoding:NSUTF8StringEncoding
                                              error:nil];
        assert(wrote);
        // A corrupt package must fail even if working raster source exists.
        try {
            Renderer broken(dir, ShaderMode::metallib);
            assert(false);
        } catch (const std::runtime_error &) {
        }
        if (shaders.mode == ShaderMode::source) {
            auto path = [dir stringByAppendingPathComponent:@"raster.metal"];
            auto source =
                [NSString stringWithContentsOfFile:path
                                          encoding:NSUTF8StringEncoding
                                             error:nil];
            // A missing raster entry is a startup error.
            source = [source
                stringByReplacingOccurrencesOfString:@"ngb_fragment"
                                          withString:@"absent_fragment"];
            BOOL saved = [source writeToFile:path
                                  atomically:YES
                                    encoding:NSUTF8StringEncoding
                                       error:nil];
            assert(saved);
            try {
                Renderer unavailable(dir, ShaderMode::source);
                assert(false);
            } catch (const std::runtime_error &error) {
                assert(
                    std::string_view(error.what()).ends_with("ngb_fragment"));
            }
        }
    } @finally {
        [files removeItemAtPath:dir error:nil];
    }
}

static void alpha_test(Renderer &renderer)
{
    // Left texel has alpha=0, right texel is opaque red. With alpha_test
    // enabled and depth_write=true, the transparent half must discard so
    // a deeper blue quad still passes the depth test on the left side.
    auto mask = std::make_shared<Image>(
        ImageVersion{}, 2, 1, std::vector<uint8_t>{0, 0, 0, 0, 255, 0, 0, 255});
    Builder b(8, 8);
    b.clear({0, 0, 0, 1});
    auto quad = [&](float z, Color c, Texture tex, bool cutout) {
        State s;
        s.primitive = Primitive::strip;
        s.texture = tex;
        s.filter = Filter::nearest;
        s.depth_test = true;
        s.depth_write = true;
        s.alpha_test = cutout;
        s.alpha_ref = 0;
        Vertex v[] = {{-1, 1, z, 0, 0, c},
                      {1, 1, z, 1, 0, c},
                      {-1, -1, z, 0, 1, c},
                      {1, -1, z, 1, 1, c}};
        b.draw(s, v);
    };
    quad(0.5F, {0, 1, 0, 1}, {}, false);
    quad(0.2F, white, mask, true);
    quad(0.35F, {0, 0, 1, 1}, {}, false);
    renderer.submit(b.finish());
    auto image = renderer.readback();
    assert(at(image, 1, 4) == blue);
    assert(at(image, 6, 4) == red);
}

static void stage_addressing(Renderer &renderer)
{
    auto make_2x1 = [](std::array<uint8_t, 4> left,
                       std::array<uint8_t, 4> right) {
        std::vector<uint8_t> pixels{left[0],  left[1],  left[2],  left[3],
                                    right[0], right[1], right[2], right[3]};
        return std::make_shared<const Image>(ImageVersion{}, 2, 1,
                                             std::move(pixels));
    };
    // Stage 0: left = white, right = cyan (R=0,G=255,B=255).
    // Stage 1: left = magenta (R=255,G=0,B=255), right = white.
    auto t0 = make_2x1({255, 255, 255, 255}, {0, 255, 255, 255});
    auto t1 = make_2x1({255, 0, 255, 255}, {255, 255, 255, 255});
    // Both stages sample u = 1.25:
    //   stage 0 (clamp)  -> texel 1 -> cyan (0, 1, 1)
    //   stage 1 (repeat) -> u = 0.25 -> texel 0 -> magenta (1, 0, 1)
    //   modulated result -> pure blue (0, 0, 255).
    // Sharing either sampler across both stages would leave R or G at 255.
    Vertex quad[4]{
        {-1, -1, 0, 1.25F, 0.5F, white, {}, 1.25F, 0.5F},
        {1, -1, 0, 1.25F, 0.5F, white, {}, 1.25F, 0.5F},
        {-1, 1, 0, 1.25F, 0.5F, white, {}, 1.25F, 0.5F},
        {1, 1, 0, 1.25F, 0.5F, white, {}, 1.25F, 0.5F},
    };
    Builder b(8, 8);
    b.clear({0, 0, 0, 1});
    State s;
    s.primitive = Primitive::strip;
    s.filter = Filter::nearest;
    s.address = Address::clamp;
    s.stage_address[0] = Address::clamp;
    s.stage_address[1] = Address::repeat;
    s.texture = t0;
    s.layers[0] = t1;
    s.stage_count = 2;
    s.stages[0] = {Combine::texture, Combine::texture};
    s.stages[1] = {Combine::modulate, Combine::modulate};
    b.draw(s, quad);
    renderer.submit(b.finish());
    auto px = at(renderer.readback(), 4, 4);
    assert(px[0] == 0 && px[1] == 0 && px[2] == 255 && px[3] == 255);
}

static void transient_nested_warmup(const ShaderInput &shaders)
{
    Renderer renderer(shaders.directory, shaders.mode);
    auto make_verts = [](size_t min_bytes) {
        size_t count = (min_bytes + sizeof(Vertex) - 1) / sizeof(Vertex);
        count = ((count + 2) / 3) * 3;
        std::vector<Vertex> verts(count);
        for (size_t i = 0; i < count; i += 3) {
            verts[i] = {-1, -1, 0, 0, 0, white};
            verts[i + 1] = {1, -1, 0, 1, 0, white};
            verts[i + 2] = {0, 1, 0, 0.5F, 1, white};
        }
        return verts;
    };
    auto outer_verts = make_verts(128 * 1024);
    auto nested_verts = make_verts(160 * 1024);
    // Draw one frame as an image into another.
    auto show = [&](Builder &around, Builder &nested) {
        State s;
        s.snapshot =
            around.image(std::make_shared<const Frame>(nested.finish()));
        around.draw(s, std::span(nested_verts).first(3));
    };
    auto submit_nested = [&] {
        Builder nested(8, 8);
        nested.clear({0, 0, 0, 1});
        State ns;
        ns.primitive = Primitive::triangles;
        nested.draw(ns, nested_verts);

        Builder outer(8, 8);
        outer.clear({0, 0, 0, 1});
        State os;
        os.primitive = Primitive::triangles;
        outer.draw(os, outer_verts);
        show(outer, nested);
        Builder sibling(8, 8), child(8, 8);
        sibling.draw(ns, nested_verts);
        child.draw(ns, nested_verts);
        show(sibling, child);
        show(outer, sibling);
        renderer.submit(outer.finish());
    };
    // Warm up both double-buffered slots (spill -> grow on slot reuse).
    for (int i = 0; i < 4; ++i) {
        submit_nested();
    }
    renderer.drain();
    auto warmed = renderer.transient_allocations();
    assert(warmed > 0);
    // Steady-state nested submissions must not allocate additional buffers.
    for (int i = 0; i < 4; ++i) {
        submit_nested();
    }
    renderer.drain();
    assert(renderer.transient_allocations() == warmed);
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
        shader_failures(shaders);
        failed_copy(shaders);
        held_for_display(shaders);
        Renderer renderer(shaders.directory, shaders.mode);
        quality(renderer);
        sharp_size(renderer);
        sharp_pace(renderer);
        sharp_copies(renderer);
        sharp_edges(renderer);
        sharp_offsets(renderer);
        sharp_counts(renderer);
        sharp_tricks(renderer);
        reused_images(renderer);
        held_images(renderer);
        sharp_joins(renderer);
        renderer.quality({false, 1});
        single_level(renderer);
        sampling(renderer);
        shared_allocation(renderer);
        material_blends(renderer);
        delayed(renderer);
        snapshots(renderer);
        stages(renderer);
        stencil(renderer);
        kept_images(renderer, shaders);
        kept_images_released(renderer);
        dissolve(renderer);
        projected(renderer);
        fog(renderer);
        presentation(renderer);
        depth_bias(renderer);
        depth_pass(renderer);
        counts(renderer);
        alpha_test(renderer);
        stage_addressing(renderer);
        transient_nested_warmup(shaders);
        auto invalid = [CAMetalLayer layer];
        try {
            renderer.submit(checker(true), invalid);
            assert(false);
        } catch (const std::invalid_argument &) {
        }
        auto unavailable = [TestLayer layer];
        unavailable.device = renderer.device();
        unavailable.pixelFormat = MTLPixelFormatBGRA8Unorm;
        renderer.submit(checker(true), unavailable);
        renderer.drain();
        assert(at(renderer.readback(), 1, 1) == red);
        assert(unavailable.requests == 1);
        const auto last = renderer.shown();
        renderer.redisplay(unavailable);
        renderer.drain();
        assert(unavailable.requests == 2 && last == renderer.shown());
        // no retained producer data and no drawable. force permit reuse
        for (int i = 0; i < 20; ++i) {
            renderer.submit(layered(i % 2));
        }
        auto final = renderer.readback();
        assert(at(final, 2, 1) == red);
        assert(at(final, 6, 1) == green);
        renderer.drain();
    }
}
