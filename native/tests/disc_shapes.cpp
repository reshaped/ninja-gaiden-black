// Draw the vertices that the game brings without indices, as lines, strips and
// sprites, over a known picture and compare the pixels. All of it is synthetic
// and no disc is read. The game's own functions draw everything, and each
// expected color comes from the states that they set. A banner in the wind is
// here as well, whose vertices only the game's own program moves.
#include "disc_picture.h"
#include "graphics_memory.h"
#include "camera/view.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/matrix_stack.h"
#include "model/file.h"
#include "model_bindings.h"
#include "object/drift.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/mesh_pass.h"
#include "render/mirror.h"
#include "render/point_set.h"
#include "render/point_sprite.h"
#include "render/quad.h"
#include "render/shader.h"
#include "render/state_cache.h"
#include "render/vertex.h"
#include "render/vertex_draw.h"
#include "render/xpr.h"
#include "screen/buffer.h"
#include "screen/screen.h"
#include "stage/piece/wave.h"
#include "system/task.h"
#include "d3d8/device.h"
#include "d3d8/state.h"
#include <d3d8.h>
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <numeric>
#include <string>
#include <utility>

extern Drift *drifts;
extern Mirror mirrors[MIRRORS];
extern DriftVertex *drift_vertices;
struct DriftDraw {
    D3DTexture *texture;
    int drawn;
};
void drifts_draw(DriftDraw *draw);
void spark_quads_draw(D3DTexture *texture, unsigned count, void *vertices);
extern unsigned int yasiki_99_declaration[], yasiki_99_program[];
void wave_shader_set(Wave *wave);
// Leaves the game a copy of a picture with a red and a green half.
D3DTexture *halves_copied();
void screen_buffers_release();

namespace
{
constexpr unsigned width = 720, height = 480;
constexpr float depth = 10;
constexpr D3DCOLOR red = 0xffff0000;
using Rgb = std::array<float, 3>;

// Put the camera at the origin and turn it along z.
void look()
{
    matrix_stack_reset();
    camera_reset();
    camera_projection_update();
    transform_set(D3DTS_VIEW, &camera_matrices.view);
    transform_set(D3DTS_PROJECTION, &camera_matrices.projection);
}

// How many weights the last model of a picture brings.
unsigned weights;

// Begin a picture as each frame of the game begins, and draw such a model.
void begin(const char *name)
{
    picture_frame(name, red);
    render_state_set_cached(D3DRS_VERTEXBLEND, weights);
}

// Where a point of the target lies in the world this far from the camera. D3D
// counts from the center of the first pixel.
Vector world(float x, float y, float z = depth)
{
    const auto &lens = camera_matrices.projection;
    return {(2 * x / width - 1) * z / lens._11,
            (1 - 2 * y / height) * z / lens._22, z, 1};
}

// The color of what an alpha adds to the red.
Rgb added(const Rgb &color, float alpha)
{
    return {std::fmin(255, 255 + color[0] * alpha), color[1] * alpha,
            color[2] * alpha};
}

// Whether each pixel of the picture is the one that color(x, y) names, give or
// take the rounding of two colors and their product.
template <class Color> bool shows(const char *name, Color color)
{
    const auto pixels = frame_pixels(picture_take(), NGB_SHADER_DIRECTORY);
    unsigned wrong = 0, lit = 0, expected = 0;
    std::string first;
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width; ++x) {
            const auto *p = &pixels[(size_t(y) * width + x) * 4];
            const Rgb want = color(x, y);
            lit += p[0] != 255 || p[1] || p[2];
            expected += want[0] <= 254 || want[1] >= 1 || want[2] >= 1;
            bool same = true;
            for (unsigned n = 0; n < want.size(); ++n) {
                same &= std::fabs(float(p[n]) - want[n]) <= 1.5F;
            }
            if (!same && !wrong++) {
                char text[96];
                std::snprintf(text, sizeof text,
                              ", first %u %u is %u %u %u for %.0f %.0f %.0f", x,
                              y, p[0], p[1], p[2], want[0], want[1], want[2]);
                first = text;
            }
        }
    }
    std::printf("%s, %u pixels differ, %u lit for %u%s\n", name, wrong, lit,
                expected, first.c_str());
    std::fflush(stdout);
    return !wrong && lit && expected;
}

PointSetPoint point(const Vector &at, D3DCOLOR color)
{
    return {at.x, at.y, at.z, color};
}

// Draw a strip of a model through all of these vertices.
template <class Vertex, size_t count>
void draw_model(const std::array<Vertex, count> &vertices)
{
    auto *buffer = D3DDevice_CreateVertexBuffer2(sizeof vertices);
    std::memcpy(ngb::graphics_data(buffer, buffer->Data, sizeof vertices),
                vertices.data(), sizeof vertices);
    D3DDevice_SetStreamSource(0, buffer, sizeof vertices[0]);
    std::array<uint16_t, count> strip;
    std::iota(strip.begin(), strip.end(), uint16_t(0));
    picture_strip(DRAW_GROUP_FRAME, strip);
    D3DDevice_SetStreamSource(0, nullptr, 0);
    assert(!D3DResource_Release(buffer));
}

