// Draw what receives the game's shadows, with the game's own vertex programs,
// pixel shader and states, and compare each pixel with one worked out by hand.
// The casters, the walls and the lights are synthetic, and so are the numbers
// of the look. No disc is read.
#include "disc_picture.h"
#include "app/draws.h"
#include "camera/view.h"
#include "math/matrix_stack.h"
#include "file/pack.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model_bindings.h"
#include "render/draw_queue.h"
#include "render/mesh_pass.h"
#include "render/state_cache.h"
#include "render/xpr.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/receiver.h"
#include "ui/draw_list.h"
#include "graphics_memory.h"
#include "d3d8/device.h"
#include "d3d8/resource.h"
#include "d3d8/vertex_shader.h"
#include <d3d8.h>
#include <xgraphics.h>
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

extern D3DSurface *saved_render_target, *saved_depth_buffer;
extern float focus_lift_normals[4], focus_lift_no_normals[4],
    focus_lift_away[4];
extern float receiver_pixel_shaded[4], receiver_pixel_lit[4];
extern void focus_receiver_states(const VertexRun *run);
extern void caster_receiver_states(const VertexRun *run);
extern void receiver_states_restore(int argument);
extern void receiver_buffer_set(int buffer);
extern void receiver_light_set(const Matrix *matrix);
extern void shadow_reset();

