// Draw the game's fades and frozen pictures over a known one, and compare the
// pixels. All of it is synthetic and no disc is read. The game's own functions
// draw everything.
#include "disc_picture.h"
#include "graphics_memory.h"
#include "app/draws.h"
#include "d3d8/device.h"
#include "d3d8/resource.h"
#include "game/mode_files.h"
#include "math/angle.h"
#include "math/matrix_stack.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/point_set.h"
#include "render/quad.h"
#include "render/state_cache.h"
#include "render/vertex.h"
#include "render/vertex_draw.h"
#include "screen/buffer.h"
#include "screen/dissolve.h"
#include "screen/filter.h"
#include "screen/freeze.h"
#include "screen/grid.h"
#include "screen/overlay.h"
#include "screen/screen.h"
#include "screen/shade.h"
#include "screen/spin.h"
#include "screen/tint.h"
#include "system/main.h"
#include "ui/draw_list.h"
#include <d3d8.h>
#include <xgraphics.h>
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <optional>
#include <span>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

extern D3DSurface *screen_render_target, *screen_depth_buffer;
void screen_tints_draw();
void screen_freeze_draw();
void screen_small_capture_draw();
void screen_overlay_capture_draw();
extern D3DTexture *screen_freeze_texture;
struct TextureTap {
    float weight, x, y;
};
extern TextureTap screen_filter_taps_down[], screen_filter_taps_across[];
int screen_filter_result_draw();
extern D3DTexture *screen_filter_result;

namespace
{
using Rgb = std::array<int, 3>;

// Whether every pixel has this color, give or take a step of rounding.
bool shows(const char *name, const ngb::frame::Frame &frame, const Rgb &color)
{
    const auto pixels = frame_pixels(frame, NGB_SHADER_DIRECTORY);
    unsigned wrong = 0;
    for (size_t i = 0; i < pixels.size(); i += 4) {
        for (unsigned n = 0; n < color.size(); ++n) {
            if (std::abs(pixels[i + n] - color[n]) > 1) {
                ++wrong;
                break;
            }
        }
    }
    std::printf("%s, %u pixels differ, the first is %d %d %d\n", name, wrong,
                pixels[0], pixels[1], pixels[2]);
    std::fflush(stdout);
    return !wrong;
}

// Begin a picture as each frame of the game begins, with a clear to a color.
// The queue leaves the states of its screen quads to the draw list.
void begin(const char *name, D3DCOLOR color)
{
    picture_frame(name, color);
    quad_states_begin();
}

// The buffers change places as in D3DDevice_Swap, which waits for a blank too.
ngb::frame::Frame end()
{
    auto &buffers = D3D__pDevice->buffers;
    std::swap(buffers[0]->Data, buffers[1]->Data);
    begin_device_frame();
    return picture_take();
}

void tint(int index, ScreenTintMode mode, unsigned char alpha)
{
    screen_tint_start(index, mode, SCREEN_TINT_HELD, alpha, 0, 0);
}

bool tinted(const char *name, D3DCOLOR under, const Rgb &color)
{
    begin(name, under);
    screen_tints_draw();
    const auto frame = end();
    for (int i = 0; i < SCREEN_TINTS; ++i) {
        screen_tint_stop(i);
        screen_tints[i].steps_left = 0;
    }
    return shows(name, frame, color);
}

constexpr D3DCOLOR red = 0xffff0000, green = 0xff00ff00, black = 0xff000000;

// The shade's last draw leaves its first stage at twice the image times the
// factor. A tint that comes next has no image, so its color comes out doubled.
// The shade adds nothing here, because its image is black.
bool tints_after_shade()
{
    screen_filter_result = texture_create(64, 64, D3DFMT_A8R8G8B8);
    constexpr size_t bytes = 64 * 64 * 4;
    std::memset(ngb::graphics_data(screen_filter_result,
                                   screen_filter_result->Data, bytes),
                0, bytes);
    bool right = true;
    const auto over = [&](const char *name, ScreenTintMode mode,
                          const Rgb &color) {
        begin(name, red);
        screen_filter_result_draw();
        tint(0, mode, 64);
        screen_tints_draw();
        const auto frame = end();
        screen_tint_stop(0);
        screen_tints[0].steps_left = 0;
        right &= shows(name, frame, color);
    };
    over("Grey tint after a shade", SCREEN_TINT_GREY, {191, 255, 255});
    over("Black tint after a shade", SCREEN_TINT_BLACK, {191, 0, 0});
    assert(!D3DResource_Release(screen_filter_result));
    screen_filter_result = nullptr;
    return right;
}

// Run what the turn queued, in the game's own order.
ngb::frame::Frame run(const char *name, D3DCOLOR under)
{
    begin(name, under);
    draw_queue_run(DRAW_GROUP_FRAME);
    draw_queue_reset();
    return end();
}

// Show a frozen picture of this opacity over the tints of this turn.
void dissolve(float alpha)
{
    screen_dissolve.alpha = alpha;
    screen_dissolve.order = SCREEN_DISSOLVE_ORDER + 1;
    screen_dissolve_queue();
}
} // namespace

bool fades_drawn()
{
    screen_effects_init();
    begin_device_frame();
    bool right = true;
    tint(0, SCREEN_TINT_BLACK, 255);
    right &= tinted("Opaque fade to black", red, {0, 0, 0});
    tint(0, SCREEN_TINT_BLACK, 128);
    right &= tinted("Half a fade to black", red, {127, 0, 0});
    tint(0, SCREEN_TINT_BLACK, 0);
    right &= tinted("Clear fade", red, {255, 0, 0});
    // The later tint lies over the earlier one.
    tint(0, SCREEN_TINT_BLACK, 128);
    tint(1, SCREEN_TINT_RED, 64);
    right &= tinted("Red tint over a black one", green, {64, 95, 0});
    // This one adds its grey only as far as the picture is dark.
    tint(0, SCREEN_TINT_GREY, 64);
    right &= tinted("Grey tint", red, {191, 128, 128});
    right &= tints_after_shade();
    // The end of play goes to black from step 60 to step 180. The picture that
    // it holds under the black has tests of its own below.
    screen_freeze_texture = texture_create(512, 512, D3DFMT_A8R8G8B8);
    for (const auto &[time, left] : {std::pair{120, 127}, {178, 5}}) {
        begin("end of play", red);
        screen_freeze_time = float(time);
        screen_freeze_draw();
        right &= shows("Fade at the end of play", end(), {left, 0, 0});
    }
    assert(!D3DResource_Release(screen_freeze_texture));
    screen_freeze_texture = nullptr;
    screen_freeze_time = 0;
    return right;
}

namespace
{
// Show a picture whose left half is red. The right is green.
void show_halves()
{
    begin("shown", red);
    QuadVertex half[4]{};
    for (int i = 0; i < 4; ++i) {
        half[i].x = i & 1 ? 720 : 360;
        half[i].y = i & 2 ? 480 : 0;
        half[i].w = 1;
        half[i].color = green;
    }
    QuadHeader header{};
    header.blend = QUAD_BLEND_ALPHA;
    QuadDraw quad{half, &header};
    quad_draw(&quad);
    end();
}

// A picture worked out here, one color to a pixel and from 0 to 255.
struct Plane {
    unsigned width, height;
    std::vector<std::array<float, 3>> colors;