// A wall of the clear's color fills these pixels, as a strip of a model does.
void draw_wall(Area box, float z)
{
    const float left = box.left - 0.75F, right = box.right - 0.75F;
    const float top = box.top - 0.75F, bottom = box.bottom - 0.75F;
    const std::array corners{point(world(left, top, z), red),
                             point(world(right, top, z), red),
                             point(world(left, bottom, z), red),
                             point(world(right, bottom, z), red)};
    for (const auto state :
         {D3DRS_ALPHABLENDENABLE, D3DRS_LIGHTING, D3DRS_FOGENABLE}) {
        render_state_set_cached(state, 0);
    }
    texture_set_cached(0, nullptr);
    texture_stage_state_set_cached(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    texture_stage_state_set_cached(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    render_state_set_cached(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached(D3DRS_ZWRITEENABLE, 1);
    render_state_set_cached(D3DRS_CULLMODE, D3DCULL_NONE);
    vertex_shader_set_cached(D3DFVF_XYZ | D3DFVF_DIFFUSE);
    draw_model(corners);
}

PointSet line(std::array<PointSetPoint, 2> &ends, float width)
{
    PointSet set{};
    set.points = ends.data();
    set.width = width;
    set.depth_test = 1;
    set.kind = POINT_SET_STRIPS;
    set.strip_length = set.point_count = 2;
    set.blend_mode = BLEND_MODE_ADD_ALPHA;
    return set;
}

constexpr D3DCOLOR glow = 0x8000c864; // 200 of green and 100 of blue, by half
const Rgb glowing = added({0, 200, 100}, 128 / 255.F);
const Rgb plain{255, 0, 0};

// A line of one color from one place of the target to another.
template <class Color>
bool lined(const char *name, const Vector &from, const Vector &to, float width,
           Color color, bool smooth = false)
{
    std::array ends{point(from, glow), point(to, glow)};
    const auto set = line(ends, width);
    begin(name);
    render_state_set_cached(D3DRS_EDGEANTIALIAS, smooth);
    // What the last model left. A line has no side to turn away.
    render_state_set_cached(D3DRS_CULLMODE, D3DCULL_CW);
    point_set_draw(&set);
    const bool whole = picture_untranslated().empty();
    return shows(name, color) && whole;
}
} // namespace

namespace
{
constexpr unsigned image_size = 16;

// The color image has a pattern in each channel, and is opaque on the right.
D3DCOLOR image_texel(unsigned x, unsigned y)
{
    return D3DCOLOR_ARGB(15 + 16 * x, x * y, 17 * y, 255 - 17 * x);
}

// Only the alpha of the mask counts.
D3DCOLOR mask_texel(unsigned, unsigned y)
{
    return D3DCOLOR_ARGB(255 - 16 * y, 0, 90, 0);
}

// Both in a file of their own, as a model brings them. The chip interleaves
// the bits of the column and the row.
struct ImageFile {
    static constexpr unsigned texels = image_size * image_size;
    Pack pack{};
    unsigned sections[2]{offsetof(ImageFile, meshes), offsetof(ImageFile, xpr)};
    unsigned info = 0;
    Pack meshes{};
    XPR_HEADER xpr{XPR_MAGIC, sizeof(ImageFile) - offsetof(ImageFile, xpr),
                   offsetof(ImageFile, images) - offsetof(ImageFile, xpr)};
    unsigned block[9]{XPR_BLOCK_MARK, 28, 0, 2};
    unsigned headers[2][5]{
        {D3DCOMMON_TYPE_TEXTURE | 1, 0, 0, 0x04410629, 0},
        {D3DCOMMON_TYPE_TEXTURE | 1, sizeof images[0], 0, 0x04410629, 0}};
    unsigned end[3]{~0U};
    D3DCOLOR images[2][texels];

    ImageFile()
    {
        pack.count = 2;
        pack.offsets = offsetof(ImageFile, sections);
        pack.second_table = offsetof(ImageFile, info);
        meshes.offsets = meshes.second_table = sizeof meshes;
        for (unsigned y = 0; y < image_size; ++y) {
            for (unsigned x = 0; x < image_size; ++x) {
                unsigned at = 0;
                for (unsigned bit = 0; bit < 4; ++bit) {
                    at |= (x >> bit & 1) << 2 * bit | (y >> bit & 1)
                                                          << (2 * bit + 1);
                }
                images[0][at] = image_texel(x, y);
                images[1][at] = mask_texel(x, y);
            }
        }
        ngb::bind_model(file(), sizeof *this);
    }
    ~ImageFile()
    {
        for (unsigned stage = 0; stage < D3DTSS_MAXSTAGES; ++stage) {
            texture_set_cached(stage, nullptr);
        }
        ngb::release_model(file());
        ngb::model_bytes_replaced(this, sizeof *this);
    }
    ModelFile *file()
    {
        return reinterpret_cast<ModelFile *>(this);
    }
    D3DTexture *texture(unsigned index)
    {
        return reinterpret_cast<D3DTexture *>(headers[index]);
    }
};

using Texel = std::array<float, 4>; // red, green, blue and alpha, to 1

Texel channels(D3DCOLOR color)
{
    return {(color >> 16 & 255) / 255.F, (color >> 8 & 255) / 255.F,
            (color & 255) / 255.F, (color >> 24) / 255.F};
}

constexpr D3DCOLOR tone = 0xc0a0e0ff;

// A strip of two triangles whose texels lie on the pixels from here on. It is
// twice as wide as the image.
constexpr Area cloth{100, 60, 100 + 2 * image_size, 60 + image_size};

std::array<EffectVertex, 4> cloth_vertices(float z = depth)
{
    std::array<EffectVertex, 4> corners{};
    for (unsigned i = 0; i < corners.size(); ++i) {
        const bool right = i & 1, low = i & 2;
        const auto at = world(right ? cloth.right - 0.5F : cloth.left - 0.5F,
                              low ? cloth.bottom - 0.5F : cloth.top - 0.5F, z);
        auto &v = corners[i];
        v.x = at.x;
        v.y = at.y;
        v.z = at.z;
        v.color = tone;
        v.u = v.u1 = right ? 2 : 0;
        v.v = v.v1 = low;
    }
    return corners;
}

VertexDraw cloth_draw(std::array<EffectVertex, 4> &corners)
{
    VertexDraw draw{};
    draw.vertices = corners.data();
    draw.count = 2;
    draw.matrix = &matrix_base;
    draw.blend_mode = BLEND_MODE_ADD_ALPHA;
    draw.combiner = COMBINER_TEXTURE;
    draw.blend_op = BLEND_OP_ADD;
    draw.depth_test = 1;
    return draw;
}

// What the two stages of vertex_strip_draw make of a pixel, with the first
// image scaled so many times. The first image is mirrored in its right half,
// and the second goes on with its last column.
Texel cloth_color(unsigned x, unsigned y, const VertexDraw &draw, float times)
{
    const unsigned across = x - cloth.left, down = y - cloth.top;
    const unsigned from =
        across < image_size ? across : 2 * image_size - 1 - across;
    auto color = channels(tone);
    if (draw.texture) {
        const auto texel = channels(image_texel(from, down));
        for (unsigned n = 0; n < color.size(); ++n) {
            color[n] = std::fmin(1, color[n] * texel[n] * times);
        }
    }
    if (draw.alpha_texture) {
        color[3] *= channels(mask_texel(0, down))[3];
    }
    return color;
}

template <class Blend>
bool strip(const char *name, VertexDraw draw, float times, Blend blend)
{
    begin(name);
    vertex_strip_draw(&draw);
    return shows(name, [&](unsigned x, unsigned y) {
        const bool covered = x >= cloth.left && x < cloth.right &&
                             y >= cloth.top && y < cloth.bottom;
        return covered ? blend(cloth_color(x, y, draw, times)) : plain;
    });
}

// Two spark perimeters in one submission. The second lies behind the first,
// so their sum also checks that the first left the depth buffer alone.
bool sparks(D3DTexture *texture, bool overlap)
{
    struct Corner {
        float x, y, z;
        D3DCOLOR color;
        float u, v;
    };
    std::array<Corner, 8> vertices;
    constexpr D3DCOLOR tint = 0x60a0e0ff;
    constexpr unsigned top = 60;
    const unsigned left[] = {100, overlap ? 100U : 140U};
    for (unsigned i = 0; i < vertices.size(); ++i) {
        const unsigned which = i / 4;
        const float u = i % 4 < 2 ? 1 : 0;
        const float v = i % 4 == 0 || i % 4 == 3 ? 1 : 0;
        const auto p = world(left[which] + u * image_size - 0.5F,
                             top + v * image_size - 0.5F, depth + which);
        vertices[i] = {p.x, p.y, p.z, tint, u, v};
    }
    const auto *name = overlap ? "Overlapping sparks" : "Separated sparks";
    begin(name);
    render_state_set_cached(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    render_state_set_cached(D3DRS_ALPHATESTENABLE, 0);
    spark_quads_draw(texture, 2, vertices.data());
    return shows(name, [&](unsigned x, unsigned y) {
        for (const auto edge : left) {
            if (x - edge < image_size && y - top < image_size) {
                const auto c = channels(tint);
                const auto t = channels(image_texel(x - edge, y - top));
                return added({0, 255 * c[1] * t[1], 255 * c[2] * t[2]},
                             (overlap ? 2 : 1) * c[3] * t[3]);
            }
        }
        return plain;
    });
}

// Whether the picture goes without the strip and says why, if it says so.
bool left_out(const char *name, VertexDraw draw, const char *why)
{
    begin(name);
    vertex_strip_draw(&draw);
    const auto lost = picture_untranslated();
    const bool empty = picture_take().draws().empty();
    if (!why) {
        return empty && lost.empty();
    }
    std::printf("%s, left out for %s\n", name,
                lost.empty() ? "nothing"
                             : std::string(lost.begin()->first).c_str());
    return empty && lost.size() == 1 && lost.count(why);
}
} // namespace

bool strips_drawn()
{
    look();
    ImageFile file;
    // The game sets these once, before its first frame.
    for (unsigned stage = 0; stage < D3DTSS_MAXSTAGES; ++stage) {
        texture_stage_state_set_cached(stage, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
        texture_stage_state_set_cached(stage, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
        texture_stage_state_set_cached(stage, D3DTSS_MIPFILTER, D3DTEXF_POINT);
        texture_stage_state_set_cached(stage, D3DTSS_MIPMAPLODBIAS, 0);
    }
    auto corners = cloth_vertices();
    auto draw = cloth_draw(corners);
    auto add = [](const Texel &c) {
        return added({c[0] * 255, c[1] * 255, c[2] * 255}, c[3]);
    };
    bool right = strip("Strip of a color", draw, 1, add);
    draw.texture = file.texture(0);
    right &= sparks(draw.texture, false);
    right &= sparks(draw.texture, true);
    right &= strip("Strip with an image", draw, 1, add);
    draw.alpha_texture = file.texture(1);
    right &= strip("Strip with a mask", draw, 1, add);
    // What bends the screen leaves the first stage at the nearest texel. Move
    // both images by a quarter of one. Only the mask then mixes its rows.
    auto moved = corners;
    for (auto &v : moved) {
        for (auto *at : {&v.u, &v.v, &v.v1}) {
            *at += 0.25F / image_size;
        }
    }
    auto nearest = draw;
    nearest.vertices = moved.data();
    begin("Strip at the nearest texel");
    for (const auto state : {D3DTSS_MINFILTER, D3DTSS_MAGFILTER}) {
        texture_stage_state_set_cached(0, state, D3DTEXF_POINT);
    }
    vertex_strip_draw(&nearest);
    right &= shows("Strip at the nearest texel", [&](unsigned x, unsigned y) {
        if (x < cloth.left || x >= cloth.right || y < cloth.top ||
            y >= cloth.bottom) {
            return plain;
        }
        auto bare = draw;
        bare.alpha_texture = nullptr;
        auto color = cloth_color(x, y, bare, 1);
        const unsigned row = y - cloth.top;
        const auto alpha = [](unsigned from) {
            return channels(mask_texel(0, (std::min)(from, image_size - 1)))[3];
        };
        color[3] *= 0.75F * alpha(row) + 0.25F * alpha(row + 1);
        return add(color);
    });
    for (const auto state : {D3DTSS_MINFILTER, D3DTSS_MAGFILTER}) {
        texture_stage_state_set_cached(0, state, D3DTEXF_LINEAR);
    }
    draw.combiner = COMBINER_TEXTURE_2X;
    right &= strip("Strip twice as bright", draw, 2, add);
    draw.combiner = COMBINER_TEXTURE_4X;
    right &= strip("Strip four times as bright", draw, 4, add);
    draw.combiner = COMBINER_TEXTURE;
    draw.blend_op = BLEND_OP_REVERSE_SUBTRACT;
    right &= strip("Strip that darkens", draw, 1, [](const Texel &c) {
        return Rgb{255 - 255 * c[0] * c[3], 0, 0};
    });
    draw.blend_op = BLEND_OP_ADD;
    draw.blend_mode = BLEND_MODE_ALPHA;
    right &= strip("Strip that covers", draw, 1, [](const Texel &c) {
        return Rgb{255 * (c[0] * c[3] + 1 - c[3]), 255 * c[1] * c[3],
                   255 * c[2] * c[3]};
    });

    // The last model asked for two matrices. The strip gives both the same.
    weights = 1;
    draw.blend_mode = BLEND_MODE_ADD_ALPHA;
    right &= strip("Strip after a model with weights", draw, 1, add);
    __declspec(align(16)) Matrix other = matrix_base;
    other.m[12] = 1;
    draw.matrix = &other;
    right &= left_out("Strip between two matrices", draw, "vertex blend");
    weights = 0;
    draw.matrix = &matrix_base;

    // The mark of a mirror's plane leaves a test that every alpha passes.
    begin("Strip that takes every alpha");
    render_state_set_cached(D3DRS_ALPHAREF, 255);
    render_state_set_cached(D3DRS_ALPHAFUNC, D3DCMP_ALWAYS);
    vertex_strip_draw(&draw);
    right &= shows("Strip that takes every alpha", [&](unsigned x, unsigned y) {
        const bool covered = x >= cloth.left && x < cloth.right &&
                             y >= cloth.top && y < cloth.bottom;
        return covered ? add(cloth_color(x, y, draw, 1)) : plain;
    });
    render_state_set_cached(D3DRS_ALPHAFUNC, D3DCMP_GREATER);

    // A pixel shader of the last draw would replace the combiners.
    begin("Strip under a pixel shader");
    bump_pixel_shader_create();
    pixel_shader_set_cached(bump_pixel_shader);
    vertex_strip_draw(&draw);
    pixel_shader_set_cached(nullptr);
    right &= picture_untranslated().count("pixel shader") == 1 &&
             picture_take().draws().empty();

    // No picture has what this buffer of the screen holds.
    auto *kept = std::exchange(screen_buffers[1].texture, file.texture(0));
    right &= left_out("Strip of the screen", draw,
                      "image of the screen in the world");
    screen_buffers[1].texture = kept;
    alignas(16) D3DTexture own{};
    own.Common = D3DCOMMON_TYPE_TEXTURE | 1;
    draw.texture = &own;
    right &= left_out("Strip with an image of its own", draw,
                      "image that no file has");
    draw.texture = file.texture(0);
    // A beam that has only begun to turn has two vertices.
    draw.count = 0;
    right &= left_out("Strip without a triangle", draw, nullptr);
    draw.count = 2;

    // A blade's trail shows the copy itself. The first half of this one is red
    // and the second is green.
    auto *const copy = halves_copied();
    look();
    auto screened = draw;
    screened.texture = copy;
    screened.blend_mode = BLEND_MODE_ALPHA;
    begin("Strip of the screen's copy");
    vertex_strip_draw(&screened);
    right &= shows("Strip of the screen's copy", [&](unsigned x, unsigned y) {
        if (x < cloth.left || x >= cloth.right || y < cloth.top ||
            y >= cloth.bottom) {
            return plain;
        }
        const unsigned across = x - cloth.left;
        const bool green = across >= image_size / 2 && across < 24;
        const auto color = channels(tone);
        const float alpha =
            color[3] * channels(mask_texel(0, y - cloth.top))[3];
        return Rgb{255 * (1 - alpha + (green ? 0 : color[0] * alpha)),
                   green ? 255 * color[1] * alpha : 0, 0};
    });
    // Or it takes only the copy's alpha. That is one everywhere, as it is where
    // the second stage has no image, so ask the draw as well.
    screened.texture = file.texture(0);
    screened.alpha_texture = copy;
    screened.blend_mode = BLEND_MODE_ADD_ALPHA;
    begin("Strip with the copy on its second stage");
    vertex_strip_draw(&screened);
    const auto masked = picture_take();
    right &= masked.draws().size() == 1 &&
             masked.draws()[0].state.layer_snapshots[0] &&
             !masked.draws()[0].state.snapshot;
    begin("Strip masked by the copy");
    vertex_strip_draw(&screened);
    auto bare = draw;
    bare.alpha_texture = nullptr;
    right &= shows("Strip masked by the copy", [&](unsigned x, unsigned y) {
        const bool covered = x >= cloth.left && x < cloth.right &&
                             y >= cloth.top && y < cloth.bottom;
        return covered ? add(cloth_color(x, y, bare, 1)) : plain;
    });
    texture_set_cached(0, nullptr);
    texture_set_cached(1, nullptr);
    screen_buffers_release();

    // It is hidden by what is nearer and hides nothing itself.
    begin("Strip between two walls");
    draw_wall({0, 0, 108, height}, 9);
    vertex_strip_draw(&draw);
    draw_wall({124, 0, width, height}, 11);
    right &= shows("Strip between two walls", [&](unsigned x, unsigned y) {
        const bool seen =
            x >= 108 && x < 124 && y >= cloth.top && y < cloth.bottom;
        return seen ? add(cloth_color(x, y, draw, 1)) : plain;
    });

    // It leaves its second stage on, which multiplies the alpha by an image
    // that is gone. The chip then passes on the alpha of the corners.
    begin("Quad without an image beside a strip");
    vertex_strip_draw(&draw);
    const auto *second = D3D__TextureState[1];
    assert(second[D3DTSS_COLOROP] == D3DTOP_SELECTARG1 &&
           second[D3DTSS_ALPHAOP] == D3DTOP_MODULATE &&
           second[D3DTSS_ALPHAARG1] == D3DTA_CURRENT &&
           second[D3DTSS_ALPHAARG2] == D3DTA_TEXTURE &&
           !D3D__pDevice->textures[0] && !D3D__pDevice->textures[1]);
    vertex_shader_set_cached(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    blend_mode_set(BLEND_MODE_ADD_ALPHA);
    constexpr Area sheet{300, 200, 420, 260};
    constexpr float left = sheet.left - 0.5F, top = sheet.top - 0.5F,
                    side = sheet.right - 0.5F, bottom = sheet.bottom - 0.5F;
    const ScreenColorVertex quad[] = {{{left, top, 0, 1}, tone},
                                      {{side, top, 0, 1}, tone},
                                      {{left, bottom, 0, 1}, tone},
                                      {{side, bottom, 0, 1}, tone}};
    D3DDevice_DrawVerticesUP(D3DPT_TRIANGLESTRIP, 4, quad, sizeof *quad);
    auto inside = [](const Area &box, unsigned x, unsigned y) {
        return x >= box.left && x < box.right && y >= box.top && y < box.bottom;
    };
    right &= shows(
        "Quad without an image beside a strip", [&](unsigned x, unsigned y) {
            return inside(sheet, x, y)   ? add(channels(tone))
                   : inside(cloth, x, y) ? add(cloth_color(x, y, draw, 1))
                                         : plain;
        });
    blend_mode_set(BLEND_MODE_ALPHA);
    render_state_set_cached(D3DRS_ALPHABLENDENABLE, 0);
    return right;
}

namespace
{
// The point of this place on the target that is so far from the eye.
Vector distant(float x, float y, float away)
{
    const auto at = world(x, y, 1);
    const float z = away / std::hypot(at.x, at.y, 1.0F);
    return world(x, y, z);
}

EffectVertex sprite(const Vector &at, D3DCOLOR color)
{
    EffectVertex v{};
    v.x = at.x;
    v.y = at.y;
    v.z = at.z;
    v.color = color;
    return v;
}

// The pixels of a square around a place that has half the width on each side.
bool within(unsigned x, unsigned y, float middle_x, float middle_y, float half)
{
    return std::fabs(x - middle_x) < half && std::fabs(y - middle_y) < half;
}
} // namespace

bool sprites_drawn()
{
    look();
    ImageFile file;
    // What the first stage has does not reach a sprite.
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(POINT_SPRITE_STAGE, D3DTSS_ADDRESSU,
                                   D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(POINT_SPRITE_STAGE, D3DTSS_ADDRESSV,
                                   D3DTADDRESS_CLAMP);
    render_state_set_cached(D3DRS_POINTSIZE_MIN, float_bits(1));
    render_state_set_cached(D3DRS_POINTSIZE_MAX, float_bits(64));
    // vertex_point_sprites_draw gives a point a quarter of this scale, and 20
    // for the square of the distance. Direct3D multiplies by the height.
    const float scale = height * 0.25F * (0.8F / camera.view_angle);
    const float whole = scale / (image_size * std::sqrt(20.0F));
    std::array<EffectVertex, 3> points{
        sprite(distant(107.5F, 67.5F, whole), tone),
        sprite(distant(599.5F, 399.5F, 2 * whole), tone),
        // Behind the camera.
        sprite(distant(359.5F, 239.5F, -whole), tone)};
    VertexDraw draw{};
    draw.vertices = points.data();
    draw.count = int(points.size());
    draw.texture = file.texture(0);
    draw.matrix = &matrix_base;
    draw.blend_mode = BLEND_MODE_ADD_ALPHA;
    draw.combiner = COMBINER_TEXTURE;
    draw.blend_op = BLEND_OP_ADD;
    draw.depth_test = 1;
    auto add = [](const Texel &c) {
        return added({c[0] * 255, c[1] * 255, c[2] * 255}, c[3]);
    };
    // The near one shows the image texel by texel. Its place is far from the
    // middle, where the distance from the eye is more than the depth.
    draw.count = 1;
    auto image = [&](unsigned x, unsigned y) {
        if (!within(x, y, 107.5F, 67.5F, image_size / 2)) {
            return plain;
        }
        auto color = channels(tone);
        const auto texel = channels(image_texel(x - 100, y - 60));
        for (unsigned n = 0; n < color.size(); ++n) {
            color[n] *= texel[n];
        }
        return add(color);
    };
    begin("Sprite of the world");
    vertex_point_sprites_draw(&draw);
    bool right = shows("Sprite of the world", image);
    // The matrix of the draw brings the same sprite there from elsewhere.
    __declspec(align(16)) Matrix there = matrix_base;
    there.m[12] = 1;
    there.m[13] = -2;
    auto elsewhere = points[0];
    elsewhere.x -= there.m[12];
    elsewhere.y -= there.m[13];
    auto carried = draw;
    carried.vertices = &elsewhere;
    carried.matrix = &there;
    begin("Sprite with a matrix");
    vertex_point_sprites_draw(&carried);
    right &= shows("Sprite with a matrix", image);

    draw.count = int(points.size());
    draw.texture = nullptr;
    auto pair = [&](unsigned x, unsigned y) {
        const bool hit = within(x, y, 107.5F, 67.5F, image_size / 2) ||
                         within(x, y, 599.5F, 399.5F, image_size / 4);
        return hit ? add(channels(tone)) : plain;
    };
    begin("Near and far sprite");
    vertex_point_sprites_draw(&draw);
    right &= shows("Near and far sprite", pair);

    // No sprite is wider than the greatest size.
    render_state_set_cached(D3DRS_POINTSIZE_MAX, float_bits(12));
    begin("Sprite of the greatest size");
    vertex_point_sprites_draw(&draw);
    right &= shows("Sprite of the greatest size", [&](unsigned x, unsigned y) {
        const bool hit = within(x, y, 107.5F, 67.5F, 6) ||
                         within(x, y, 599.5F, 399.5F, image_size / 4);
        return hit ? add(channels(tone)) : plain;
    });
    render_state_set_cached(D3DRS_POINTSIZE_MAX, float_bits(64));

    // A wall hides one of two sprites.
    const float near = distant(599.5F, 399.5F, 2 * whole).z;
    begin("Sprite behind a wall");
    draw_wall({400, 0, width, height}, near * 0.9F);
    vertex_point_sprites_draw(&draw);
    right &= shows("Sprite behind a wall", [&](unsigned x, unsigned y) {
        return within(x, y, 107.5F, 67.5F, image_size / 2) ? add(channels(tone))
                                                           : plain;
    });

    // The drifts have 6 for each of the three factors, and never less than
    // three pixels. The color is theirs alone and the image gives the alpha.
    std::array<Drift, DRIFTS> table{};
    std::array<DriftVertex, DRIFTS> vertices{};
    for (auto &drift : table) {
        drift.life = -1;
    }
    auto drift = [&](unsigned i, const Vector &at) {
        table[i].position[0] = at.x;
        table[i].position[1] = at.y;
        table[i].position[2] = at.z;
        table[i].alpha = 1;
        table[i].life = table[i].move_life = 10;
        table[i].color = 0x40c0ff;
    };
    constexpr float close = 0.5F, away = 9.9F;
    const float angle = camera.view_angle;
    camera.view_angle = angle / 1.5F;
    drift(3, distant(99.5F, 99.5F, close));
    drift(7, distant(300, 200, away));
    drifts = table.data();
    drift_vertices = vertices.data();
    DriftDraw motes{file.texture(1), 0};
    begin("Drifts");
    const auto task = std::exchange(task_current, DRAW_TASK);
    drifts_draw(&motes);
    task_current = task;
    drifts = nullptr;
    drift_vertices = nullptr;
    auto drift_size = [&](float d) {
        return height * 0.062F / camera.view_angle /
               std::sqrt(6 + 6 * d + 6 * d * d);
    };
    // The near one is larger than its image. Its first row takes nothing from
    // the last, as it would with the first stage's sampler.
    assert(drift_size(close) > 18 && drift_size(away) < 3);
    const float half = drift_size(close) / 2;
    right &= shows("Drifts", [&](unsigned x, unsigned y) {
        const bool tiny = within(x, y, 300, 200, 1.5F);
        if (!tiny && !within(x, y, 99.5F, 99.5F, half)) {
            return plain;
        }
        // The mask fades by a sixteenth from row to row.
        const float down = tiny ? (float(y) - 200) / 3 + 0.5F
                                : (y - 99.5F) / (2 * half) + 0.5F;
        const float row =
            std::clamp(down * image_size - 0.5F, 0.0F, image_size - 1.0F);
        return added({0x40, 0xc0, 0xff}, (255 - 16 * row) / 255);
    });
    camera.view_angle = angle;

    // point_sprites_begin drops an alpha below 8.
    const auto at = distant(107.5F, 67.5F, 1), by = distant(207.5F, 67.5F, 1);
    point_buffers_create();
    auto *put = reinterpret_cast<PointSpriteVertex *>(point_buffer_next());
    put[0] = {at.x, at.y, at.z, 0x0700ffff};
    put[1] = {by.x, by.y, by.z, 0x0800ffff};
    begin("Sprites that are almost clear");
    point_sprites_begin(0);
    point_sprites_draw(nullptr, nullptr, 2, 10.0F / height, 1, 0, 0,
                       BLEND_MODE_ALPHA);
    point_sprites_end(0);
    right &=
        shows("Sprites that are almost clear", [&](unsigned x, unsigned y) {
            return within(x, y, 207.5F, 67.5F, 5) ? Rgb{247, 8, 8} : plain;
        });
    // Its function stays. material_states_set takes only the reference back to
    // 0, which every alpha reaches.
    begin("Sprites after a model");
    point_sprites_begin(0);
    point_sprites_end(0);
    render_state_set_cached(D3DRS_ALPHAREF, 0);
    vertex_point_sprites_draw(&draw);
    right &= shows("Sprites after a model", pair);
    return right;
}

namespace
{
struct BannerVertex { // as yasiki_99_declaration has it
    float x, y, z, nx, ny, nz, u, v;
};
struct PlainVertex {
    float x, y, z;
    D3DCOLOR color, specular;
    float u, v;
};
constexpr unsigned banner_columns = 24;
using Banner = std::array<BannerVertex, size_t(banner_columns) * 2>;

// The powers that wave_shader_set gives the program for a sine and a cosine. It
// counts an angle in turns, from half a turn back to half a turn on.
double turns(double angle)
{
    const double part = angle / TURN_RADIANS + 0.5;
    return part - std::floor(part) - 0.5;
}
double sine_of(double angle)
{
    const double t = turns(angle), s = t * t;
    return t * (6.27451 + s * (-40.993465 + s * (76.96732 - s * 53.542484)));
}
double cosine_of(double angle)
{
    const double t = turns(angle), s = t * t;
    return 1 + s * (-19.555555 + s * (60.444443 - s * 56.88889));
}

// One band of the wave at a place along its axis, and how it changes there.
struct Sway {
    double height, slope;
};
Sway sway(const Wave &wave, const WaveBand &band, double at)
{
    double size[3], sine[3], change[3];
    for (unsigned i = 0; i < 3; ++i) {
        size[i] = band.over_rate[i] / wave.rate;
        const double turn =
            band.unscaled[i] * at + double(band.by_phase[i]) * wave.phase;
        sine[i] = size[i] * sine_of(turn);
        change[i] = size[i] * band.unscaled[i] * cosine_of(turn);
    }
    const double rest = 1 - size[1] - sine[1];
    return {sine[0] * rest + sine[2],
            change[0] * rest - sine[0] * change[1] + change[2]};
}

// The lights of the banner. The program reads three with a direction and two
// with a place.
constexpr D3DCOLOR ambience = 0xff101820;
D3DLIGHT8 banner_light(unsigned i)
{
    D3DLIGHT8 light{};
    light.Diffuse = {i == 0 ? 0.6F : 0.1F, i == 1 ? 0.5F : 0.05F,
                     i == 2 ? 0.7F : -0.15F, 1};
    if (i < 3) {
        light.Type = D3DLIGHT_DIRECTIONAL;
        light.Direction = {0.3F * float(i) - 0.3F, 0.2F, -0.8F};
    } else {
        light.Type = D3DLIGHT_POINT;
        light.Diffuse = {i == 3 ? 6.0F : 0, i == 4 ? 9.0F : 0, 0, 1};
        light.Position = {i == 3 ? -2.0F : 2, 1, 7};
        light.Range = 100;
        light.Attenuation[0] = 1;
    }
    return light;
}

// The banner hangs before the camera, so that the wind moves it away.
Matrix banner_place()
{
    Matrix place{};
    place._11 = place._23 = place._32 = place._44 = 1;
    place._43 = depth;
    return place;
}

// What yasiki_99_program makes of a vertex, worked out from its instructions.
PlainVertex banner_vertex(const BannerVertex &from, const Wave &wave)
{
    const auto along = sway(wave, wave.bands[0], from.x);
    const auto across = sway(wave, wave.bands[1], from.z);
    // It hangs from the edge where x is 0.
    const double sum = along.height + across.height;
    const std::array<double, 3> at{from.x, from.z, depth + from.x * sum};
    std::array<double, 3> down{sum + from.x * along.slope,
                               from.x * across.slope, -1};
    auto dot = [](const auto &a, const auto &b) {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    };
    const double length = std::sqrt(dot(down, down));
    for (auto &part : down) {
        part /= length;
    }
    const auto ambient = channels(ambience);
    std::array<double, 3> sent{ambient[0], ambient[1], ambient[2]};
    for (unsigned i = 0; i < 5; ++i) {
        const auto light = banner_light(i);
        const auto &d = light.Direction;
        const auto &p = light.Position;
        std::array<double, 3> ray{d.x, d.y, d.z};
        double share = 1;
        if (light.Type == D3DLIGHT_POINT) {
            ray = {p.x - at[0], p.y - at[1], p.z - at[2]};
            const double square = dot(ray, ray);
            share = 1 / (square * std::sqrt(square));
        }
        share *= std::fmax(0, dot(ray, down));
        sent[0] += share * light.Diffuse.r;
        sent[1] += share * light.Diffuse.g;
        sent[2] += share * light.Diffuse.b;
    }
    auto byte = [](double part) {
        return unsigned(std::lround(255 * std::clamp(part, 0.0, 1.0)));
    };
    const auto color =
        D3DCOLOR_ARGB(255, byte(sent[0]), byte(sent[1]), byte(sent[2]));
    return {float(at[0]), float(at[1]), float(at[2]), color,
            color,        from.u,       from.v};
}

// What the material of a banner and the pass of its mesh set.
void banner_states(D3DTexture *image)
{
    render_state_set_cached(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached(D3DRS_ZWRITEENABLE, 0);
    render_state_set_cached(D3DRS_CULLMODE, D3DCULL_NONE);
    render_state_set_cached(D3DRS_ALPHABLENDENABLE, 1);
    render_state_set_cached(D3DRS_ALPHATESTENABLE, 0);
    blend_mode_set(BLEND_MODE_ALPHA);
    texture_set_cached(0, image);
    texture_stage_combiner_set(0, COMBINER_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
}
} // namespace

// A banner in the wind. The program moves and lights each vertex itself.
bool banners_drawn()
{
    look();
    ImageFile file;
    Wave wave{};
    wave.bands[0] = {{0.05F, 0.3F, 0.08F}, {0.4F, 0.7F, 1}, {1.7F, 0.9F, 3}};
    wave.bands[1] = {{0.06F, 0.2F, 0.04F}, {1, 0.3F, 0.6F}, {2.1F, 1.3F, 4}};
    wave.rate = 0.5F;
    wave.phase = 11;
    Banner banner{};
    std::array<PlainVertex, std::tuple_size_v<Banner>> moved{};
    for (unsigned i = 0; i < banner.size(); ++i) {
        const unsigned column = i / 2;
        const auto at =
            world(60.3F + 25 * float(column), i & 1 ? 390.3F : 90.3F);
        banner[i] = {
            at.x, 0, at.y, 0, 1, 0, 0.25F * float(column), i & 1 ? 1.5F : 0};
        moved[i] = banner_vertex(banner[i], wave);
    }

    auto by_hand = [&](bool shiny) {
        begin("banner by hand");
        transform_set(D3DTS_WORLD, &matrix_base);
        banner_states(file.texture(0));
        render_state_set_cached(D3DRS_LIGHTING, 0);
        render_state_set_cached(D3DRS_FOGENABLE, 0);
        render_state_set_cached(D3DRS_SPECULARENABLE, shiny);
        vertex_shader_set_cached(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_SPECULAR |
                                 D3DFVF_TEX1);
        draw_model(moved);
        render_state_set_cached(D3DRS_SPECULARENABLE, 0);
        return frame_pixels(picture_take(), NGB_SHADER_DIRECTORY);
    };

    auto *pair =
        shader_pair_acquire(yasiki_99_declaration, yasiki_99_program, nullptr);
    assert(pair && pair->vertex_shader);
    for (unsigned i = 0; i < 8; ++i) {
        const auto light = banner_light(i);
        D3DDevice_SetLight(i, &light);
        D3DDevice_LightEnable(i, i < 5);
    }
    const auto place = banner_place();
    auto draw = [&](const char *name, auto change) {
        begin(name);
        transform_set(D3DTS_WORLD, &place);
        banner_states(file.texture(0));
        render_state_set_cached(D3DRS_LIGHTING, 1);
        render_state_set_cached(D3DRS_AMBIENT, ambience);
        // The program gives the fog no distance.
        render_state_set_cached(D3DRS_FOGENABLE, 1);
        render_state_set_cached(D3DRS_FOGTABLEMODE, D3DFOG_LINEAR);
        render_state_set_cached(D3DRS_FOGSTART, 0);
        render_state_set_cached(D3DRS_FOGEND, float_bits(12));
        change();
        wave_shader_set(&wave);
        vertex_shader_set_cached(pair->vertex_shader);
        draw_model(banner);
        vertex_shader_set_cached(0);
        render_state_set_cached(D3DRS_FOGENABLE, 0);
        render_state_set_cached(D3DRS_LIGHTING, 0);
    };
    bool right = true;
    for (const bool shiny : {false, true}) {
        const auto *name = shiny ? "Banner that shines" : "Banner";
        const auto pixels = by_hand(shiny);
        draw(name,
             [&] { render_state_set_cached(D3DRS_SPECULARENABLE, shiny); });
        render_state_set_cached(D3DRS_SPECULARENABLE, 0);
        right &= shows(name, [&](unsigned x, unsigned y) {
            const auto *p = &pixels[(size_t(y) * width + x) * 4];
            return Rgb{float(p[0]), float(p[1]), float(p[2])};
        });
    }
    auto lost = [&](const char *why, auto change) {
        draw(why, change);
        const auto names = picture_untranslated();
        const bool named = picture_take().draws().empty() &&
                           names.size() == 1 && names.count(why);
        std::printf("Banner left out for %s, %s\n", why, named ? "yes" : "no");
        return named;
    };
    right &= lost("second image of a vertex program", [&] {
        texture_set_cached(1, file.texture(1));
        texture_stage_combiner_set(1, COMBINER_TEXTURE);
    });
    texture_set_cached(1, nullptr);
    MirrorTarget target{};
    target.color_texture = file.texture(0);
    assert(!mirrors[0].used);
    mirrors[0].used = 1;
    mirrors[0].mirror_target = &target;
    right &= lost("image of a mirror", [] {});
    target.color_texture = file.texture(1);
    draw("Banner with an unused mirror",
         [&] { texture_set_cached(3, target.color_texture); });
    right &=
        picture_untranslated().empty() && picture_take().draws().size() == 1;
    texture_set_cached(3, nullptr);
    mirrors[0] = {};
    for (unsigned i = 0; i < 8; ++i) {
        D3DDevice_LightEnable(i, 0);
    }
    transform_set(D3DTS_WORLD, &matrix_base);
    shader_pair_release(pair);
    return right;
}

// A line of the menus, over the red. The width comes as the depth of the first
// corner, and quad_queue_line moves both ends by half a pixel.
template <class Color>
static bool menu_line(const char *name, const Vector &from, const Vector &to,
                      const std::array<D3DCOLOR, 2> &colors, Color color)
{
    QuadVertex corners[4]{};
    corners[0].x = from.x - 0.5F;
    corners[0].y = from.y - 0.5F;
    corners[0].z = from.z;
    corners[1].x = to.x - 0.5F;
    corners[1].y = to.y - 0.5F;
    corners[0].color = colors[0];
    corners[1].color = colors[1];
    QuadHeader header{};
    QuadDraw quad{corners, &header};
    begin(name);
    quad_states_begin();
    quad_line_draw(&quad);
    quad_states_end();
    const bool whole = picture_untranslated().empty();
    return shows(name, color) && whole;
}

static bool menu_lines()
{
    auto over = [](float alpha) { // 200 of green and 100 of blue
        return Rgb{255 * (1 - alpha), 200 * alpha, 100 * alpha};
    };
    constexpr D3DCOLOR clear = 0x0000c864, half = 0x8000c864;
    const float share = 128 / 255.F;
    // Both edges of a rule one pixel wide run through the centers of pixels.
    // Metal then takes the upper row. Which row an Xbox takes is not known.
    bool right =
        menu_line("Rule that fades", {100, 336, 1, 1}, {300, 336, 0, 1},
                  {half, clear}, [&](unsigned x, unsigned y) {
                      const bool hit = x >= 100 && x < 300 && y == 335;
                      const float on = (300 - (x + 0.5F)) / 200;
                      return hit ? over(share * on) : plain;
                  });
    right &=
        menu_line("Upright line of a menu", {200, 60, 2, 1}, {200, 260, 0, 1},
                  {half, half}, [&](unsigned x, unsigned y) {
                      const bool hit =
                          (x == 199 || x == 200) && y >= 60 && y < 260;
                      return hit ? over(share) : plain;
                  });
    right &= menu_line("Line to a button", {300, 200, 2, 1}, {100, 100, 0, 1},
                       {half, half}, [&](unsigned x, unsigned y) {
                           const float middle = 100 + (x + 0.5F - 100) / 2;
                           const bool hit = x >= 100 && x < 300 &&
                                            std::fabs(y + 0.5F - middle) < 1;
                           return hit ? over(share) : plain;
                       });
    return right;
}

bool lines_drawn()
{
    look();
    auto inside = [](unsigned x, unsigned y, Area box) {
        return x >= box.left && x < box.right && y >= box.top && y < box.bottom;
    };
    auto box = [&](Area area) {
        return [=](unsigned x, unsigned y) {
            return inside(x, y, area) ? glowing : plain;
        };
    };
    // The middle of each line lies on the centers of its pixels.
    bool right = lined("Level line", world(99.75F, 100), world(299.75F, 100), 3,
                       box({100, 99, 300, 102}));
    right &= lined("Line to the left", world(299.75F, 100), world(99.75F, 100),
                   3, box({100, 99, 300, 102}));
    right &= lined("Upright line", world(200.25F, 59.75F),
                   world(200.25F, 259.75F), 2, box({200, 60, 202, 260}));
    // Three quarters of a pixel would leave out every fourth column.
    right &= lined("Line of less than a pixel", world(99.75F, 100.4F),
                   world(299.75F, 100.4F), 0.7F, box({100, 100, 300, 101}));
    // Each column has as many pixels as the line is wide.
    right &= lined("Slanted line", world(99.75F, 100), world(299.75F, 200), 5,
                   [&](unsigned x, unsigned y) {
                       const float middle = 100 + (x - 99.75F) / 2;
                       const bool hit =
                           x >= 100 && x < 300 && std::fabs(y - middle) < 2.5F;
                       return hit ? glowing : plain;
                   });
    // Rain has smooth edges. A pixel shows the share of itself under the band.
    auto smooth = [&](const char *name, float middle, float slope, float wide) {
        const float length = std::hypot(1.F, slope);
        return lined(
            name, world(99.75F, middle), world(299.75F, middle + 200 * slope),
            wide,
            [=](unsigned x, unsigned y) {
                const float right = x - 99.75F, down = y - middle;
                const float along = (right + down * slope) / length;
                const float off = std::fabs(down - right * slope) / length;
                const float share =
                    along < 0 || along > 200 * length
                        ? 0
                        : std::clamp((wide + 1) / 2 - off, 0.F, 1.F);
                return added({0, 200, 100}, 128 / 255.F * share);
            },
            true);
    };
    right &= smooth("Smooth line", 100.25F, 0, 3);
    right &= smooth("Smooth line of a pixel", 100.25F, 0, 1);
    right &= smooth("Smooth line that is slanted", 100, 0.5F, 3);
    render_state_set_cached(D3DRS_EDGEANTIALIAS, 0);

    // The camera is between the ends. The rest goes on to the target's side.
    const auto far = world(359.5F, 300);
    right &= lined("Line from behind the camera", {far.x, 3 * far.y, -depth, 1},
                   far, 3, box({358, 300, 361, height}));

    // Alpha and color change evenly along a line that stays as deep.
    std::array ends{point(world(99.75F, 100), 0x0000c864),
                    point(world(299.75F, 100), 0xff00c864)};
    auto set = line(ends, 3);
    begin("Fading line");
    point_set_draw(&set);
    right &= shows("Fading line", [&](unsigned x, unsigned y) {
        return inside(x, y, {100, 99, 300, 102})
                   ? added({0, 200, 100}, (x - 99.75F) / 200)
                   : plain;
    });

    // A nearer line hides none of a further one. Two strips of a set do not
    // touch each other.
    std::array<PointSetPoint, 4> four{
        point(world(99.75F, 100, 5), glow), point(world(299.75F, 100, 5), glow),
        point(world(99.75F, 100), glow), point(world(299.75F, 100), glow)};
    set.points = four.data();
    set.point_count = 4;
    begin("Line over a line");
    point_set_draw(&set);
    const Rgb twice = added({0, 400, 200}, 128 / 255.F);
    right &= shows("Line over a line", [&](unsigned x, unsigned y) {
        return inside(x, y, {100, 99, 300, 102}) ? twice : plain;
    });

    // A wall hides what is behind it. A line has no depth to hide a wall with.
    std::array back{point(world(99.75F, 100, 11), glow),
                    point(world(299.75F, 100, 11), glow)};
    set = line(back, 3);
    begin("Line behind a wall");
    draw_wall({0, 0, 200, height}, depth);
    point_set_draw(&set);
    draw_wall({250, 0, width, height}, 12);
    right &= shows("Line behind a wall", [&](unsigned x, unsigned y) {
        return inside(x, y, {200, 99, 250, 102}) ? glowing : plain;
    });

    // Each two points of the other kind of set are a line of their own.
    four = {point(world(99.75F, 100), glow), point(world(299.75F, 100), glow),
            point(world(99.75F, 200), glow), point(world(299.75F, 200), glow)};
    set.points = four.data();
    set.kind = POINT_SET_LINES;
    begin("Two lines of a set");
    point_set_draw(&set);
    right &= shows("Two lines of a set", [&](unsigned x, unsigned y) {
        const bool hit = inside(x, y, {100, 99, 300, 102}) ||
                         inside(x, y, {100, 199, 300, 202});
        return hit ? glowing : plain;
    });

    // The fog takes half of a line in the middle of its range. In the game only
    // rain draws lines in fog. Their smooth edges leave them out so far.
    set.strip_length = 1;
    begin("Line in fog");
    point_set_draw(&set);
    blend_mode_set(BLEND_MODE_ADD_ALPHA);
    render_state_set_cached(D3DRS_LINEWIDTH, float_bits(set.width));
    render_state_set_cached(D3DRS_FOGENABLE, 1);
    render_state_set_cached(D3DRS_FOGTABLEMODE, D3DFOG_LINEAR);
    render_state_set_cached(D3DRS_FOGSTART, float_bits(0));
    render_state_set_cached(D3DRS_FOGEND, float_bits(2 * depth));
    render_state_set_cached(D3DRS_FOGCOLOR, 0xff0050f0); // 80 and 240
    D3DDevice_DrawVerticesUP(D3DPT_LINELIST, 2, &four[2], sizeof four[0]);
    render_state_set_cached(D3DRS_FOGENABLE, 0);
    render_state_set_cached(D3DRS_LINEWIDTH, float_bits(1));
    const Rgb hazy = added({0, 140, 170}, 128 / 255.F);
    right &= shows("Line in fog", [&](unsigned x, unsigned y) {
        return inside(x, y, {100, 99, 300, 102})    ? glowing
               : inside(x, y, {100, 199, 300, 202}) ? hazy
                                                    : plain;
    });
    right &= menu_lines();
    return right;
}