namespace
{
constexpr unsigned width = 720, height = 480;

// Both buffers hold the same two casters. The second reaches the right and the
// top edge. No caster covers the other texels, which keep the greatest depth.
constexpr int columns = 16, rows = 8;
struct Caster {
    int left, top, right, bottom;
    float depth;
};
constexpr Caster casters[]{{3, 2, 7, 6, 0.5F}, {9, 0, 16, 3, 0.25F}};
// One nearer to the light, which would leave all of a buffer in its shadow.
constexpr Caster cover{0, 0, columns, rows, 0.125F};

// A point as the light sees it, in texels and from 0 to 1.
struct Seen {
    double u, v, depth;
};

// How much light reaches it. The chip compares the point with the four nearest
// texels and mixes the answers. Past the edge of the buffer its border is
// white, which no point is behind.
double light(const Seen &point)
{
    const double depth = std::clamp(point.depth, 0.0, 1.0);
    const double left = std::floor(point.u - 0.5);
    const double top = std::floor(point.v - 0.5);
    auto reached = [&](double x, double y) {
        for (const auto &c : casters) {
            if (x >= c.left && x < c.right && y >= c.top && y < c.bottom) {
                return c.depth >= depth ? 1.0 : 0.0;
            }
        }
        return 1.0;
    };
    const double x = point.u - 0.5 - left, y = point.v - 0.5 - top;
    return (1 - y) *
               ((1 - x) * reached(left, top) + x * reached(left + 1, top)) +
           y * ((1 - x) * reached(left, top + 1) +
                x * reached(left + 1, top + 1));
}

using Bytes = std::array<double, 3>; // red, green and blue out of 255
constexpr Bytes ground{200, 100, 40};
constexpr Bytes shaded{64, 32, 0}, lit{127, 64, 127};

// The pixel shader's color weighs the ground, and what the color lacks of white
// takes a part of itself away.
Bytes darkened(const Bytes &level, double share, const Bytes &below = ground)
{
    Bytes result;
    for (unsigned i = 0; i < result.size(); ++i) {
        const double added = share >= 0.5 ? lit[i] : share * shaded[i];
        const double color = std::fmin((level[i] + added) / 255, 1);
        result[i] = std::fmax(below[i] * color - 255 * color * (1 - color), 0);
    }
    return result;
}

bool close(const uint8_t *pixel, const Bytes &color)
{
    for (unsigned i = 0; i < color.size(); ++i) {
        if (std::abs(pixel[i] - color[i]) > 1) {
            return false;
        }
    }
    return true;
}

// The SDK keeps eight bits of a constant. A quarter more is the same byte
// whether it rounds or cuts.
void set_bytes(float (&to)[4], const Bytes &from)
{
    for (unsigned i = 0; i < from.size(); ++i) {
        to[i] = float((from[i] + 0.25) / 255);
    }
    to[3] = 1;
}

template <class Vertex>
void draw(const Vertex (&corners)[4], unsigned long format, auto states)
{
    struct Stream {
        D3DResource *buffer = D3DDevice_CreateVertexBuffer2(sizeof corners);
        ~Stream()
        {
            D3DDevice_SetStreamSource(0, nullptr, 0);
            assert(!D3DResource_Release(buffer));
        }
    } stream;
    std::memcpy(
        ngb::graphics_data(stream.buffer, stream.buffer->Data, sizeof corners),
        corners, sizeof corners);
    vertex_shader_set_cached(format);
    D3DDevice_SetStreamSource(0, stream.buffer, sizeof *corners);
    states();
    constexpr std::array<uint16_t, 4> strip{0, 1, 2, 3};
    picture_strip(DRAW_GROUP_FRAME, strip);
}

// Stand a caster before the light, which sees it without a perspective. One
// that is turned shows the light its back.
void cast(const Caster &c, bool turned = false)
{
    struct Corner {
        float x, y, z;
    } corners[4];
    for (unsigned i = 0; i < 4; ++i) {
        const bool right = (i & 1) == unsigned(turned);
        const float x = float(right ? c.right : c.left) - 0.75F;
        const float y = float(i & 2 ? c.bottom : c.top) - 0.75F;
        corners[i] = {2 * x / columns - 1, 1 - 2 * y / rows, c.depth};
    }
    draw(corners, D3DFVF_XYZ, [] {});
}

// Begin a pass into a buffer as the game does.
void empty(D3DTexture *texture, D3DSurface *colors)
{
    D3DDevice_SetRenderTarget(colors,
                              D3DTexture_GetSurfaceLevel2_inline(texture, 0));
    D3DDevice_Clear(0, nullptr, D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 1, 0);
}

// Fill a buffer with the casters. What an earlier pass left there goes with the
// clear, and the back of a caster gives no shadow.
void fill(D3DTexture *texture, D3DSurface *colors)
{
    empty(texture, colors);
    transform_set(D3DTS_WORLD, &matrix_base);
    transform_set(D3DTS_VIEW, &matrix_base);
    transform_set(D3DTS_PROJECTION, &matrix_base);
    render_state_set_cached(D3DRS_COLORWRITEENABLE, 0);
    render_state_set_cached(D3DRS_CULLMODE, D3DCULL_CW);
    cast(cover);
    empty(texture, colors);
    cast(cover, true);
    for (const auto &c : casters) {
        cast(c);
    }
    render_state_set_cached(D3DRS_CULLMODE, D3DCULL_NONE);
    render_state_set_cached(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
    D3DDevice_SetRenderTarget(saved_render_target, saved_depth_buffer);
}

// Clear the screen to the ground, as the game starts a frame. A picture takes
// the first color that its frame clears to. These pictures are all one frame to
// the chip and share the color.
void clear_screen()
{
    D3DDevice_Clear(0, nullptr, D3DCLEAR_TARGET, 0xffc86428, 1, 0);
}

void begin(const char *name)
{
    picture_screen(name, 0);
    clear_screen();
    fill(focus_shadow_texture, focus_color_target);
    fill(caster_shadow_texture, caster_color_target);
}

// Draw a wall as the game draws a receiver. The light is its receiver's.
template <class Vertex>
void receive(const Vertex (&corners)[4], unsigned long format, int buffer,
             const Matrix &world, auto change)
{
    VertexRun run{};
    run.vertex_shader = format;
    transform_set(D3DTS_WORLD, &world);
    struct Restore {
        ~Restore()
        {
            receiver_states_restore(0);
        }
    } restore;
    draw(corners, format, [&] {
        receiver_buffer_set(buffer);
        receiver_light_set(&world);
        (buffer == SHADOW_BUFFER_FOCUS ? focus_receiver_states
                                       : caster_receiver_states)(&run);
        change();
    });
}
constexpr auto unchanged = [] {};

// Whether the picture has the darkened ground inside the box and the plain
// ground outside it. seen gives the point that the light sees at a pixel.
bool same(const char *name, Area box, const Bytes &level, auto seen)
{
    const auto pixels = frame_pixels(picture_take(), NGB_SHADER_DIRECTORY);
    assert(pixels.size() == size_t(width) * height * 4);
    unsigned wrong = 0, dark = 0, between = 0, bright = 0;
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width; ++x) {
            const bool covered = x >= box.left && x < box.right &&
                                 y >= box.top && y < box.bottom;
            const double share = covered ? light(seen(x, y)) : 1;
            const auto *pixel = &pixels[(size_t(y) * width + x) * 4];
            auto has = [&](const Bytes &color) {
                return close(pixel, color) && pixel[3] == (covered ? 0 : 255);
            };
            // A filter keeps eight bits of a weight, so a share next to one
            // half can fall to either side of it.
            constexpr double near = 1 / 128.0;
            const bool good = covered
                                  ? has(darkened(level, share)) ||
                                        (std::abs(share - 0.5) < near &&
                                         (has(darkened(level, 0.5 - near)) ||
                                          has(darkened(level, 0.5))))
                                  : has(ground);
            wrong += !good;
            dark += covered && share == 0;
            between += covered && share > 0 && share < 0.5;
            bright += covered && share >= 0.5;
        }
    }
    std::printf("%s, %u pixels in shadow, %u at its edge, %u lit, %u differ\n",
                name, dark, between, bright, wrong);
    std::fflush(stdout);
    return !wrong && dark && between && bright;
}

// Whether the picture stops at a state and names it.
bool stops(const char *reason, auto draw)
{
    std::string said;
    try {
        draw();
    } catch (const std::runtime_error &error) {
        said = error.what();
    }
    picture_take();
    std::printf("Receiver stops the picture. %s\n", said.c_str());
    return said.find(reason) != std::string::npos;
}