    template <class Color>
    Plane(unsigned width, unsigned height, Color color)
        : width(width), height(height), colors(size_t(width) * height)
    {
        for (unsigned y = 0; y < height; ++y) {
            for (unsigned x = 0; x < width; ++x) {
                for (unsigned n = 0; n < 3; ++n) {
                    // A target keeps eight bits.
                    colors[size_t(y) * width + x][n] = std::round(
                        std::clamp(color(x + 0.5F, y + 0.5F)[n], 0.F, 255.F));
                }
            }
        }
    }
    // The mix of the four nearest pixels, as a linear filter has it. The
    // coordinates count pixels, and those outside repeat the edge.
    std::array<float, 3> at(float x, float y) const
    {
        x = std::clamp(x - 0.5F, 0.F, float(width - 1));
        y = std::clamp(y - 0.5F, 0.F, float(height - 1));
        const auto left = unsigned(x), top = unsigned(y);
        const auto right = std::min<unsigned>(left + 1, width - 1);
        const auto bottom = std::min<unsigned>(top + 1, height - 1);
        std::array<float, 3> mixed{};
        for (unsigned n = 0; n < 3; ++n) {
            auto row = [&](unsigned line) {
                const auto *from = &colors[size_t(line) * width];
                return std::lerp(from[left][n], from[right][n],
                                 x - float(left));
            };
            mixed[n] = std::lerp(row(top), row(bottom), y - float(top));
        }
        return mixed;
    }
    // The same where the texture repeats.
    std::array<float, 3> wrapped(float x, float y) const
    {
        auto mixed = at(x, y);
        const float over[]{std::max<float>(0.5F - x, x + 0.5F - float(width)),
                           std::max<float>(0.5F - y, y + 0.5F - float(height))};
        const std::array<float, 3> other[]{at(float(width) - x, y),
                                           at(x, float(height) - y)};
        for (unsigned i = 0; i < 2; ++i) {
            for (unsigned n = 0; n < 3 && over[i] > 0; ++n) {
                mixed[n] = std::lerp(mixed[n], other[i][n], over[i]);
            }
        }
        return mixed;
    }
};

// Whether a picture is this plane, give or take the bits that a filter loses.
// check_pictures must also be able to draw the last frame again as it is.
bool matches(const char *name, std::span<const ngb::frame::Frame> frames,
             const Plane &plane)
{
    const auto pixels = frame_pixels(frames, NGB_SHADER_DIRECTORY);
    assert(pixels.size() == plane.colors.size() * 4);
    unsigned wrong = 0;
    float worst = 0;
    for (size_t i = 0; i < plane.colors.size(); ++i) {
        float off = 0;
        for (unsigned n = 0; n < 3; ++n) {
            off = std::max<float>(
                off, std::abs(pixels[i * 4 + n] - plane.colors[i][n]));
        }
        wrong += off > 2;
        worst = std::max<float>(worst, off);
    }
    const auto redrawn = redrawn_pixels(frames, NGB_SHADER_DIRECTORY);
    std::printf("%s, %u pixels differ, the worst by %.1f, %zu when redrawn\n",
                name, wrong, worst, redrawn);
    std::fflush(stdout);
    return !wrong && !redrawn;
}

// The corners count edges of pixels, and the game's lie on their centers.
void draw_corners(float left, float top, float right, float bottom,
                  const std::array<D3DCOLOR, 4> &colors,
                  D3DTexture *texture = nullptr)
{
    QuadVertex corners[4]{};
    for (int i = 0; i < 4; ++i) {
        corners[i].x = (i & 1 ? right : left) - 0.5F;
        corners[i].y = (i & 2 ? bottom : top) - 0.5F;
        corners[i].w = 1;
        corners[i].color = colors[i];
        corners[i].u = float(i & 1);
        corners[i].v = float(i >> 1);
    }
    QuadHeader header{};
    header.texture = texture;
    header.blend = QUAD_BLEND_ALPHA;
    QuadDraw quad{corners, &header};
    quad_draw(&quad);
}

// Something with slopes and edges in it, over a green screen.
constexpr std::array<D3DCOLOR, 4> slopes{0xff000000, 0xffff0000, 0xff0000ff,
                                         0xffff00ff};
void draw_scene()
{
    draw_corners(0, 0, 720, 480, slopes);
    draw_corners(200, 100, 501, 303, {green, green, green, green});
}
Plane scene()
{
    return {720, 480, [](float x, float y) {
                if (x > 200 && x < 501 && y > 100 && y < 303) {
                    return std::array{0.F, 255.F, 0.F};
                }
                return std::array{255 * x / 720, 0.F, 255 * y / 480};
            }};
}

bool matches(const char *name, const ngb::frame::Frame &frame,
             const Plane &plane)
{
    return matches(name, std::span(&frame, 1), plane);
}

// The small screen texture holds the picture as it was at the capture.
bool picture_so_far()
{
    begin("so far", green);
    draw_scene();
    screen_flags = 0;
    screen_captures_queue();
    draw_queue_run(DRAW_GROUP_FRAME);
    draw_queue_reset();
    // What comes later is not in it.
    draw_corners(0, 0, 720, 480, {black, black, black, black});
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    draw_corners(0, 0, 720, 480,
                 {OPAQUE_WHITE, OPAQUE_WHITE, OPAQUE_WHITE, OPAQUE_WHITE},
                 screen_buffers[1].texture);
    const auto full = scene();
    const Plane small(256, 256, [&](float x, float y) {
        return full.at(x * 720 / 256, y * 480 / 256);
    });
    return matches("Copy of the picture so far", end(),
                   {720, 480, [&](float x, float y) {
                        return small.at(x * 256 / 720, y * 256 / 480);
                    }});
}

// The Data of a model's texture counts from the start of its file, and can be
// the number that the buffer of the screen has. It does not show the screen.
bool texture_at_the_buffer()
{
    begin("model's texture", green);
    draw_scene();
    D3DTexture texture;
    XGSetTextureHeader(256, 256, 1, D3DFMT_LIN_A8R8G8B8, &texture,
                       D3D__pDevice->buffers[0]->Data, 0);
    draw_corners(0, 0, 360, 240,
                 {OPAQUE_WHITE, OPAQUE_WHITE, OPAQUE_WHITE, OPAQUE_WHITE},
                 &texture);
    texture_set_cached(0, nullptr);
    return matches("Texture with the number of the buffer", end(), scene());
}

float share(unsigned packed, unsigned shift)
{
    return float(packed >> shift & 0xff) / 255;
}

// An operation of a stage and its two arguments.
struct Operation {
    unsigned op, first, second;
};
void second_stage(const Operation &color, const Operation &alpha)
{
    for (const auto &[at, to] :
         {std::pair{D3DTSS_COLOROP, color}, std::pair{D3DTSS_ALPHAOP, alpha}}) {
        texture_stage_state_set_cached(1, at, to.op);
        texture_stage_state_set_cached(1, at + 2, to.first);
        texture_stage_state_set_cached(1, at + 3, to.second);
    }
}

// The draw before the copy can leave a second stage on, and the copy's own draw
// does not turn it off. It takes the texture away from the stage, and makes the
// texture factor white.
bool copy_after_two_stages()
{
    constexpr D3DCOLOR factor = 0x80ff8040;
    constexpr Operation tinted{D3DTOP_MODULATE, D3DTA_TFACTOR, D3DTA_CURRENT},
        masked{D3DTOP_MODULATE, D3DTA_CURRENT, D3DTA_TEXTURE},
        first{D3DTOP_SELECTARG1, D3DTA_CURRENT, D3DTA_TEXTURE},
        second{D3DTOP_SELECTARG2, D3DTA_TFACTOR, D3DTA_CURRENT},
        off{D3DTOP_DISABLE, D3DTA_TFACTOR, D3DTA_CURRENT},
        blended{D3DTOP_BLENDTEXTUREALPHA, D3DTA_TEXTURE, D3DTA_CURRENT},
        summed{D3DTOP_MULTIPLYADD, D3DTA_TEXTURE, D3DTA_DIFFUSE},
        added{D3DTOP_ADD, D3DTA_CURRENT, D3DTA_TFACTOR};
    const auto full = scene();
    const Plane small(256, 256, [&](float x, float y) {
        return full.at(x * 720 / 256, y * 480 / 256);
    });
    auto show = [] {
        texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
        texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
        draw_corners(0, 0, 720, 480,
                     {OPAQUE_WHITE, OPAQUE_WHITE, OPAQUE_WHITE, OPAQUE_WHITE},
                     screen_buffers[1].texture);
    };
    bool right = true;
    for (const auto &[color, alpha] :
         {std::pair{masked, masked}, std::pair{first, masked},
          std::pair{tinted, tinted}, std::pair{second, tinted},
          std::pair{tinted, off}, std::pair{blended, summed}}) {
        begin("two stages", green);
        draw_scene();
        texture_set_cached(1, screen_buffers[0].texture);
        render_state_set_cached(D3DRS_TEXTUREFACTOR, factor);
        second_stage(color, alpha);
        screen_small_capture_draw();
        quad_states_begin();
        draw_corners(0, 0, 720, 480, {black, black, black, black});
        // The factor counts where the draw does not make it white.
        render_state_set_cached(D3DRS_TEXTUREFACTOR, factor);
        second_stage(color, alpha);
        show();
        const auto amount = [&](const Operation &by, unsigned shift) {
            return by.op == D3DTOP_MODULATE && by.first == D3DTA_TFACTOR
                       ? share(factor, shift)
                       : 1;
        };
        const float opacity = amount(alpha, 24);
        const float by[]{amount(color, 16), amount(color, 8), amount(color, 0)};
        right &= matches("Copy after two stages", end(),
                         {720, 480, [&](float x, float y) {
                              auto shown =
                                  small.at(x * 256 / 720, y * 256 / 480);
                              for (unsigned n = 0; n < 3; ++n) {
                                  shown[n] *= by[n] * opacity;
                              }
                              return shown;
                          }});
    }
    // Nothing translates a stage that adds, or one with a texture of its own.
    // The picture then says what it lacks, and nobody knows what the copy has.
    begin("other stages", red);
    screen_small_capture_draw();
    draw_corners(0, 0, 720, 480, {black, black, black, black});
    second_stage(masked, masked);
    texture_set_cached(1, screen_buffers[0].texture);
    show();
    second_stage(added, added);
    show();
    screen_small_capture_draw();
    quad_states_begin();
    show();
    const auto lacks = picture_untranslated();
    const auto stages = lacks.find("texture stages of a copy of the screen");
    right &= stages != lacks.end() && stages->second == 3;
    return right & shows("Copy after other stages", end(), {0, 0, 0});
}

// Draw into a screen texture as the game does, without a depth buffer.
template <class Draw> void draw_into(D3DTexture *texture, Draw draw)
{
    auto *level = D3DTexture_GetSurfaceLevel2(texture, 0);
    D3DDevice_SetRenderTarget(level, nullptr);
    draw();
    D3DDevice_SetRenderTarget(screen_render_target, screen_depth_buffer);
    D3DResource_Release(level);
}

// A draw over a part of a copy that a draw has read already is not translated.
// Nobody may take the texture for what it had before the copy.
bool copy_lost()
{
    begin("drawn over", red);
    for (auto &buffer : screen_buffers) {
        draw_into(buffer.texture, [] {
            D3DDevice_Clear(0, nullptr, D3DCLEAR_TARGET, green, 1, 0);
        });
    }
    screen_small_capture_draw();
    quad_states_begin();
    auto show = [] {
        draw_corners(0, 0, 720, 480,
                     {OPAQUE_WHITE, OPAQUE_WHITE, OPAQUE_WHITE, OPAQUE_WHITE},
                     screen_buffers[1].texture);
    };
    show();
    draw_into(screen_buffers[1].texture, [] {
        draw_corners(0, 0, 100, 100,
                     {OPAQUE_WHITE, OPAQUE_WHITE, OPAQUE_WHITE, OPAQUE_WHITE},
                     screen_buffers[0].texture);
    });
    show();
    const bool named = picture_untranslated().contains(
        "copy of the screen over a part of a texture");
    return shows("Copy that is drawn over", end(), {255, 0, 0}) && named;
}

// Draw a box of whole pixels into the small copy as the game draws a strip of a
// model there.
void draw_box(unsigned left, unsigned top, unsigned right, unsigned bottom,
              float depth, D3DCOLOR color, D3DTexture *texture = nullptr)
{
    struct Corner {
        float x, y, z;
        D3DCOLOR color;
        float u, v;
    } corners[4];
    for (int i = 0; i < 4; ++i) {
        const auto x = float(i & 1 ? right : left);
        const auto y = float(i & 2 ? bottom : top);
        const auto u = float(i & 1), v = float(i >> 1);
        corners[i] = {
            (x - 0.25F) / 128 - 1, 1 - (y - 0.25F) / 128, depth, color, u, v};
    }
    texture_set_cached(0, texture);
    auto *buffer = D3DDevice_CreateVertexBuffer2(sizeof corners);
    std::memcpy(ngb::graphics_data(buffer, buffer->Data, sizeof corners),
                corners, sizeof corners);
    vertex_shader_set_cached(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1);
    D3DDevice_SetStreamSource(0, buffer, sizeof *corners);
    constexpr std::array<uint16_t, 4> strip{0, 1, 2, 3};
    picture_strip(DRAW_GROUP_BUFFER, strip);
    D3DDevice_SetStreamSource(0, nullptr, 0);
    assert(!D3DResource_Release(buffer));
}

// The game draws its effects over the small copy too. There is no depth buffer
// there, so a far one covers a near one, although both ask for the test.
void draw_effects(int)
{
    draw_list_states_set(0);
    texture_stage_state_set_cached(0, D3DTSS_COLORARG2, D3DTA_CURRENT);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAARG2, D3DTA_CURRENT);
    render_state_set_cached(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached(D3DRS_ZWRITEENABLE, 1);
    transform_set(D3DTS_VIEW, &matrix_base);
    transform_set(D3DTS_PROJECTION, &matrix_base);
    draw_box(40, 30, 140, 130, 0.25F, red);
    draw_box(90, 80, 200, 170, 0.5F, 0xff0000ff);
}

// Take the small copy, draw over it, and show it.
void show_drawn_over(DrawFunction effects)
{
    screen_flags = 0;
    screen_captures_queue();
    buffer_pass_on = 1;
    buffer_pass_queue();
    DrawItem item;
    item.argument = 0;
    item.function = effects;
    item.key.order = 0;
    draw_queue_add(DRAW_GROUP_BUFFER, &item, DRAW_LAST);
    draw_queue_run(DRAW_GROUP_FRAME);
    draw_queue_reset();
    buffer_pass_on = 0;
    quad_states_begin();
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    draw_corners(0, 0, 720, 480,
                 {OPAQUE_WHITE, OPAQUE_WHITE, OPAQUE_WHITE, OPAQUE_WHITE},
                 screen_buffers[1].texture);
}

// The game draws the trail of an effect there too, which has no indices.
void draw_trail(int)
{
    draw_list_states_set(0);
    transform_set(D3DTS_VIEW, &matrix_base);
    transform_set(D3DTS_PROJECTION, &matrix_base);
    auto trail = [](float left, float top, float right, float bottom,
                    float depth, D3DCOLOR color) {
        EffectVertex corners[4]{};
        for (int i = 0; i < 4; ++i) {
            corners[i].x = ((i & 1 ? right : left) - 0.25F) / 128 - 1;
            corners[i].y = 1 - ((i & 2 ? bottom : top) - 0.25F) / 128;
            corners[i].z = depth;
            corners[i].color = color;
        }
        VertexDraw draw{};
        draw.count = 2;
        draw.vertices = corners;
        draw.matrix = &matrix_base;
        draw.blend_mode = BLEND_MODE_ALPHA;
        draw.combiner = COMBINER_TEXTURE;
        draw.depth_test = 1;
        draw.blend_op = BLEND_OP_ADD;
        vertex_strip_draw(&draw);
    };
    trail(40, 30, 140, 130, 0.25F, red);
    trail(90, 80, 200, 170, 0.5F, 0xff0000ff);
    // A trail that has just begun has no triangle yet.
    EffectVertex start[2]{};
    VertexDraw empty{};
    empty.vertices = start;
    empty.matrix = &matrix_base;
    empty.blend_mode = BLEND_MODE_ALPHA;
    empty.combiner = COMBINER_TEXTURE;
    empty.blend_op = BLEND_OP_ADD;
    vertex_strip_draw(&empty);
    // Nor does a line behind the camera show.
    auto *line = point_set_add(2);
    assert(line);
    for (int i = 0; i < 2; ++i) {
        line->points[i] = {};
        line->points[i].x = float(i);
        line->points[i].z = -1;
        line->points[i].color = OPAQUE_WHITE;
    }
    line->blend_mode = BLEND_MODE_ADD_ALPHA;
    line->width = 2;
    line->depth_test = 1;
    line->kind = POINT_SET_STRIPS;
    point_set_draw(line);
}

bool effects_in_copy()
{
    bool right = true;
    const std::pair<const char *, DrawFunction> kinds[]{
        {"Effects in the copy", DRAW_CALLBACK(draw_effects)},
        {"Trails in the copy", DRAW_CALLBACK(draw_trail)}};
    for (const auto &[name, effects] : kinds) {
        begin(name, green);
        draw_scene();
        show_drawn_over(effects);
        right &= picture_untranslated().empty();
        const auto full = scene();
        const Plane small(256, 256, [&](float x, float y) {
            if (x > 90 && x < 200 && y > 80 && y < 170) {
                return std::array{0.F, 0.F, 255.F};
            }
            if (x > 40 && x < 140 && y > 30 && y < 130) {
                return std::array{255.F, 0.F, 0.F};
            }
            return full.at(x * 720 / 256, y * 480 / 256);
        });
        right &= matches(name, end(), {720, 480, [&](float x, float y) {
                                           return small.at(x * 256 / 720,
                                                           y * 256 / 480);
                                       }});
    }
    return right;
}

// A mesh that the port adds joins the copy as well. Without a copy to join, it
// goes nowhere, and the screen has none of it.
void add_box(int)
{
    std::vector<ngb::frame::Vertex> corners;
    for (int i = 0; i < 4; ++i) {
        const float x = i & 1 ? 140 : 40, y = i & 2 ? 130 : 30;
        corners.push_back({(x - 0.25F) / 128 - 1,
                           1 - (y - 0.25F) / 128,
                           0.25F,
                           0,
                           0,
                           {0, 0, 1, 1}});
    }
    ngb::frame::State state;
    state.view_projection = std::to_array(matrix_base.m);
    picture_addition(state,
                     std::make_shared<const ngb::frame::MeshData>(
                         corners, std::vector<uint32_t>{0, 1, 2, 2, 1, 3}));
}

bool addition_in_copy()
{
    begin("addition", red);
    show_drawn_over(DRAW_CALLBACK(add_box));
    const Plane small(256, 256, [](float x, float y) {
        const bool box = x > 40 && x < 140 && y > 30 && y < 130;
        return box ? std::array{0.F, 0.F, 255.F} : std::array{255.F, 0.F, 0.F};
    });
    bool right = matches("Mesh of the port's in the copy", end(),
                         {720, 480, [&](float x, float y) {
                              return small.at(x * 256 / 720, y * 256 / 480);
                          }});
    begin("addition without a copy", red);
    draw_into(screen_buffers[1].texture, [] { add_box(0); });
    return right &
           shows("Mesh of the port's without a copy", end(), {255, 0, 0});
}

// A strip that no copy takes is named, on the screen and in a texture that has
// no copy of it.
bool strips_without_copy()
{
    begin("no copy", red);
    draw_list_states_set(0);
    auto box = [] { draw_box(40, 30, 140, 130, 0.25F, green); };
    box();
    draw_into(screen_buffers[1].texture, [&] {
        box();
        box();
    });
    const bool named = picture_untranslated() ==
                       std::map<std::string_view, unsigned>{
                           {"strip on the screen outside of its queue", 1},
                           {"strip into a texture without a copy to join", 2}};
    return shows("Strips without a copy", end(), {255, 0, 0}) && named;
}

// An effect over the small copy can show another copy of the screen, or the one
// that it is drawn over, as the trail of a thrown star does.
void draw_reader(D3DTexture *shown)
{
    draw_list_states_set(0);
    texture_stage_state_set_cached(0, D3DTSS_COLORARG2, D3DTA_CURRENT);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAARG2, D3DTA_CURRENT);
    transform_set(D3DTS_VIEW, &matrix_base);
    transform_set(D3DTS_PROJECTION, &matrix_base);
    draw_box(40, 30, 140, 130, 0.25F, OPAQUE_WHITE, shown);
}

void draw_other_reader(int)
{
    draw_reader(screen_buffers[0].texture);
}

void draw_own_reader(int)
{
    draw_list_states_set(0);
    transform_set(D3DTS_VIEW, &matrix_base);
    transform_set(D3DTS_PROJECTION, &matrix_base);
    draw_box(128, 0, 256, 256, 0.25F, 0xff0000ff);
    draw_reader(screen_buffers[1].texture);
}

// Two parts of a trail, each masked by the alpha of the copy that they are
// drawn into. The first lowers what the second reads.
void draw_masked_trail(int)
{
    draw_list_states_set(0);
    transform_set(D3DTS_VIEW, &matrix_base);
    transform_set(D3DTS_PROJECTION, &matrix_base);
    for (const D3DCOLOR color : {0x800000ffU, 0xff00ff00U}) {
        EffectVertex corners[4]{};
        for (int i = 0; i < 4; ++i) {
            corners[i].x = ((i & 1 ? 140 : 40) - 0.25F) / 128 - 1;
            corners[i].y = 1 - ((i & 2 ? 130 : 30) - 0.25F) / 128;
            corners[i].z = 0.25F;
            corners[i].color = color;
            corners[i].u1 = 0.3F;
            corners[i].v1 = 0.3F;
        }
        VertexDraw draw{};
        draw.count = 2;
        draw.vertices = corners;
        draw.matrix = &matrix_base;
        draw.alpha_texture = screen_buffers[1].texture;
        draw.blend_mode = BLEND_MODE_ALPHA;
        draw.combiner = COMBINER_TEXTURE;
        draw.depth_test = 1;
        draw.blend_op = BLEND_OP_ADD;
        vertex_strip_draw(&draw);
    }
}