// Whether the picture leaves out a receiver and counts it by this name.
bool left_out(const char *name, auto draw)
{
    begin(name);
    draw();
    const auto counts = picture_untranslated();
    const auto frame = picture_take();
    return frame.draws().empty() &&
           counts == std::map<std::string_view, unsigned>{{name, 1}};
}

struct Plain {
    float x, y, z;
    D3DCOLOR color;
    float u, v;
};
struct Facing {
    float x, y, z, nx, ny, nz, u, v;
};
struct Tinted {
    float x, y, z, nx, ny, nz;
    D3DCOLOR color;
    float u, v;
};
struct Bent {
    float x, y, z, first, nx, ny, nz, u, v;
};
struct Joined {
    float x, y, z, first, second, nx, ny, nz, u, v;
};
constexpr unsigned long plain = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;
constexpr unsigned long facing = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1;
constexpr unsigned long tinted = facing | D3DFVF_DIFFUSE;
constexpr unsigned long bent = D3DFVF_XYZB1 | D3DFVF_NORMAL | D3DFVF_TEX1;
constexpr unsigned long joined = D3DFVF_XYZB2 | D3DFVF_NORMAL | D3DFVF_TEX1;

// A wall between these places, at a distance of 2. The camera shows a unit of
// the world as one pixel at a distance of 1, with the origin at column 360 and
// row 240. D3D puts the center of a pixel on a whole coordinate, and the edges
// below fall a quarter or an eighth of a pixel from one. Those that fall 1/64
// before one show that the picture leaves out the SDK's 1/32.
struct Wall {
    float left, top, right, bottom;
};
template <class Vertex> struct Corners {
    Vertex at[4];
};
template <class Vertex> Corners<Vertex> corners(const Wall &wall, Vertex like)
{
    Corners<Vertex> result;
    for (unsigned i = 0; i < 4; ++i) {
        auto &v = result.at[i] = like;
        v.x = i & 1 ? wall.right : wall.left;
        v.y = i & 2 ? wall.bottom : wall.top;
        v.z = 2;
    }
    return result;
}

// The matrix of a light that shows the wall at a distance of 2 one texel to 40
// pixels, with the first texel at column 40 and row 80. slope is how much the
// divisor gains for each unit to the right.
D3DXMATRIX texels(double depth, double slope = 0)
{
    D3DXMATRIX m{};
    m._11 = 1 / 80.0F;
    m._41 = 8.0125F;
    m._22 = -1 / 80.0F;
    m._42 = 4.0125F;
    m._43 = float(depth * 0xffffff);
    m._13 = float(depth * 0xffffff * slope);
    m._14 = float(slope);
    m._44 = 1;
    return m;
}

struct Scene {
    std::array<std::array<float, 4>, 5> kept;
    static constexpr std::array constants{
        &focus_lift_normals, &focus_lift_no_normals, &focus_lift_away,
        &receiver_pixel_shaded, &receiver_pixel_lit};