bool masked_trail_in_copy()
{
    begin("masked trail", red);
    show_drawn_over(DRAW_CALLBACK(draw_masked_trail));
    // Red, green, blue and alpha of the copy, from 0 to 1.
    std::array<float, 4> held{1, 0, 0, 1};
    auto cover = [](std::array<float, 4> under, std::array<float, 4> over) {
        for (int i = 0; i < 4; ++i) {
            under[i] = over[i] * over[3] + under[i] * (1 - over[3]);
        }
        return under;
    };
    held = cover(held, {0, 0, 1, 128.F / 255 * held[3]});
    held = cover(held, {0, 1, 0, held[3]});
    auto in_copy = [](std::array<float, 3> trail, std::array<float, 3> rest) {
        return Plane(256, 256, [=](float x, float y) {
            return x > 40 && x < 140 && y > 30 && y < 130 ? trail : rest;
        });
    };
    const auto colors =
        in_copy({held[0] * 255, held[1] * 255, held[2] * 255}, {255, 0, 0});
    const float alpha_held = held[3] * 255;
    const auto alphas =
        in_copy({alpha_held, alpha_held, alpha_held}, {255, 255, 255});
    const bool right = picture_untranslated().empty();
    // The copy lies over the red screen by its alpha.
    return right & matches("Trail masked by its own copy", end(),
                           {720, 480, [&](float x, float y) {
                                x *= 256.F / 720, y *= 256.F / 480;
                                auto shown = colors.at(x, y);
                                const float alpha = alphas.at(x, y)[0] / 255;
                                for (auto &part : shown) {
                                    part *= alpha;
                                }
                                shown[0] += 255 * (1 - alpha);
                                return shown;
                            }});
}

bool readers_in_copy()
{
    begin("readers", 0xff0000ff);
    screen_overlay_capture_draw();
    screen_overlay.captured = 0;
    quad_states_begin();
    draw_corners(0, 0, 720, 480, {red, red, red, red});
    show_drawn_over(DRAW_CALLBACK(draw_other_reader));
    const Plane small(256, 256, [](float x, float y) {
        const bool effect = x > 40 && x < 140 && y > 30 && y < 130;
        return effect ? std::array{0.F, 0.F, 255.F}
                      : std::array{255.F, 0.F, 0.F};
    });
    bool right = matches("Effect that shows another copy", end(),
                         {720, 480, [&](float x, float y) {
                              return small.at(x * 256 / 720, y * 256 / 480);
                          }});
    begin("own reader", red);
    show_drawn_over(DRAW_CALLBACK(draw_own_reader));
    // The box shows the whole copy, whose right half was blue before it.
    const Plane own(256, 256, [](float x, float y) {
        const bool effect = x > 40 && x < 140 && y > 30 && y < 130;
        return x > (effect ? 90 : 128) ? std::array{0.F, 0.F, 255.F}
                                       : std::array{255.F, 0.F, 0.F};
    });
    right &= picture_untranslated().empty();
    return right & matches("Effect that shows its own copy", end(),
                           {720, 480, [&](float x, float y) {
                                return own.at(x * 256 / 720, y * 256 / 480);
                            }});
}

// The glow over what is bright. The game adds a color to a small copy of the
// picture, keeps what comes out above one half, blurs that down and then
// across, and adds the blur to the picture at twice another color.
//
// The weights of the blur reach the chip only in the first frame. In a later
// one the game's record of states has them already and sends none, although the
// pixel shader has put back a quarter for each.
bool glow(const char *name, const Vector &offset, const Vector &tint,
          bool weighed)
{
    begin(name, green);
    draw_scene();
    screen_shade_set(&tint, &offset, nullptr, nullptr, nullptr);
    screen_shade_step(&screen_shade);
    draw_queue_run(DRAW_GROUP_FRAME);
    draw_queue_reset();
    const auto frame = end();

    float added[4]{offset.x, offset.y, offset.z, offset.w};
    float twice[4]{tint.x, tint.y, tint.z, 1};
    const unsigned shifts[]{16, 8, 0};
    const auto full = scene();
    const Plane bright(256, 256, [&](float x, float y) {
        auto color = full.at(x * 720 / 256, y * 480 / 256);
        for (unsigned n = 0; n < 3; ++n) {
            const float sum = color[n] / 255 + std::round(added[n] * 255) / 255;
            color[n] = 255 * (2 * std::min<float>(sum, 1) - 1);
        }
        return color;
    });
    auto blur = [&](const Plane &from, unsigned across, unsigned down,
                    const TextureTap *taps) {
        return Plane(
            from.width / across, from.height / down, [&](float x, float y) {
                std::array<float, 3> pairs[2]{};
                for (unsigned i = 0; i < 4; ++i) {
                    const auto color = from.at((x + taps[i].x) * float(across),
                                               (y + taps[i].y) * float(down));
                    const float amount = std::abs(taps[i].weight);
                    const float weights[4]{amount, amount, amount, amount};
                    const auto weight = std::copysign(
                        share(weighed ? color_pack_unit(weights) : 0x40, 0),
                        weighed ? taps[i].weight : 1);
                    for (unsigned n = 0; n < 3; ++n) {
                        pairs[i / 2][n] += weight * color[n];
                    }
                }
                for (unsigned n = 0; n < 3; ++n) {
                    pairs[0][n] = std::clamp(pairs[0][n], 0.F, 255.F) +
                                  std::clamp(pairs[1][n], 0.F, 255.F);
                }
                return pairs[0];
            });
    };
    const auto down = blur(bright, 1, 2, screen_filter_taps_down);
    const auto both = blur(down, 2, 1, screen_filter_taps_across);
    const auto factor = color_pack_unit_up(twice);
    return matches(name, frame,
                   {720, 480, [&](float x, float y) {
                        auto color = full.at(x, y);
                        const auto more = both.at(x * 128 / 720, y * 128 / 480);
                        for (unsigned n = 0; n < 3; ++n) {
                            color[n] += std::min<float>(
                                255, 2 * share(factor, shifts[n]) * more[n]);
                        }
                        return color;
                    }});
}