    Scene()
    {
        for (unsigned i = 0; i < constants.size(); ++i) {
            kept[i] = std::to_array(*constants[i]);
        }
        saved_render_target = D3D__pDevice->render_target;
        saved_depth_buffer = D3D__pDevice->depth_buffer;
        shadow_resources_create();
        D3DTexture *texture = nullptr;
        for (auto set : {focus_shadow_texture_set, caster_shadow_texture_set}) {
            assert(device_create_texture(columns, rows, D3DFMT_LIN_D24S8,
                                         &texture) >= 0);
            set(texture);
        }
        draw_list_states_set(0);
        texture_set_cached(0, nullptr);
        render_state_set_cached(D3DRS_ALPHABLENDENABLE, 0);
        render_state_set_cached(D3DRS_ZENABLE, D3DZB_TRUE);
        render_state_set_cached(D3DRS_ZWRITEENABLE, 1);
        texture_stage_state_set_cached(0, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
        texture_stage_state_set_cached(0, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
        camera_matrices.view = matrix_base;
        auto &lens = camera_matrices.projection;
        lens = {};
        lens._11 = 2.0F / width;
        lens._22 = 2.0F / height;
        // Past a distance of 1/2 the depth is above one half.
        lens._33 = lens._34 = 1;
        lens._43 = -0.25F;
        set_bytes(receiver_pixel_shaded, shaded);
        set_bytes(receiver_pixel_lit, lit);
        focus_pixel_floor = 128.25F / 255;
        shadow_fade_level = 0;
        set_bytes(caster_pixel_level, {128, 64, 32});
        // Toward the viewer along the normals below, and further for a point
        // that faces away from the light.
        std::ranges::copy(std::array{0.0F, 0.0F, 0.4F, 0.0F},
                          focus_lift_normals);
        std::ranges::copy(std::array{0.0F, 0.0F, 0.6F, 0.0F}, focus_lift_away);
        std::ranges::copy(std::array{40.0F, -20.0F, 0.0F, 0.0F},
                          focus_lift_no_normals);
    }
    ~Scene()
    {
        for (unsigned i = 0; i < constants.size(); ++i) {
            std::ranges::copy(kept[i], *constants[i]);
        }
        shadow_reset();
        focus_shadow_texture = caster_shadow_texture = nullptr;
        focus_color_target = caster_color_target = nullptr;
        saved_render_target = saved_depth_buffer = nullptr;
        camera_reset();
        transform_set(D3DTS_WORLD, &matrix_base);
    }
};
constexpr Bytes focus_level{128, 128, 128}, caster_level{128, 64, 32};
constexpr double behind_both = 0.75;

// What a light without a perspective sees at a place in the world.
Seen flat(double x, double y, double depth)
{
    return {x / 80 + 8.0125, 4.0125 - y / 80, depth};
}

// The program of a run with normals moves the point along them. The light
// still sees the place it came from.
bool receivers_with_normals()
{
    const Facing toward{0, 0, 0, 0, 0, -1, 0, 0};
    const auto wall = corners({-480.4F, 320.4F, 480.4F, -320.4F}, toward);
    // One and a half steps behind the first caster.
    constexpr double just = 8388609 / double(0xffffff);
    focus_texture_matrix = texels(just);
    focus_light_direction = {0, 0, -3, 0};
    begin("normals");
    receive(wall.at, facing, SHADOW_BUFFER_FOCUS, matrix_base, unchanged);
    // It draws the wall at a distance of 1.6.
    bool right = same("Receiver with normals", {60, 40, 661, 441}, focus_level,
                      [](double x, double y) {
                          return flat((x - 360) * 1.6, (240 - y) * 1.6, just);
                      });

    // Turn the wall around, so that the normals point away from the light. The
    // program moves it by 1 in all, which is now away from the viewer.
    focus_texture_matrix = texels(behind_both);
    Matrix turned = matrix_base;
    turned._11 = turned._33 = -1;
    turned._43 = 4;
    begin("away");
    receive(wall.at, facing, SHADOW_BUFFER_FOCUS, turned, unchanged);
    right &= same("Receiver that faces away", {200, 134, 521, 347}, focus_level,
                  [](double x, double y) {
                      return flat((x - 360) * 3, (240 - y) * 3, behind_both);
                  });

    // As far from the light as the first caster, the wall is lit there. A light
    // along the wall is not behind it.
    const auto colored = corners({-480.4F, 320.4F, 480.4F, -320.4F},
                                 Tinted{0, 0, 0, 0, 0, -1, 0x12345678, 0, 0});
    focus_texture_matrix = texels(0.5);
    focus_light_direction = {5, 0, 0, 0};
    begin("tinted");
    receive(colored.at, tinted, SHADOW_BUFFER_FOCUS, matrix_base, unchanged);
    right &= same("Receiver as deep as a caster", {60, 40, 661, 441},
                  focus_level, [](double x, double y) {
                      return flat((x - 360) * 1.6, (240 - y) * 1.6, 0.5);
                  });

    // The source gives the other buffer's receivers no such lift. They take
    // what the last receiver of this one left.
    caster_texture_matrix = texels(behind_both);
    caster_light_direction = {0, 0, -1, 0};
    begin("kept");
    receive(wall.at, facing, SHADOW_BUFFER_CASTER, matrix_base, unchanged);
    right &=
        same("Receiver of the casters' buffer", {60, 40, 661, 441},
             caster_level, [](double x, double y) {
                 return flat((x - 360) * 1.6, (240 - y) * 1.6, behind_both);
             });
    return right;
}

// The program of a run without normals moves every point alike.
bool receivers_without_normals()
{
    const auto wall =
        corners({-600.5F, 400.5F, 600.5F, -400.5F}, Plain{0, 0, 0, ~0U, 0, 0});
    constexpr Area box{80, 50, 681, 451};
    auto moved = [](double x, double y, double depth) {
        return flat((x - 360) * 2 - 40, (240 - y) * 2 + 20, depth);
    };
    // The light's view narrows toward the right, and the division is different
    // for each pixel.
    constexpr double slope = 1 / 1440.0;
    focus_texture_matrix = texels(behind_both, slope);
    begin("narrowing");
    receive(wall.at, plain, SHADOW_BUFFER_FOCUS, matrix_base, unchanged);
    bool right = same("Receiver in perspective", box, focus_level,
                      [&](double x, double y) {
                          auto seen = moved(x, y, behind_both);
                          const double w = 1 + ((x - 360) * 2 - 40) * slope;
                          return Seen{seen.u / w, seen.v / w, seen.depth};
                      });

    // Beyond the light's reach only the casters give shadow.
    focus_texture_matrix = texels(1.5);
    begin("beyond");
    receive(wall.at, plain, SHADOW_BUFFER_FOCUS, matrix_base, unchanged);
    right &= same("Receiver beyond the light's reach", box, focus_level,
                  [&](double x, double y) { return moved(x, y, 1.5); });

    // The right end of this wall lies as far behind the light as the left end
    // before it. The program raises the divisor there to zero, so it falls
    // from 1 to 0 along the whole wall.
    std::ranges::fill(focus_lift_no_normals, 0.0F);
    const auto passing =
        corners({-640.5F, 320.5F, 639.5F, -320.5F}, Plain{0, 0, 0, ~0U, 0, 0});
    D3DXMATRIX m{};
    m._41 = 4.5F;
    m._42 = 4;
    m._43 = float(behind_both * 0xffffff);
    m._14 = -1 / 640.0F;
    m._44 = -0.5F / 640;
    focus_texture_matrix = m;
    begin("passing");
    receive(passing.at, plain, SHADOW_BUFFER_FOCUS, matrix_base, unchanged);
    right &= same("Receiver that reaches behind the light", {40, 80, 680, 401},
                  focus_level, [](double x, double) {
                      const double w = 1 - (x - 39.75) / 640;
                      return Seen{4.5 / w, 4 / w, behind_both / w};
                  });
    return right;
}

// The programs of blended runs mix two or three places in the world. The last
// weight is what the others leave of one. Nothing lifts these points.
bool receivers_with_bones()
{
    Matrix right_by_80 = matrix_base, up_by_40 = matrix_base;
    right_by_80._41 = 160;
    up_by_40._42 = 80;
    transform_set(D3DTS_WORLD + 1, &right_by_80);
    transform_set(D3DTS_WORLD + 2, &up_by_40);
    caster_texture_matrix = texels(behind_both);
    const Wall wall{-480.03125F, 320.03125F, 480.5F, -320.5F};
    auto place = [](double x, double y) {
        return flat((x - 360) * 2, (240 - y) * 2, behind_both);
    };
    // The right side goes with the second bone by three quarters.
    auto two = corners(wall, Bent{0, 0, 0, 1, 0, 0, -1, 0, 0});
    two.at[1].first = two.at[3].first = 0.25F;
    begin("two bones");
    receive(two.at, bent, SHADOW_BUFFER_CASTER, matrix_base, unchanged);
    bool right =
        same("Receiver on two bones", {120, 80, 661, 401}, caster_level, place);
    // The whole wall goes with the third by a half, and the right side with the
    // second by a quarter.
    auto three = corners(wall, Joined{0, 0, 0, 0.5F, 0, 0, 0, -1, 0, 0});
    for (unsigned i : {1, 3}) {
        three.at[i].first = three.at[i].second = 0.25F;
    }
    begin("three bones");
    receive(three.at, joined, SHADOW_BUFFER_CASTER, matrix_base, unchanged);
    right &= same("Receiver on three bones", {120, 60, 621, 381}, caster_level,
                  place);

    // The same row of pixels by numbers. The shadow of the first caster begins
    // at column 160, where a little less than half of the light is left.
    begin("numbers");
    receive(two.at, bent, SHADOW_BUFFER_CASTER, matrix_base, unchanged);
    const auto pixels = frame_pixels(picture_take(), NGB_SHADER_DIRECTORY);
    constexpr std::pair<unsigned, int> reds[]{{159, 200}, {160, 65}, {170, 49},
                                              {180, 37},  {200, 37}, {299, 37},
                                              {319, 65},  {320, 200}};
    for (const auto &[column, red] : reds) {
        const int found = pixels[(240 * size_t(width) + column) * 4];
        if (std::abs(found - red) > 1) {
            std::printf("Column %u is %d, not %d\n", column, found, red);
            right = false;
        }
    }
    return right;
}

// The matrix of a light that sees every point behind the first caster.
D3DXMATRIX one_place()
{
    D3DXMATRIX m{};
    m._41 = 5;
    m._42 = 4;
    m._43 = float(behind_both * 0xffffff);
    m._44 = 1;
    return m;
}

// A receiver goes over what is on the target already, so its states decide
// where it shows. All of these lie behind the first caster. Each row holds one
// state. A receiver without it would change some of the pixels.
bool receivers_with_states()
{
    std::ranges::fill(focus_lift_no_normals, 0.0F);
    focus_texture_matrix = one_place();
    // The strip covers the pixels of the box and stands this far away.
    auto place = [](const Area &box, float away) {
        auto result = corners(
            {(box.left - 360.25F) * away, (240.25F - box.top) * away,
             (box.right - 360.25F) * away, (240.25F - box.bottom) * away},
            Plain{0, 0, 0, 0xffc86428, 0, 0});
        for (auto &v : result.at) {
            v.z = away;
        }
        return result;
    };
    auto stand = [&](const Area &box, float away, D3DCOLOR color, auto change) {
        auto wall = place(box, away);
        for (auto &v : wall.at) {
            v.color = color;
        }
        transform_set(D3DTS_WORLD, &matrix_base);
        transform_set(D3DTS_VIEW, &camera_matrices.view);
        transform_set(D3DTS_PROJECTION, &camera_matrices.projection);
        draw(wall.at, plain, change);
    };
    auto shade = [&](const Area &box, auto change) {
        receive(place(box, 2).at, plain, SHADOW_BUFFER_FOCUS, matrix_base,
                change);
    };
    constexpr D3DCOLOR brown = 0xffc86428, green = 0xff20c040;
    constexpr Bytes brown_bytes = ground, green_bytes{0x20, 0xc0, 0x40};
    const Bytes shadow = darkened(focus_level, 0);
    // The first stage passes on the vertex color.
    texture_stage_state_set_cached(0, D3DTSS_COLORARG2, D3DTA_CURRENT);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAARG2, D3DTA_CURRENT);

    struct Row {
        const char *name;
        Bytes left, right;
    };
    std::vector<Row> done;
    // The left and the right half of the next row.
    auto halves = [&](const char *name, const Bytes &left, const Bytes &right) {
        const unsigned top = 20 + 60 * unsigned(done.size());
        done.push_back({name, left, right});
        return std::array{Area{100, top, 300, top + 40},
                          Area{300, top, 500, top + 40},
                          Area{100, top, 500, top + 40}};
    };
    begin("states");
    {
        const auto [left, right, all] =
            halves("depth test", shadow, green_bytes);
        stand(all, 2, brown, unchanged);
        stand(right, 1.5F, green, unchanged);
        shade(all, unchanged);
    }
    {
        // Past one half a step of depth is 2 to the power of -20 out here. The
        // source pulls the receiver 3 steps forward.
        const auto [left, right, all] =
            halves("depth offset", shadow, brown_bytes);
        stand(left, 2 - 0x2p-20F, brown, unchanged);
        stand(right, 2 - 0x5p-20F, brown, unchanged);
        shade(all, unchanged);
    }
    {
        const auto [left, right, all] = halves("culling", shadow, brown_bytes);
        stand(all, 2, brown, unchanged);
        render_state_set_cached(D3DRS_CULLMODE, D3DCULL_CW);
        shade({left.right, left.top, left.left, left.bottom}, unchanged);
        shade(right, unchanged);
        render_state_set_cached(D3DRS_CULLMODE, D3DCULL_NONE);
    }
    {
        const auto [left, right, all] =
            halves("depth write", green_bytes, green_bytes);
        shade(left, unchanged);
        stand(all, 3, green, unchanged);
    }
    {
        // The pixel shader's alpha is zero.
        const auto [left, right, all] =
            halves("alpha test", shadow, brown_bytes);
        stand(all, 2, brown, unchanged);
        shade(left, unchanged);
        shade(right, [] {
            render_state_set_cached(D3DRS_ALPHATESTENABLE, 1);
            render_state_set_cached(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
            render_state_set_cached(D3DRS_ALPHAREF, 0);
        });
        render_state_set_cached(D3DRS_ALPHATESTENABLE, 0);
    }
    {
        const auto [left, right, all] =
            halves("stencil test", shadow, brown_bytes);
        auto stencil = [](unsigned func, unsigned pass, unsigned ref) {
            render_state_set_cached(D3DRS_STENCILENABLE, 1);
            render_state_set_cached(D3DRS_STENCILFAIL, D3DSTENCILOP_KEEP);
            render_state_set_cached(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP);
            render_state_set_cached(D3DRS_STENCILMASK, 255);
            render_state_set_cached(D3DRS_STENCILWRITEMASK, 255);
            render_state_set_cached(D3DRS_STENCILFUNC, func);
            render_state_set_cached(D3DRS_STENCILPASS, pass);
            render_state_set_cached(D3DRS_STENCILREF, ref);
        };
        stand(left, 2, brown,
              [&] { stencil(D3DCMP_ALWAYS, D3DSTENCILOP_REPLACE, 2); });
        stand(right, 2, brown,
              [&] { stencil(D3DCMP_ALWAYS, D3DSTENCILOP_REPLACE, 1); });
        shade(all, [&] { stencil(D3DCMP_EQUAL, D3DSTENCILOP_KEEP, 2); });
        render_state_set_cached(D3DRS_STENCILENABLE, 0);
    }
    const auto pixels = frame_pixels(picture_take(), NGB_SHADER_DIRECTORY);
    bool good = true;
    for (unsigned i = 0; i < done.size(); ++i) {
        unsigned wrong = 0;
        for (unsigned y = 20 + 60 * i; y < 60 + 60 * i; ++y) {
            for (unsigned x = 100; x < 500; ++x) {
                wrong += !close(&pixels[(size_t(y) * width + x) * 4],
                                x < 300 ? done[i].left : done[i].right);
            }
        }
        std::printf("Receiver's %s, %u of 16000 pixels differ\n", done[i].name,
                    wrong);
        good &= !wrong;
    }
    return good;
}

// Clear a buffer and draw no caster into it.
void clear_alone(D3DTexture *texture, D3DSurface *colors)
{
    empty(texture, colors);
    D3DDevice_SetRenderTarget(saved_render_target, saved_depth_buffer);
}

// Whether a wall over the whole screen is lit, or in shadow, in every pixel.
bool even(const char *name, bool lit, const Bytes &level)
{
    const auto pixels = frame_pixels(picture_take(), NGB_SHADER_DIRECTORY);
    const Bytes color = darkened(level, lit);
    unsigned wrong = 0;
    for (size_t i = 0; i < pixels.size(); i += 4) {
        wrong += !close(&pixels[i], color);
    }
    std::printf("Receiver of %s, %u pixels differ\n", name, wrong);
    std::fflush(stdout);
    return !wrong;
}

// The game clears a buffer before it looks for casters. Where there are none,
// all of a receiver is lit, whatever the pass before had there.
bool receiver_without_casters()
{
    // The wall covers the screen.
    const auto wall =
        corners({-800, 600, 800, -600}, Plain{0, 0, 0, ~0U, 0, 0});
    focus_texture_matrix = texels(behind_both);
    auto draws = [&] {
        clear_alone(focus_shadow_texture, focus_color_target);
        receive(wall.at, plain, SHADOW_BUFFER_FOCUS, matrix_base, unchanged);
    };
    // Each of these textures lies at the same place in memory of its own, so
    // the words of a clear alone do not tell them apart.
    begin("either");
    const bool either = stops("one of two shadow buffers", draws);
    auto *const other = std::exchange(caster_shadow_texture, nullptr);
    picture_screen("empty", 0);
    clear_screen();
    fill(focus_shadow_texture, focus_color_target);
    draws();
    caster_shadow_texture = other;
    return even("an empty buffer", true, focus_level) && either;
}

// A model file with nothing but a depth texture, which starts out with the same
// word in every texel.
struct TextureFile {
    Pack pack{};
    unsigned sections[2]{offsetof(TextureFile, meshes),
                         offsetof(TextureFile, xpr)};
    unsigned info = 0;
    Pack meshes{};
    XPR_HEADER xpr{XPR_MAGIC, sizeof(TextureFile) - offsetof(TextureFile, xpr),
                   offsetof(TextureFile, texels) - offsetof(TextureFile, xpr)};
    unsigned head[9]{XPR_BLOCK_MARK, 28, 0, 1};
    unsigned header[sizeof(D3DTexture) / 4]{};
    unsigned end = ~0U;
    unsigned texels[columns * rows];

    // One texel can differ from the others.
    TextureFile(unsigned word, unsigned last)
    {
        std::ranges::fill(texels, word);
        texels[columns * rows - 1] = last;
        XGSetTextureHeader(columns, rows, 1, D3DFMT_LIN_D24S8, texture(), 0,
                           columns * 4);
        pack.count = 2;
        pack.offsets = offsetof(TextureFile, sections);
        pack.second_table = offsetof(TextureFile, info);
        meshes.offsets = meshes.second_table = sizeof meshes;
        ngb::bind_model(file(), sizeof *this);
    }
    ~TextureFile()
    {
        texture_set_cached(0, nullptr);
        ngb::release_model(file());
        ngb::model_bytes_replaced(this, sizeof *this);
    }
    D3DTexture *texture()
    {
        return reinterpret_cast<D3DTexture *>(header);
    }
    ModelFile *file()
    {
        return reinterpret_cast<ModelFile *>(this);
    }
};

// The chip keeps a buffer until something fills it again, and the game goes on
// to receive from it in later turns.
bool receivers_of_kept_buffers()
{
    std::ranges::fill(focus_lift_no_normals, 0.0F);
    const auto wall =
        corners({-480.5F, 320.5F, 480.5F, -320.5F}, Plain{0, 0, 0, ~0U, 0, 0});
    const auto screen =
        corners({-800, 600, 800, -600}, Plain{0, 0, 0, ~0U, 0, 0});
    // The light sees the wall across the buffer, and the screen at one place.
    auto look = [&](const auto &at, int buffer) {
        const auto light = &at == &wall ? texels(behind_both) : one_place();
        focus_texture_matrix = caster_texture_matrix = light;
        picture_screen("kept", 0);
        clear_screen();
        receive(at.at, plain, buffer, matrix_base, unchanged);
    };
    begin("filled");
    picture_take();
    bool right = true;
    for (const char *name : {"Receiver in the next picture",
                             "Receiver in the picture after that"}) {
        look(wall, SHADOW_BUFFER_FOCUS);
        right &= same(
            name, {120, 80, 601, 401}, focus_level, [](unsigned x, unsigned y) {
                return flat(2 * (x - 360.0), 2 * (240.0 - y), behind_both);
            });
    }
    // A clear without a caster takes the shadow from later pictures too.
    auto *const other = std::exchange(caster_shadow_texture, nullptr);
    picture_screen("cleared", 0);
    clear_alone(focus_shadow_texture, focus_color_target);
    receive(screen.at, plain, SHADOW_BUFFER_FOCUS, matrix_base, unchanged);
    picture_take();
    caster_shadow_texture = other;
    look(screen, SHADOW_BUFFER_FOCUS);
    right &= even("a buffer emptied before", true, focus_level);

    // No picture follows these casters, so what they leave is not known.
    fill(focus_shadow_texture, focus_color_target);
    right &= stops("no picture saw filled",
                   [&] { look(screen, SHADOW_BUFFER_FOCUS); });

    // A stage's buffer is a texture in its model. Before the first pass it has
    // what the file has there.
    constexpr unsigned nearer = 0x40000000, farthest = 0xffffff00;
    alignas(128) std::byte place[sizeof(TextureFile)];
    auto load = [&](unsigned word, unsigned last) {
        auto *file = new (place) TextureFile(word, last);
        caster_shadow_texture_set(file->texture());
        return std::unique_ptr<TextureFile, decltype([](TextureFile *old) {
                                   old->~TextureFile();
                               })>(file);
    };
    auto file = load(nearer, nearer);
    look(screen, SHADOW_BUFFER_CASTER);
    right &= even("a file's near texels", false, caster_level);
    // Another file at the same place brings its own.
    file.reset();
    file = load(farthest, farthest);
    look(screen, SHADOW_BUFFER_CASTER);
    right &= even("a file's far texels", true, caster_level);
    picture_screen("filled", 0);
    fill(caster_shadow_texture, caster_color_target);
    picture_take();
    look(wall, SHADOW_BUFFER_CASTER);
    right &=
        same("Receiver of a filled texture of a file", {120, 80, 601, 401},
             caster_level, [](unsigned x, unsigned y) {
                 return flat(2 * (x - 360.0), 2 * (240.0 - y), behind_both);
             });
    file.reset();
    file = load(nearer, farthest);
    right &= stops("picture in its file",
                   [&] { look(screen, SHADOW_BUFFER_CASTER); });
    // It may also have been filled while no picture was made.
    file.reset();
    file = load(farthest, farthest);
    fill(caster_shadow_texture, caster_color_target);
    right &= stops("no picture saw filled",
                   [&] { look(screen, SHADOW_BUFFER_CASTER); });
    file.reset();
    caster_shadow_texture_set(other);
    return right;
}

// A receiver that cannot be drawn as the chip draws it.
bool receivers_refused()
{
    const auto wall =
        corners({-600.5F, 400.5F, 600.5F, -400.5F}, Plain{0, 0, 0, ~0U, 0, 0});
    focus_texture_matrix = texels(behind_both);
    auto draws = [&](auto change) {
        receive(wall.at, plain, SHADOW_BUFFER_FOCUS, matrix_base, change);
    };
    auto stage = [&](D3DTEXTURESTAGESTATETYPE state, unsigned value,
                     unsigned after) {
        begin("refused");
        const bool stopped = stops("shadow buffer", [&] {
            draws([&] { texture_stage_state_set_cached(0, state, value); });
        });
        texture_stage_state_set_cached(0, state, after);
        return stopped;
    };
    bool right = stage(D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP, D3DTADDRESS_WRAP);
    right &= stage(D3DTSS_BORDERCOLOR, 0, 0);
    right &= stage(D3DTSS_MINFILTER, D3DTEXF_POINT, D3DTEXF_LINEAR);
    right &= stage(D3DTSS_MAGFILTER, D3DTEXF_POINT, D3DTEXF_LINEAR);
    begin("compared");
    right &= stops("shadow comparison", [&] {
        draws([] {
            render_state_set_cached(D3DRS_SHADOWFUNC, D3DCMP_LESSEQUAL);
        });
    });
    // Nothing is drawn with a program that is not understood.
    auto &device = *D3D__pDevice;
    right &= left_out("vertex program of a shadow receiver", [&] {
        unsigned *word = nullptr, kept = 0;
        draws([&] {
            word = &device.program[device.vertex_shader_address][1];
            kept = *word;
            *word |= 15 << 21;
        });
        *word = kept;
    });
    bump_pixel_shader_create();
    right &= left_out("pixel shader beside a vertex program", [&] {
        draws([] { pixel_shader_set_cached(bump_pixel_shader); });
    });
    // Without a pixel shader the program's draw would show the buffer itself.
    right &= left_out("image that no file has",
                      [&] { draws([] { pixel_shader_set_cached(nullptr); }); });
    // The source turns the shader off for a run without texture coordinates.
    // The chip draws nothing then, so the picture lacks nothing.
    begin("run without a shader");
    const auto bare = corners({-1, 1, 1, -1}, Plain{});
    receive(bare.at, D3DFVF_XYZ | D3DFVF_DIFFUSE, SHADOW_BUFFER_FOCUS,
            matrix_base, unchanged);
    right &= picture_untranslated().empty() && picture_take().draws().empty();
    // The view of a buffer without casters has an infinite scale.
    focus_texture_matrix._11 = std::numeric_limits<float>::infinity();
    right &= left_out("RECEIVER_CONSTANT_TEXELS", [&] { draws(unchanged); });
    return right;
}
} // namespace

bool shadows_received()
{
    Scene scene;
    const bool normals = receivers_with_normals();
    const bool plain = receivers_without_normals();
    const bool bones = receivers_with_bones();
    const bool states = receivers_with_states();
    const bool empty = receiver_without_casters();
    const bool kept = receivers_of_kept_buffers();
    const bool refused = receivers_refused();
    const bool right =
        normals && plain && bones && states && empty && kept && refused;
    // The later pictures begin without a clear.
    begin_device_frame();
    return right;
}