bool glows_drawn()
{
    screen_filter_shaders_create();
    screen_shade_create(&screen_shade);
    movie_playing = MOVIE_NONE;
    bool right = glow("Glow of what is bright", {0, 0, 0, 0},
                      {0.5F, 0.5F, 0.5F, 0}, true);
    right &= glow("Colored glow", {0.25F, 0.4F, 0.1F, 0}, {0.7F, 0.2F, 0.4F, 0},
                  false);
    // The game's own weights are positive and small. Of these, one pair falls
    // below nothing and the other goes above one, and the shader cuts each
    // before it adds the two.
    const float other[]{-0.5F, 0.25F, 1, 0.5F};
    std::array<float, 4> own{};
    for (unsigned i = 0; i < own.size(); ++i) {
        own[i] = std::exchange(screen_filter_taps_down[i].weight, other[i]);
    }
    right &= glow("Glow of other weights", {0.25F, 0.25F, 0.25F, 0},
                  {0.5F, 0.5F, 0.5F, 0}, true);
    for (unsigned i = 0; i < own.size(); ++i) {
        screen_filter_taps_down[i].weight = own[i];
    }
    for (auto *texture : screen_shade.textures) {
        assert(!D3DResource_Release(texture));
    }
    return right;
}

// The game copies each frame, with its trail in it, and lays the copy over the
// next one, a little larger. Every turn has another color under the scene. The
// screen has an alpha of its own, which the trail lowers. The copy takes it
// along, and it makes the next trail weaker.
bool trail_drawn()
{
    const ScreenOverlayParams params{
        SCREEN_OVERLAY_PARAMS_BLEND_VERSION, 1, EASE_LINE, 160, 0,
        SCREEN_OVERLAY_BLEND_SOURCE_ALPHA};
    screen_flags = 0;
    screen_overlay.zoom_x = 1.25F;
    screen_overlay.zoom_y = 1.125F;
    screen_overlay.zoom_point_x = 180;
    screen_overlay.zoom_point_y = 360;
    screen_overlay_start(SCREEN_OVERLAY_PLACE_ZOOMED_POINT, &params);
    std::vector<ngb::frame::Frame> frames;
    std::optional<Plane> copy;
    float copied_alpha = 1;
    bool right = true;
    // A chain of whole pictures would end long before the last turn.
    for (int turn = 0; turn < 40; ++turn) {
        begin("trail", turn % 2 ? red : black);
        draw_corners(float(turn * 17), 90, float(turn * 17 + 60), 400,
                     {green, green, green, green});
        const bool laid = screen_overlay.captured;
        const float amount =
            laid ? copied_alpha * float(screen_overlay.drawn_alpha) / 255 : 0;
        assert(laid == (turn > 0));
        screen_overlay_queue();
        screen_captures_queue();
        draw_queue_run(DRAW_GROUP_FRAME);
        draw_queue_reset();
        frames.push_back(end());

        const Plane drawn(720, 480, [&](float x, float y) {
            std::array color{turn % 2 ? 255.F : 0.F, 0.F, 0.F};
            if (x > float(turn * 17) && x < float(turn * 17 + 60) && y > 90 &&
                y < 400) {
                color = {0, 255, 0};
            }
            if (laid) {
                // The zoom leaves its point where it is.
                const auto &by = screen_overlay;
                const float u = 0.25F + (x / 720 - 0.25F) / by.drawn_zoom_x;
                const float v = 0.75F + (y / 480 - 0.75F) / by.drawn_zoom_y;
                const auto over = copy->at(u * 512, v * 512);
                for (unsigned n = 0; n < 3; ++n) {
                    color[n] = std::lerp(color[n], over[n], amount);
                }
            }
            return color;
        });
        copy.emplace(512, 512, [&](float x, float y) {
            return drawn.at(x * 720 / 512, y * 480 / 512);
        });
        copied_alpha = std::lerp(1.F, amount, amount);
        if (turn == 3 || turn == 4 || turn == 39) {
            right &= matches("Trail", frames, drawn);
        }
        assert(frames.back().nesting() <= 2);
    }
    // Nobody can say what the trail was before the first frame that a renderer
    // has. It leaves the trail out.
    right &= matches("Trail without a frame before it", frames[3],
                     {720, 480, [](float x, float y) {
                          const bool bar =
                              x > 51 && x < 111 && y > 90 && y < 400;
                          return bar ? std::array{0.F, 255.F, 0.F}
                                     : std::array{255.F, 0.F, 0.F};
                      }});
    assert(screen_overlay_reset());
    return right;
}

// The scene of each turn below: a green bar that moves across a screen that is
// black and red by turns.
void draw_bar(const char *name, int turn)
{
    begin(name, turn % 2 ? red : black);
    draw_corners(float(turn * 11), 90, float(turn * 11 + 60), 400,
                 {green, green, green, green});
}

std::array<float, 3> bar(int turn, float x, float y)
{
    if (x > float(turn * 11) && x < float(turn * 11 + 60) && y > 90 &&
        y < 400) {
        return {0, 255, 0};
    }
    return {turn % 2 ? 255.F : 0.F, 0, 0};
}

// The end of play holds the last picture. Each turn lays the held one over the
// screen in a color, first added and then blended, and holds what that gives, a
// little larger. Black comes over it in the end.
bool freeze_drawn()
{
    screen_freeze_start();
    std::vector<ngb::frame::Frame> frames;
    std::optional<Plane> held;
    bool right = true;
    for (int turn = 0; turn < 24; ++turn) {
        draw_bar("freeze", turn);
        const float time = screen_freeze_time;
        const auto tint = screen_freeze_tint;
        const float across = screen_freeze_inset_u;
        const float down = screen_freeze_inset_v;
        // The last turn comes long after the one before it.
        screen_freeze_advance(1, turn == 22 ? 100 : 0);
        frames.push_back(end());

        const Plane drawn(720, 480, [&](float x, float y) {
            auto color = bar(turn, x, y);
            if (time == 0) {
                return color;
            }
            // The held texture repeats, so opposite edges mix.
            const auto over = held->wrapped(x * 512 / 720, y * 512 / 480);
            const unsigned shifts[]{16, 8, 0};
            for (unsigned n = 0; n < 3; ++n) {
                const float laid = over[n] * share(tint, shifts[n]);
                color[n] = time < 5
                               ? std::min<float>(color[n] + laid, 255)
                               : std::lerp(color[n], laid, share(tint, 24));
                if (time > 60) {
                    color[n] *= 1 - std::floor(255 * (time - 60) / 120) / 255;
                }
            }
            return color;
        });
        held.emplace(512, 512, [&](float x, float y) {
            return drawn.at(across + x * (720 - 2 * across) / 512,
                            down + y * (480 - 2 * down) / 512);
        });
        if (turn == 1 || turn == 4 || turn == 5 || turn == 12 || turn == 23) {
            right &= matches("Held picture", frames, drawn);
        }
    }
    screen_freeze_steps = SCREEN_CLOCK_STOPPED;
    screen_freeze_time = 0;
    screen_flags = 0;
    return right;
}

// The spin holds one picture, turns and grows it, and adds a small copy of the
// screen of the turn before.
bool spin_drawn()
{
    screen_spin_start();
    std::vector<ngb::frame::Frame> frames;
    std::optional<Plane> held, trail;
    bool right = true;
    for (int turn = 0; turn < 24; ++turn) {
        draw_bar("spin", turn);
        const float time = screen_spin_time;
        const float angle = time > 10 ? angle_radians(screen_spin_angle) : 0;
        // The corners of the held picture. The chip cuts a position to
        // sixteenths of a pixel, and the SDK adds half of one before that.
        std::array<std::array<float, 2>, 4> corners;
        for (int i = 0; i < 4; ++i) {
            const float grown = 1 + time * 0.02F;
            const float x = float(i & 1 ? 360 : -360) * grown;
            const float y = float(i & 2 ? 240 : -240) * grown;
            const float c = std::cos(angle), s = std::sin(angle);
            corners[i] = {std::trunc((x * c - y * s + 360) * 16 + 0.5F) / 16,
                          std::trunc((x * s + y * c + 240) * 16 + 0.5F) / 16};
        }
        screen_spin_queue();
        draw_queue_run(DRAW_GROUP_FRAME);
        draw_queue_reset();
        frames.push_back(end());

        const Plane drawn(720, 480, [&](float x, float y) {
            auto color = bar(turn, x, y);
            if (turn == 0) {
                return color;
            }
            // Two triangles meet on the line from the second corner to the
            // third.
            const auto [ax, ay] = corners[1];
            const auto [bx, by] = corners[2];
            const bool first = (bx - ax) * (y - ay) - (by - ay) * (x - ax) > 0;
            const auto [ox, oy] = corners[first ? 0 : 3];
            const float area = (ax - ox) * (by - oy) - (bx - ox) * (ay - oy);
            // The share of the second corner, and of the third.
            const float a =
                ((x - ox) * (by - oy) - (bx - ox) * (y - oy)) / area;
            const float b =
                ((ax - ox) * (y - oy) - (x - ox) * (ay - oy)) / area;
            color =
                held->at((first ? a : 1 - b) * 512, (first ? b : 1 - a) * 512);
            if (time != 0) {
                const auto more = trail->at(x * 256 / 720, y * 256 / 480);
                const float level = time / 60;
                const float grey[4]{level, level, level, 1};
                for (unsigned n = 0; n < 3; ++n) {
                    color[n] = std::min<float>(
                        255, color[n] +
                                 more[n] * share(color_pack_unit_up(grey), 0));
                }
            }
            return color;
        });
        auto copy = [&](unsigned side) {
            return Plane(side, side, [&](float x, float y) {
                return drawn.at(x * 720 / float(side), y * 480 / float(side));
            });
        };
        if (turn == 0) {
            held.emplace(copy(512));
        } else {
            trail.emplace(copy(256));
        }
        if (turn == 1 || turn == 2 || turn == 8 || turn == 23) {
            right &= matches("Spin", frames, drawn);
        }
    }
    // A renderer that did not draw the first turn has no picture to turn. This
    // one is opaque, and would hide the screen.
    right &= matches("Spin without a frame before it", frames[1],
                     {720, 480, [](float x, float y) { return bar(1, x, y); }});
    assert(screen_spin_angle);
    screen_spin_ticks = SCREEN_CLOCK_STOPPED;
    screen_flags = 0;
    return right;
}

// Under water the game copies the screen and draws the copy over it in squares.
// The corners between them go up and down.
bool waves_drawn()
{
    screen_grid_underwater = 2;
    screen_grid_start();
    screen_grid_time = 24;
    begin("wave", red);
    draw_scene();
    screen_grid_queue();
    draw_queue_run(DRAW_GROUP_FRAME);
    draw_queue_reset();
    const auto frame = end();
    screen_grid_stop();
    screen_grid_underwater = 0;

    const auto full = scene();
    const Plane copy(512, 512, [&](float x, float y) {
        return full.at(x * 720 / 512, y * 480 / 512);
    });
    // The line that a row of corners is on. A corner has a whole pixel.
    auto line = [](int row, int column) {
        const float rest = float(row * 60);
        if (row == 0 || row == 8) {
            return row ? rest - 1 : rest;
        }
        const int angle = 24 * (ANGLE_TURN / 64) + column * ANGLE_QUARTER_TURN;
        return rest + float(int(std::sin(angle_radians(angle)) * 2.2F));
    };
    return matches("Waves under water", frame,
                   {720, 480, [&](float x, float y) {
                        const auto under = full.at(x, y);
                        if (x > 719 || y > 479) {
                            return under; // no square reaches the last pixel
                        }
                        const int column = std::min<int>(int(x) / 60, 11);
                        const float width = column == 11 ? 59 : 60;
                        const float u = (x - float(column * 60)) / width;
                        for (int row = 0; row < 8; ++row) {
                            const float a = line(row, column),
                                        b = line(row, column + 1);
                            const float c = line(row + 1, column);
                            const float d = line(row + 1, column + 1);
                            // Two triangles meet on the line from b to c.
                            float v = (y - std::lerp(a, b, u)) / (c - a);
                            if (u + v > 1) {
                                v = 1 - (std::lerp(c, d, u) - y) / (d - b);
                            }
                            if (v >= 0 && v < 1) {
                                return copy.at((float(column) + u) * 512 / 12,
                                               (float(row) + v) * 512 / 8);
                            }
                        }
                        return under;
                    }});
}

void copy_shown()
{
    screen_flags = SCREEN_DISSOLVING;
    screen_dissolve.capture = 1;
    screen_captures_queue();
    dissolve(1);
}

// Leave the queue with a copy of a red picture that comes after many copies.
bool chain_of_copies()
{
    run("start", red);
    bool right = true;
    for (int turn = 0; turn < 40; ++turn) {
        copy_shown();
        const auto frame = run("chain", green);
        if (turn == 10) {
            right = shows("Tenth copy of a copy", frame, {255, 0, 0});
        }
    }
    run("after the chain", red);
    copy_shown();
    return right & shows("Copy after a chain of copies", run("again", green),
                         {255, 0, 0});
}
} // namespace

void screen_buffers_release()
{
    screen_flags = 0;
    for (auto &buffer : screen_buffers) {
        D3DResource_Release(buffer.texture);
        buffer.texture = nullptr;
    }
    D3DResource_Release(screen_render_target);
    D3DResource_Release(screen_depth_buffer);
}

D3DTexture *halves_copied()
{
    screen_buffers_create();
    draw_queue_reset();
    begin_device_frame();
    show_halves();
    copy_shown();
    run("halves", black);
    return screen_buffers[0].texture;
}

// The game copies the picture that it last showed and lays the copy over what
// it draws next. The copy keeps its color whatever goes to the screen later.
bool frozen_pictures_drawn()
{
    screen_buffers_create();
    draw_queue_reset();
    begin_device_frame();
    show_halves();
    auto halves = [](const char *name, const ngb::frame::Frame &frame,
                     const Rgb &left, const Rgb &right) {
        const auto pixels = frame_pixels(frame, NGB_SHADER_DIRECTORY);
        unsigned wrong = 0;
        for (unsigned y = 0; y < 480; ++y) {
            for (unsigned x = 0; x < 720; ++x) {
                // The copy has 512 columns, so the edge is not sharp.
                if (x > 356 && x < 364) {
                    continue;
                }
                const auto *p = &pixels[(y * 720 + x) * 4];
                const auto &color = x < 360 ? left : right;
                wrong += std::abs(p[0] - color[0]) > 1 ||
                         std::abs(p[1] - color[1]) > 1 ||
                         std::abs(p[2] - color[2]) > 1;
            }
        }
        std::printf("%s, %u pixels differ\n", name, wrong);
        std::fflush(stdout);
        return !wrong;
    };

    // This turn copies it, and then covers its own screen with blue.
    screen_flags = SCREEN_DISSOLVING | SCREEN_TINTED;
    screen_dissolve.capture = 1;
    tint(0, SCREEN_TINT_KEPT, 255);
    screen_tints[0].red = screen_tints[0].green = 0;
    screen_tints[0].blue = 255;
    screen_captures_queue();
    screen_tints_queue();
    dissolve(0.5F);
    bool right = halves("Copy of the shown picture over blue",
                        run("copied", green), {127, 0, 128}, {0, 127, 128});
    assert(!screen_dissolve.capture);
    screen_tint_stop(0);
    screen_tints[0].steps_left = 0;

    // The copy stays for the turns after that.
    for (const char *name : {"Copy in the next turn", "Copy a turn later"}) {
        dissolve(1);
        const auto frame = run(name, black);
        right &= halves(name, frame, {255, 0, 0}, {0, 255, 0});
        right &= halves(name, frame, {255, 0, 0}, {0, 255, 0});
    }

    // The states of an earlier draw that moves its image across the vertices,
    // or takes it from a reflection, stay set. The vertices here are on the
    // screen already and skip both.
    for (const auto &[name, state, value] :
         {std::tuple{"Copy after a moved image", D3DTSS_TEXTURETRANSFORMFLAGS,
                     unsigned(D3DTTFF_COUNT2)},
          {"Copy after a reflection", D3DTSS_TEXCOORDINDEX,
           unsigned(D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR)}}) {
        dissolve(1);
        begin("left states", black);
        texture_stage_state_set_cached_inline(0, state, value);
        draw_queue_run(DRAW_GROUP_FRAME);
        draw_queue_reset();
        texture_stage_state_set_cached_inline(0, state, 0);
        right &= halves(name, end(), {255, 0, 0}, {0, 255, 0});
    }

    // Another target of the same size, with a depth buffer of its own as a
    // mirror has, is not the game's screen texture.
    auto *color = texture_create(512, 512, D3DFMT_A8R8G8B8);
    auto *depth = image_surface_create(512, 512, D3DFMT_LIN_D24S8);
    begin("mirror", black);
    auto *level = D3DTexture_GetSurfaceLevel2(color, 0);
    D3DDevice_SetRenderTarget(level, depth);
    D3DDevice_Clear(0, nullptr, D3DCLEAR_TARGET, green, 1, 0);
    D3DDevice_SetRenderTarget(screen_render_target, screen_depth_buffer);
    D3DResource_Release(level);
    end();
    assert(!D3DResource_Release(color) && !D3DResource_Release(depth));
    dissolve(1);
    right &= halves("Copy after a mirror's clear", run("kept", black),
                    {255, 0, 0}, {0, 255, 0});

    // A load cover can ask for a clear to a color instead.
    screen_flags = SCREEN_CAPTURED;
    screen_clear_pending = 1;
    screen_clear_color = {{64, 128, 192, 255}};
    screen_captures_queue();
    dissolve(1);
    right &= shows("Cleared copy", run("cleared", black), {64, 128, 192});
    assert(!screen_clear_pending);

    // A copy of the picture under way replaces what was there before. It lies
    // in a corner of the texture, over a clear.
    screen_flags = SCREEN_CAPTURING_SMALL;
    screen_captures_queue();
    const auto taken = run("under way", red);
    dissolve(1);
    const std::array frames{taken, run("taken", green)};
    right &= matches("Copy of the turn before", frames,
                     {720, 480, [](float x, float y) {
                          // Half a texel of the large texture is mixed.
                          const float across = 256.5F - x * 512 / 720;
                          const float down = 256.5F - y * 512 / 480;
                          return std::array{255 * std::clamp(across, 0.F, 1.F) *
                                                std::clamp(down, 0.F, 1.F),
                                            0.F, 0.F};
                      }});
    // A clear after such a copy, in the same turn, replaces it.
    screen_flags = SCREEN_CAPTURING_SMALL;
    screen_captures_queue();
    begin("clear over a copy", red);
    draw_queue_run(DRAW_GROUP_FRAME);
    draw_queue_reset();
    auto *copied = D3DTexture_GetSurfaceLevel2(screen_buffers[0].texture, 0);
    D3DDevice_SetRenderTarget(copied, nullptr);
    D3DDevice_Clear(0, nullptr, D3DCLEAR_TARGET, green, 1, 0);
    D3DDevice_SetRenderTarget(screen_render_target, screen_depth_buffer);
    D3DResource_Release(copied);
    dissolve(1);
    draw_queue_run(DRAW_GROUP_FRAME);
    draw_queue_reset();
    right &= shows("Clear over a copy", end(), {0, 255, 0});

    // After a turn without a picture nobody knows what the copy has.
    screen_flags = SCREEN_DISSOLVING;
    screen_dissolve.capture = 1;
    screen_captures_queue();
    run("copied again", black);
    begin_device_frame();
    dissolve(1);
    right &= shows("Copy from before a gap", run("gap", green), {0, 255, 0});

    right &= picture_so_far();
    right &= texture_at_the_buffer();
    right &= copy_after_two_stages();
    right &= effects_in_copy();
    right &= strips_without_copy();
    right &= readers_in_copy();
    right &= masked_trail_in_copy();
    right &= addition_in_copy();
    right &= copy_lost();
    right &= glows_drawn();
    right &= trail_drawn();
    right &= freeze_drawn();
    right &= spin_drawn();
    right &= waves_drawn();

    // Each of these pictures holds a copy of the one before. The chain ends
    // without a stop, and a copy of a picture outside it shows again.
    right &= chain_of_copies();

    screen_buffers_release();
    return right;
}
