// Draw pictures of a known size and compare the pixels, on the game's own
// screen and in a window. The pictures are synthetic and no disc is read. The
// game places and draws them, and they pass through the SDK's setters and the
// picture layer to Metal.
#include "disc_picture.h"
#include "source_frame.h"
#include "app/draws.h"
#include "disc_read.h"
#include "camera/view.h"
#include "file/block.h"
#include "math/float.h"
#include "math/matrix_stack.h"
#include "model/file.h"
#include "model_bindings.h"
#include "movie/player.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/state_cache.h"
#include "render/vertex.h"
#include "render/xpr.h"
#include "system/main.h"
#include "ui/draw_list.h"
#include "ui/image_bank.h"
#include "ui/sprite.h"
#include "graphics_memory.h"
#include "d3d8/device.h"
#include <d3d8.h>
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>

extern void frame_game_begin();

namespace
{
constexpr unsigned width = 720, height = 480;

// Neighboring texels share no pattern, so any mix of them shows.
unsigned texel(unsigned x, unsigned y)
{
    unsigned bits = x * 73856093U ^ y * 19349663U;
    bits = (bits ^ bits >> 13) * 0x5bd1e995U;
    bits ^= bits >> 15;
    return 0xff000000 | (bits & 1) * 0xff0000 | (bits >> 1 & 1) * 0xff00 |
           (bits >> 2 & 1) * 0xff;
}

constexpr unsigned image_size = 16;

// Where a square image of that size keeps a texel. The chip interleaves the
// bits of the column and the row.
unsigned swizzled(unsigned x, unsigned y)
{
    unsigned at = 0;
    for (unsigned bit = 0; bit < 4; ++bit) {
        at |= (x >> bit & 1) << 2 * bit | (y >> bit & 1) << (2 * bit + 1);
    }
    return at;
}

// Whether the frame holds color(x, y) for each pixel in the box and nothing
// else.
template <class Color> bool same_pixels(const char *name, Area box, Color color)
{
    const auto pixels = frame_pixels(picture_take(), NGB_SHADER_DIRECTORY);
    assert(pixels.size() == size_t(width) * height * 4);
    size_t wrong = 0, outside = 0;
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width; ++x) {
            const auto *p = &pixels[(size_t(y) * width + x) * 4];
            const unsigned rgb = p[0] << 16 | p[1] << 8 | p[2];
            if (x < box.left || x >= box.right || y < box.top ||
                y >= box.bottom) {
                outside += rgb != 0;
            } else {
                wrong += rgb != (color(x - box.left, y - box.top) & 0xffffff);
            }
        }
    }
    std::printf("%s, %zu of %u pixels differ, %zu lit outside it\n", name,
                wrong, (box.right - box.left) * (box.bottom - box.top),
                outside);
    std::fflush(stdout);
    return !wrong && !outside;
}

// A strip of the world can leave its texture transform on. The SDK moves no
// coordinates of a vertex that is already in the places of the screen, so
// nothing drawn meanwhile may show this one, which swaps the axes. A model can
// leave its reflection on in the same way.
struct TransformLeftOn {
    TransformLeftOn()
    {
        Matrix swap{};
        swap._12 = swap._21 = swap._33 = swap._44 = 1;
        transform_set(D3DTS_TEXTURE0, &swap);
        D3DDevice_SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS,
                                       D3DTTFF_COUNT2);
        D3DDevice_SetTextureStageState(0, D3DTSS_TEXCOORDINDEX,
                                       D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR);
    }
    ~TransformLeftOn()
    {
        D3DDevice_SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        D3DDevice_SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS,
                                       D3DTTFF_DISABLE);
        transform_set(D3DTS_TEXTURE0, &matrix_base);
    }
};

// A movie frame the size of the screen, with the states movie_frame_draw sets.
bool movie_pixels()
{
    constexpr size_t bytes = size_t(width) * height * 4;
    auto &block = system_state.blocks[0];
    assert(!posix_memalign(&block.address, FILE_PAGE_ALIGN, bytes * 2));
    std::unique_ptr<void, decltype(&std::free)> storage(block.address,
                                                        std::free);
    block.size = bytes * 2;
    const auto base = FileAddress(block.address);
    assert(movie_textures_init(base, base + bytes));
    movie_quad[1].u = movie_quad[3].u = width;
    movie_quad[2].v = movie_quad[3].v = height;
    auto *texels = static_cast<unsigned *>(block.address);
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width; ++x) {
            *texels++ = texel(x, y);
        }
    }
    D3DDevice_SetTexture(0, &movie_textures[movie_texture_index]);
    D3DDevice_SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    D3DDevice_SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    D3DDevice_SetRenderState(D3DRS_ZENABLE, FALSE);
    D3DDevice_SetRenderState(D3DRS_FOGENABLE, FALSE);
    D3DDevice_SetVertexShader(D3DFVF_XYZRHW | D3DFVF_TEX1);
    picture_screen("movie", 0);
    picture_movie();
    const bool same = same_pixels("Movie frame", {0, 0, width, height}, texel);
    const TransformLeftOn left;
    picture_screen("movie after a moved image", 0);
    picture_movie();
    const bool still =
        same_pixels("Movie after a moved image", {0, 0, width, height}, texel);
    D3DDevice_SetTexture(0, nullptr);
    block = {};
    return same && still;
}

// One image in a bank of its own, queued and drawn as every sprite is.
bool sprite_pixels()
{
    constexpr unsigned size = image_size, head = 256;
    alignas(128) static std::array<std::byte, head + size * size * 4> file;
    auto put = [&](size_t at, const auto &value) {
        std::memcpy(&file.at(at), &value, sizeof value);
    };
    put(0, XPR_HEADER{XPR_MAGIC, file.size(), head});
    put(12, XPR_BLOCK_MARK);
    put(16, unsigned(sizeof(Image)));
    put(20, Image{0, 0, 1, 1, 0, size, size});
    // A swizzled 16 by 16 A8R8G8B8 texture, then the end of the list.
    put(20 + sizeof(Image),
        std::array<unsigned, 6>{D3DCOMMON_TYPE_TEXTURE | 1, 0, 0, 0x04410629, 0,
                                0xffffffff});
    for (unsigned y = 0; y < size; ++y) {
        for (unsigned x = 0; x < size; ++x) {
            put(head + swizzled(x, y) * 4, texel(x, y));
        }
    }
    draw_init();
    auto &bank = image_banks[0];
    bank = {};
    bank.image_count = bank.texture_count = 1;
    int count = 0;
    assert(!image_bank_load(&bank, reinterpret_cast<XPR_HEADER *>(file.data()),
                            paletted_textures, &count, 1) &&
           bank.loaded);
    file_blocks[0].start = FileAddress(file.data());
    file_blocks[0].end = file_blocks[0].start + file.size();
    file_blocks[0].used = 1;
    sprite_width_scale = draw_list_alpha_scale = draw_list_color_scale = 1;
    draw_list_enabled = 1;

    // Wherever these are placed, each must cover the same pixels.
    auto draw = [&](const char *name, float x, float y, bool released = false) {
        SubpixelSprite sprite{};
        sprite.x = x;
        sprite.y = y;
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
        sprite.flip_x = sprite.flip_y = SPRITE_UNFLIPPED;
        sprite.scale_x = sprite.scale_y = sprite.shade = sprite.alpha = 1;
        sprite.color = 0xffffffff;
        assert(subpixel_sprite_queue(&sprite));
        if (released) {
            image_bank_release(&bank);
        }
        draw_list_states_set(0);
        picture_screen(name, 0);
        draw_list_draw(0);
        draw_list_clear(0);
        return same_pixels(name, {100, 60, 100 + size, 60 + size}, texel);
    };
    const bool whole = draw("Sprite", 100, 60);
    // The chip keeps sixteenths of a pixel, and the SDK has it round to the
    // nearest. Both of these are nearest to a whole one.
    const bool near = draw("Sprite a fiftieth off", 100.02F, 59.98F);
    // The game's filters undo the half pixel. Screen positions then name edges.
    D3DDevice_SetScreenSpaceOffset(-0.5F, -0.5F);
    const bool moved = draw("Sprite with the half pixel undone", 100.5F, 60.5F);
    D3DDevice_SetScreenSpaceOffset(0, 0);
    // A palette stays bound when the game releases its image. This texture has
    // no use for one.
    D3DResource gone{D3DCOMMON_TYPE_PALETTE | 1, 0, 0};
    D3DDevice_SetPalette(0, &gone);
    const bool stale = draw("Sprite after another's palette", 100, 60);
    D3DDevice_SetPalette(0, nullptr);
    // The game leaves the first stage to a sprite as the last model had it. The
    // chip moves and makes coordinates only for vertices that it places itself.
    auto doubled = matrix_base;
    doubled._11 = doubled._22 = 2;
    transform_set(D3DTS_TEXTURE0, &doubled);
    texture_stage_state_set_cached(0, D3DTSS_TEXTURETRANSFORMFLAGS,
                                   D3DTTFF_COUNT2);
    const bool still = draw("Sprite after a texture that moves", 100, 60);
    texture_stage_state_set_cached(0, D3DTSS_TEXTURETRANSFORMFLAGS,
                                   D3DTTFF_COUNT3);
    texture_stage_state_set_cached(0, D3DTSS_TEXCOORDINDEX,
                                   D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR);
    const bool dull = draw("Sprite after a reflection", 100, 60);
    texture_stage_state_set_cached(0, D3DTSS_TEXTURETRANSFORMFLAGS,
                                   D3DTTFF_DISABLE);
    texture_stage_state_set_cached(0, D3DTSS_TEXCOORDINDEX, 0);
    // The last sprites of a menu can come after its bank is gone. Their images
    // are there for as long as the file is.
    const bool last = draw("Sprite of a released bank", 100, 60, true);
    texture_set_cached(0, nullptr);
    file_block_reset(&file_blocks[0]);
    return whole && near && moved && stale && still && dull && last;
}

// Look along z from the origin, through the game's own projection.
const Matrix &look()
{
    matrix_stack_reset();
    camera_reset();
    camera_projection_update();
    transform_set(D3DTS_VIEW, &camera_matrices.view);
    transform_set(D3DTS_PROJECTION, &camera_matrices.projection);
    return camera_matrices.projection;
}

constexpr float depth = 10;

struct Corner {
    float x, y, z;
    D3DCOLOR color;
};

// Submit four corners as the game submits a strip of the world.
template <class Vertex>
void draw_strip(const Vertex (&corners)[4], unsigned long format)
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
    constexpr std::array<uint16_t, 4> strip{0, 1, 2, 3};
    picture_strip(DRAW_GROUP_FRAME, strip);
}

// An unsupported state leaves the draw out and records one exact reason.
template <class Draw>
bool omitted(const char *name, Draw draw, const char *state)
{
    picture_screen(name, 0);
    draw();
    const auto &source = picture_under_way();
    const auto &losses = source.omitted();
    const bool named = losses.size() == 1 && losses.contains(state) &&
                       losses.at(state).draws == 1 &&
                       source.approximated().empty();
    const bool empty = picture_take().draws().empty();
    std::printf("%s left out for %s%s\n", name, state,
                named && empty ? "" : ", WRONG");
    return named && empty;
}

// No texture, culling or depth. The first stage passes on the vertex color.
void plain_states()
{
    draw_list_states_set(0);
    texture_stage_state_set_cached(0, D3DTSS_COLORARG2, D3DTA_CURRENT);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAARG2, D3DTA_CURRENT);
}

// Draw a white rectangle that stands this deep in the world.
void draw_rectangle(float left, float top, float right, float bottom)
{
    plain_states();
    picture_screen("world", 0);
    draw_strip<Corner>({{left, top, depth, 0xffffffff},
                        {right, top, depth, 0xffffffff},
                        {left, bottom, depth, 0xffffffff},
                        {right, bottom, depth, 0xffffffff}},
                       D3DFVF_XYZ | D3DFVF_DIFFUSE);
}

// The SDK moves the world by as much as it moves the screen's own quads. A
// pixel is covered when its center lies inside.
bool world_pixels(const char *name, Area covered)
{
    const auto &lens = look();
    auto across = [&](float x) {
        return (2 * x / width - 1) * depth / lens._11;
    };
    auto down = [&](float y) {
        return (1 - 2 * y / height) * depth / lens._22;
    };
    draw_rectangle(across(100.25F), down(60.25F), across(300.25F),
                   down(160.25F));
    return same_pixels(name, covered,
                       [](unsigned, unsigned) { return 0xffffffU; });
}

// Half the size of the view where a strip stands. Without a camera it is 1.
struct View {
    float across = 1, down = 1;
};

// The strip covers the pixels of the box, and its depth runs from one side to
// the other.
void draw_flat(Area box, float left, float right, D3DCOLOR color,
               View view = {})
{
    auto across = [&](unsigned x) {
        return (2 * (x - 0.25F) / width - 1) * view.across;
    };
    auto down = [&](unsigned y) {
        return (1 - 2 * (y - 0.25F) / height) * view.down;
    };
    draw_strip<Corner>({{across(box.left), down(box.top), left, color},
                        {across(box.right), down(box.top), right, color},
                        {across(box.left), down(box.bottom), left, color},
                        {across(box.right), down(box.bottom), right, color}},
                       D3DFVF_XYZ | D3DFVF_DIFFUSE);
}

constexpr D3DCOLOR red = 0xffff0000, green = 0xff00ff00;

// A near surface that skips the depth test leaves no depth of its own, even
// with depth writes on. One further away still covers it.
bool untested_pixels()
{
    transform_set(D3DTS_VIEW, &matrix_base);
    transform_set(D3DTS_PROJECTION, &matrix_base);
    plain_states();
    render_state_set_cached(D3DRS_ZWRITEENABLE, 1);
    picture_screen("untested", 0);
    draw_flat({0, 0, width, height}, 0.25F, 0.25F, red);
    render_state_set_cached(D3DRS_ZENABLE, D3DZB_TRUE);
    draw_flat({100, 60, 300, 160}, 0.5F, 0.5F, green);
    return same_pixels("Surface without a depth test", {0, 0, width, height},
                       [](unsigned x, unsigned y) {
                           const bool covered =
                               x >= 100 && x < 300 && y >= 60 && y < 160;
                           return covered ? green : red;
                       });
}

// A bias of 7 pulls a surface forward by 7 steps of the depth buffer and 7/4 of
// its own slope. Lay green pieces behind red ground, some within that reach and
// some just beyond it. The game can also set the two apart, and push a surface
// back. For that, lay two pieces in front of the ground, offset by 4 steps and
// by 3 slopes, which no single bias gives.
bool bias_pixels()
{
    transform_set(D3DTS_VIEW, &matrix_base);
    transform_set(D3DTS_PROJECTION, &matrix_base);
    plain_states();
    render_state_set_cached(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached(D3DRS_ZWRITEENABLE, 1);
    picture_screen("bias", 0);
    // Level ground. A step of 24 bits is also the last bit of 3/4 as a float.
    static constexpr float level = 0.75F, step = 0x1p-24F;
    draw_flat({0, 0, width, height / 2}, level, level, red);
    // Ground that falls away by 1024 steps with each pixel to the right.
    constexpr float slope = 0x1p-14F;
    auto ground = [](unsigned x) { return 0.5F + x * slope; };
    draw_flat({0, height / 2, width, height}, ground(0), ground(width), red);
    auto lay = [&](unsigned left, float steps, float slopes) {
        const unsigned right = left + 100;
        const float behind = level + steps * step;
        draw_flat({left, 60, right, 160}, behind, behind, green);
        draw_flat({left, 300, right, 400}, ground(left) + slopes * slope,
                  ground(right) + slopes * slope, green);
    };
    auto piece = [&](unsigned left, unsigned bias, float steps, float slopes) {
        render_state_set_cached(D3DRS_ZBIAS, bias);
        lay(left, steps, slopes);
    };
    piece(100, 7, 7, 1.5F);
    piece(300, 7, 8, 2);
    piece(500, 0, 1, 1.5F);
    render_state_set_cached(D3DRS_ZBIAS, 0);
    render_state_set_cached(D3DRS_POLYGONOFFSETZOFFSET, float_bits(4));
    render_state_set_cached(D3DRS_POLYGONOFFSETZSLOPESCALE, float_bits(3));
    render_state_set_cached(D3DRS_SOLIDOFFSETENABLE, 1);
    lay(0, -3, -2.5F);
    lay(600, -5, -3.5F);
    render_state_set_cached(D3DRS_POLYGONOFFSETZOFFSET, 0);
    render_state_set_cached(D3DRS_POLYGONOFFSETZSLOPESCALE, 0);
    render_state_set_cached(D3DRS_SOLIDOFFSETENABLE, 0);
    return same_pixels(
        "Depth bias", {0, 0, width, height}, [](unsigned x, unsigned y) {
            const bool rows = (y >= 60 && y < 160) || (y >= 300 && y < 400);
            const bool seen = (x >= 100 && x < 200) || (x >= 600 && x < 700);
            return rows && seen ? green : red;
        });
}

// Bands of one color stand 10 deep in fog of another. Each of the fog's curves
// lets a share of the band through that is easy to work out by hand. Two more
// bands stand 5000 deep, where a number has no place for the 1/8192 by which
// the SDK's wall is thick.
bool fog_pixels()
{
    const auto &lens = look();
    const View view{depth / lens._11, depth / lens._22};
    float stand = depth;
    plain_states();
    constexpr D3DCOLOR band = 0xfff0a050; // 240, 160 and 80
    render_state_set_cached(D3DRS_FOGCOLOR, 0xff0050f0); // 0, 80 and 240
    render_state_set_cached(D3DRS_FOGENABLE, 1);
    picture_screen("fog", 0);
    unsigned top = 0;
    auto draw = [&](unsigned mode, float start, float end, float density) {
        render_state_set_cached(D3DRS_FOGTABLEMODE, mode);
        render_state_set_cached(D3DRS_FOGSTART, float_bits(start));
        render_state_set_cached(D3DRS_FOGEND, float_bits(end));
        render_state_set_cached(D3DRS_FOGDENSITY, float_bits(density));
        draw_flat({0, top, width, top + 60}, stand, stand, band,
                  {stand / lens._11, stand / lens._22});
        top += 60;
    };
    draw(D3DFOG_LINEAR, 4, 20, 0); // 10 of 16 lie beyond the band, or 5/8
    draw(D3DFOG_EXP, 0, 0, 0.069314718F); // a tenth of ln 2, or 1/2
    draw(D3DFOG_EXP2, 0, 0, 0.117741002F); // a tenth of sqrt(ln 4), or 1/4
    draw(D3DFOG_LINEAR, 10.5F, 10.5F, 0); // a wall behind the band
    draw(D3DFOG_LINEAR, 9.5F, 9.5F, 0); // a wall in front of it
    stand = 5000;
    draw(D3DFOG_LINEAR, 5001, 5001, 0);
    draw(D3DFOG_LINEAR, 4999, 4999, 0);
    stand = depth;
    render_state_set_cached(D3DRS_FOGENABLE, 0);
    draw(D3DFOG_LINEAR, 4, 20, 0);
    const bool same =
        same_pixels("Fog", {0, 0, width, height}, [](unsigned, unsigned y) {
            constexpr unsigned seen[]{0x96828c, 0x7878a0, 0x3c64c8, band,
                                      0x0050f0, band,     0x0050f0, band};
            return seen[y / 60];
        });
    render_state_set_cached(D3DRS_FOGENABLE, 1);
    auto refused = [&](const char *name, const char *state) {
        return omitted(
            name,
            [&] { draw_flat({0, 0, width, height}, depth, depth, band, view); },
            state);
    };
    render_state_set_cached(D3DRS_FOGTABLEMODE, D3DFOG_NONE);
    const bool vertex = refused("Fog from the vertices", "fog mode");
    render_state_set_cached(D3DRS_FOGTABLEMODE, D3DFOG_LINEAR);
    render_state_set_cached(D3DRS_RANGEFOGENABLE, 1);
    const bool range = refused("Fog by distance", "range fog");
    render_state_set_cached(D3DRS_RANGEFOGENABLE, 0);
    transform_set(D3DTS_PROJECTION, &matrix_base);
    const bool flat = refused("Fog without a camera", "projection under fog");
    render_state_set_cached(D3DRS_FOGENABLE, 0);
    return same && vertex && range && flat;
}

// What no draw covers shows the color that the frame began with. The game
// clears to the fog's color when it wants a map to end in haze.
bool clear_pixels()
{
    begin_device_frame();
    clear_color = green;
    frame_game_begin();
    // A shadow buffer clears its depth and names a color it does not write.
    D3DDevice_Clear(0, nullptr, D3DCLEAR_ZBUFFER, 0xffffffff, 1, 0);
    picture_screen("clear", 0);
    transform_set(D3DTS_VIEW, &matrix_base);
    transform_set(D3DTS_PROJECTION, &matrix_base);
    plain_states();
    draw_flat({100, 60, 300, 160}, 0.5F, 0.5F, red);
    const bool same = clear_color == 0xff000000 &&
                      same_pixels("Color of the clear", {0, 0, width, height},
                                  [](unsigned x, unsigned y) {
                                      const bool covered = x >= 100 &&
                                                           x < 300 && y >= 60 &&
                                                           y < 160;
                                      return covered ? red : green;
                                  });
    // The later pictures begin without a clear.
    begin_device_frame();
    return same;
}

// A mesh that the port adds covers the pixels that a strip of the game's would,
// where nothing nearer stands. It cannot begin a picture, because the game's
// clear would then come too late.
bool added_pixels()
{
    begin_device_frame();
    clear_color = 0xff000000;
    frame_game_begin();
    const auto &lens = look();
    auto view = [&](float at) { return View{at / lens._11, at / lens._22}; };
    ngb::frame::State state;
    Matrix clip;
    matrix_product(&clip, &camera_matrices.view, &camera_matrices.projection);
    state.view_projection = std::to_array(clip.m);
    const auto half = view(depth);
    const float left = (2 * 100.25F / width - 1) * half.across,
                right = (2 * 300.25F / width - 1) * half.across,
                top = (1 - 2 * 60.25F / height) * half.down,
                bottom = (1 - 2 * 160.25F / height) * half.down;
    const ngb::frame::Color blue{0, 0, 1, 1};
    const std::vector<ngb::frame::Vertex> corners{
        {left, top, depth, 0, 0, blue},
        {right, top, depth, 0, 0, blue},
        {left, bottom, depth, 0, 0, blue},
        {right, bottom, depth, 0, 0, blue}};
    const auto mesh = std::make_shared<const ngb::frame::MeshData>(
        corners, std::vector<uint32_t>{0, 1, 2, 2, 1, 3});
    plain_states();
    render_state_set_cached(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached(D3DRS_ZWRITEENABLE, 1);
    picture_screen("addition", 0);
    picture_addition(state, mesh);
    draw_flat({0, 0, 150, height}, depth / 2, depth / 2, red, view(depth / 2));
    draw_flat({150, 0, width, height}, depth * 2, depth * 2, green,
              view(depth * 2));
    picture_addition(state, mesh);
    const bool same =
        same_pixels("Mesh that the port adds", {0, 0, width, height},
                    [](unsigned x, unsigned y) {
                        const bool covered =
                            x >= 150 && x < 301 && y >= 61 && y < 161;
                        return covered ? 0xff0000ffU : x < 150 ? red : green;
                    });
    render_state_set_cached(D3DRS_ZENABLE, D3DZB_FALSE);
    begin_device_frame();
    return same;
}

// The levels of an image, each in a color of its own. There is none of a single
// texel.
constexpr D3DCOLOR level_colors[]{0xffe00000, 0xff00e000, 0xff0000e0,
                                  0xffe0e0e0};

// A model file with two images and no meshes. The second image has all of
// level_colors.
struct ImageFile {
    static constexpr unsigned texels = image_size * image_size;
    Pack pack{};
    unsigned sections[2]{offsetof(ImageFile, meshes), offsetof(ImageFile, xpr)};
    unsigned info = 0;
    Pack meshes{};
    XPR_HEADER xpr{XPR_MAGIC, sizeof(ImageFile) - offsetof(ImageFile, xpr),
                   offsetof(ImageFile, image) - offsetof(ImageFile, xpr)};
    unsigned block[9]{XPR_BLOCK_MARK, 28, 0, 2};
    unsigned headers[2][5]{
        {D3DCOMMON_TYPE_TEXTURE | 1, 0, 0, 0x04410629, 0},
        {D3DCOMMON_TYPE_TEXTURE | 1, sizeof image, 0, 0x04440629, 0}};
    unsigned end[3]{~0U};
    unsigned image[texels];
    unsigned levels[texels + texels / 4 + texels / 16 + texels / 64];

    ImageFile()
    {
        pack.count = 2;
        pack.offsets = offsetof(ImageFile, sections);
        pack.second_table = offsetof(ImageFile, info);
        meshes.offsets = meshes.second_table = sizeof meshes;
        for (unsigned y = 0; y < image_size; ++y) {
            for (unsigned x = 0; x < image_size; ++x) {
                image[swizzled(x, y)] = texel(x, y);
            }
        }
        auto *at = levels;
        for (unsigned i = 0; i < std::size(level_colors); ++i) {
            at = std::fill_n(at, texels >> 2 * i, level_colors[i]);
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

// Four corners with three sets of coordinates each.
struct ImageCorner {
    float x, y, z;
    D3DCOLOR color;
    std::array<float, 2> sets[3];
};
constexpr unsigned long image_corner =
    D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX3;

// Cover the box with the bound images, this many texels to a pixel. The second
// set starts 5 texels to the right, and the third 3 texels down.
void draw_image(Area box, float texels = 1)
{
    ImageCorner corners[4];
    for (unsigned i = 0; i < 4; ++i) {
        const unsigned x = i & 1 ? box.right : box.left;
        const unsigned y = i & 2 ? box.bottom : box.top;
        const float u = texels * (x - box.left) / image_size;
        const float v = texels * (y - box.top) / image_size;
        corners[i] = {
            2 * (x - 0.5F) / width - 1,
            1 - 2 * (y - 0.5F) / height,
            0.5F,
            0xffffffff,
            {{u, v}, {u + 5.0F / image_size, v}, {u, v + 3.0F / image_size}}};
    }
    draw_strip(corners, image_corner);
}

// Let the last of these stages alone decide the color, from its texture.
void show_stage(ImageFile &file, unsigned shown)
{
    for (unsigned stage = 0; stage < D3DTSS_MAXSTAGES; ++stage) {
        auto set = [&](int state, unsigned value) {
            texture_stage_state_set_cached(stage, state, value);
        };
        const unsigned use =
            stage <= shown ? D3DTOP_SELECTARG1 : D3DTOP_DISABLE;
        set(D3DTSS_COLOROP, use);
        set(D3DTSS_COLORARG1, D3DTA_TEXTURE);
        set(D3DTSS_ALPHAOP, use);
        set(D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        set(D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
        set(D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
        set(D3DTSS_MINFILTER, D3DTEXF_LINEAR);
        set(D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
        set(D3DTSS_MIPFILTER, D3DTEXF_POINT);
        set(D3DTSS_MIPMAPLODBIAS, 0);
        set(D3DTSS_TEXCOORDINDEX, 0);
        set(D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
        texture_set_cached(stage, stage <= shown ? file.texture(0) : nullptr);
    }
}

// Every stage can read any of the vertex's sets, and can move what it reads.
bool coordinate_pixels()
{
    ImageFile file;
    transform_set(D3DTS_VIEW, &matrix_base);
    transform_set(D3DTS_PROJECTION, &matrix_base);
    plain_states();
    constexpr unsigned box = 160;
    picture_screen("sets", 0);
    for (unsigned stage = 0; stage < D3DTSS_MAXSTAGES; ++stage) {
        show_stage(file, stage);
        for (unsigned set = 0; set < 3; ++set) {
            texture_stage_state_set_cached(stage, D3DTSS_TEXCOORDINDEX, set);
            draw_image(
                {stage * box, set * box, (stage + 1) * box, (set + 1) * box});
        }
    }
    const bool sets =
        same_pixels("Sets of coordinates", {0, 0, 4 * box, 3 * box},
                    [](unsigned x, unsigned y) {
                        const unsigned set = y / box;
                        return texel((x + (set == 1 ? 5 : 0)) % image_size,
                                     (y + (set == 2 ? 3 : 0)) % image_size);
                    });
    // The first two rows swap the axes. The third moves by 5 texels, and by 3
    // and one more for each stage. The fourth, which moves a point, must not
    // count.
    Matrix move{};
    move._12 = move._21 = 1;
    move._32 = 5.0F / image_size;
    move._41 = move._42 = 7.0F / image_size;
    picture_screen("moved", 0);
    for (unsigned stage = 0; stage < D3DTSS_MAXSTAGES; ++stage) {
        show_stage(file, stage);
        move._31 = (3.0F + stage) / image_size;
        transform_set(D3DTS_TEXTURE0 + stage, &move);
        texture_stage_state_set_cached(stage, D3DTSS_TEXTURETRANSFORMFLAGS,
                                       D3DTTFF_COUNT2);
        draw_image({stage * box, 0, (stage + 1) * box, box});
    }
    const bool moved = same_pixels(
        "Moved coordinates", {0, 0, 4 * box, box}, [](unsigned x, unsigned y) {
            return texel((y + 3 + x / box) % image_size, (x + 5) % image_size);
        });
    auto refused = [&](const char *name, int state, unsigned value,
                       const char *named) {
        show_stage(file, 1);
        texture_stage_state_set_cached(1, state, value);
        return omitted(name, [&] { draw_image({0, 0, box, box}); }, named);
    };
    const bool projected =
        refused("A projected texture", D3DTSS_TEXTURETRANSFORMFLAGS,
                D3DTTFF_COUNT3 | D3DTTFF_PROJECTED, "texture transform");
    const bool beyond = refused("A set past the fourth", D3DTSS_TEXCOORDINDEX,
                                4, "set of texture coordinates");
    // The stages that no texture is bound to need no coordinates.
    show_stage(file, 1);
    texture_set_cached(1, nullptr);
    texture_stage_state_set_cached(1, D3DTSS_TEXCOORDINDEX, 3);
    picture_screen("unbound", 0);
    draw_image({0, 0, box, box});
    const bool unbound =
        same_pixels("Stage without a texture", {0, 0, box, box},
                    [](unsigned x, unsigned y) {
                        return texel(x % image_size, y % image_size);
                    });
    show_stage(file, 0);
    return sets && moved && projected && beyond && unbound;
}

// An image drawn small shows the smaller levels that it brings and no others.
// From the size of its last level on, that one stays. Through an image without
// smaller levels a pixel shows a single texel and never what several come to.
bool level_pixels()
{
    ImageFile file;
    transform_set(D3DTS_VIEW, &matrix_base);
    transform_set(D3DTS_PROJECTION, &matrix_base);
    plain_states();
    show_stage(file, 0);
    texture_set_cached(0, file.texture(1));
    constexpr unsigned box = 96, sizes = 5;
    picture_screen("levels", 0);
    for (unsigned i = 0; i < sizes; ++i) {
        draw_image({i * box, 0, (i + 1) * box, box}, float(1 << i));
    }
    texture_set_cached(0, file.texture(0));
    draw_image({0, box, sizes * box, 2 * box}, 3);
    const bool same = same_pixels(
        "Levels of an image", {0, 0, sizes * box, 2 * box},
        [](unsigned x, unsigned y) {
            const auto last = std::size(level_colors) - 1;
            return y < box ? level_colors[std::min<size_t>(x / box, last)]
                           : texel((3 * x + 1) % image_size,
                                   (3 * (y - box) + 1) % image_size);
        });
    show_stage(file, 0);
    return same;
}

// A floor that runs away from the camera shrinks more from row to row than from
// column to column. The usual rule for a filter that is not anisotropic takes
// the level by the longer of the two steps, so each row has one color. That has
// not been compared with an Xbox. Leave out the rows where that color is about
// to turn.
bool slanted_levels()
{
    const auto &lens = look();
    constexpr float below = 1, front = 2, back = 12, side = 10;
    constexpr float density = 64; // texels in a unit of the world
    ImageFile file;
    plain_states();
    show_stage(file, 0);
    texture_set_cached(0, file.texture(1));
    ImageCorner corners[4]{};
    for (unsigned i = 0; i < 4; ++i) {
        auto &c = corners[i];
        c.x = i & 1 ? side : -side;
        c.y = -below;
        c.z = i & 2 ? front : back;
        c.sets[0] = {c.x * density / image_size, c.z * density / image_size};
    }
    picture_screen("floor", 0);
    draw_strip(corners, image_corner);
    const auto pixels = frame_pixels(picture_take(), NGB_SHADER_DIRECTORY);
    constexpr unsigned last = std::size(level_colors) - 1;
    unsigned rows = 0, wrong = 0, seen = 0;
    for (unsigned y = height / 2 + 1; y < height; ++y) {
        const float z = below * lens._22 / (2.0F * y / height - 1);
        if (z < front * 1.01F || z > back * 0.99F) {
            continue;
        }
        const float down = density * z * z * 2 / (height * below * lens._22);
        const float across = density * z * 2 / (width * lens._11);
        const float level =
            std::clamp(std::log2(std::fmax(down, across)), 0.0F, float(last));
        const unsigned nearest = std::lround(level);
        if (std::abs(level - nearest) > 0.3F) {
            continue;
        }
        ++rows;
        seen |= 1 << nearest;
        for (unsigned x = 0; x < width; ++x) {
            const auto *p = &pixels[(size_t(y) * width + x) * 4];
            const unsigned rgb = p[0] << 16 | p[1] << 8 | p[2];
            wrong += rgb != (level_colors[nearest] & 0xffffff);
        }
    }
    std::printf("Levels along a floor, %u rows, levels %x, %u pixels differ\n",
                rows, seen, wrong);
    std::fflush(stdout);
    show_stage(file, 0);
    return seen == (2 << last) - 1 && !wrong;
}

// Each stage chooses its level by a filter and a bias of its own. The size of
// the image on the screen gives the level from which the bias counts.
bool level_choices()
{
    const struct {
        unsigned filter, bias;
        float texels;
        D3DCOLOR color;
    } choices[]{
        {D3DTEXF_NONE, float_bits(1), 4, level_colors[0]},
        {D3DTEXF_POINT, float_bits(1), 1, level_colors[1]},
        {D3DTEXF_POINT, float_bits(-1), 4, level_colors[1]},
        {D3DTEXF_POINT, float_bits(0.25F), 2, level_colors[1]},
        {D3DTEXF_POINT, float_bits(0.75F), 4, level_colors[3]},
        {D3DTEXF_LINEAR, float_bits(0.5F), 1, 0xff707000}, // the first two
        // The game leaves this after a draw of water. It is no number.
        {D3DTEXF_POINT, 0xffffffff, 8, level_colors[0]},
    };
    constexpr unsigned box = 100, across = std::size(choices);
    ImageFile file;
    transform_set(D3DTS_VIEW, &matrix_base);
    transform_set(D3DTS_PROJECTION, &matrix_base);
    plain_states();
    picture_screen("choices", 0);
    for (unsigned stage = 0; stage < D3DTSS_MAXSTAGES; ++stage) {
        show_stage(file, stage);
        texture_set_cached(stage, file.texture(1));
        for (unsigned i = 0; i < across; ++i) {
            const auto &choice = choices[i];
            texture_stage_state_set_cached(stage, D3DTSS_MIPFILTER,
                                           choice.filter);
            texture_stage_state_set_cached(stage, D3DTSS_MIPMAPLODBIAS,
                                           choice.bias);
            draw_image({i * box, stage * box, (i + 1) * box, (stage + 1) * box},
                       choice.texels);
        }
    }
    const bool same = same_pixels(
        "Choice of a level", {0, 0, across * box, D3DTSS_MAXSTAGES * box},
        [&](unsigned x, unsigned) { return choices[x / box].color; });
    show_stage(file, 0);
    return same;
}

// The chip keeps the last coordinates it read for each stage and gives them to
// vertices that have none, so a strip of those shows a single texel. Run this
// right after the movie, which read a pair for the first stage alone.
bool kept_pixels()
{
    matrix_stack_reset();
    ImageFile file;
    transform_set(D3DTS_VIEW, &matrix_base);
    transform_set(D3DTS_PROJECTION, &matrix_base);
    plain_states();
    constexpr unsigned box = 160;
    auto middle = [](unsigned n) { return (n + 0.5F) / image_size; };
    auto read = [&](unsigned stage) {
        show_stage(file, stage);
        for (unsigned below = 0; below < stage; ++below) {
            texture_set_cached(below, nullptr);
        }
    };
    auto bare = [&](unsigned at) {
        draw_flat({at * box, 0, (at + 1) * box, box}, 0.5F, 0.5F, 0xffffffff);
    };
    auto moved = [&](unsigned stage, const Matrix &move) {
        transform_set(D3DTS_TEXTURE0 + stage, &move);
        texture_stage_state_set_cached(stage, D3DTSS_TEXTURETRANSFORMFLAGS,
                                       D3DTTFF_COUNT2);
    };
    read(1);
    const bool none = omitted(
        "Coordinates that no draw has brought", [&] { bare(0); },
        "vertices without coordinates");
    picture_screen("kept coordinates", 0);
    // The movie's last corner has its width and height in texels.
    Matrix shrink{};
    shrink._11 = middle(3) / width;
    shrink._22 = middle(5) / height;
    read(0);
    moved(0, shrink);
    bare(0);
    // A strip gives each stage the set that the stage names at the time. The
    // vertex it names last decides, in a picture or not.
    ImageCorner corners[4]{};
    corners[3].sets[1] = {middle(9), middle(2)};
    corners[3].sets[2] = {middle(6), middle(11)};
    auto bring = [&](unsigned one, unsigned two) {
        texture_stage_state_set_cached(1, D3DTSS_TEXCOORDINDEX, one);
        texture_stage_state_set_cached(2, D3DTSS_TEXCOORDINDEX, two);
        for (unsigned stage = 0; stage < D3DTSS_MAXSTAGES; ++stage) {
            texture_set_cached(stage, nullptr);
        }
        draw_strip(corners, image_corner);
    };
    bring(2, 1);
    read(1);
    bare(1);
    // A stage that makes its own coordinates has the SDK clear those of the
    // vertices, even when nothing is drawn until the stage reads them again.
    texture_stage_state_set_cached(1, D3DTSS_TEXCOORDINDEX,
                                   D3DTSS_TCI_CAMERASPACEPOSITION);
    read(1);
    Matrix shift = matrix_base;
    shift._31 = middle(12);
    shift._32 = middle(1);
    moved(1, shift);
    bare(2);
    read(2);
    bare(3);
    const bool kept = same_pixels(
        "Coordinates of the last strip", {0, 0, 4 * box, box},
        [](unsigned x, unsigned) {
            constexpr unsigned seen[][2]{{3, 5}, {6, 11}, {12, 1}, {9, 2}};
            return texel(seen[x / box][0], seen[x / box][1]);
        });
    // Three numbers do not make a pair.
    show_stage(file, 1);
    texture_set_cached(0, nullptr);
    texture_set_cached(1, nullptr);
    draw_strip(corners, D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX2 |
                            D3DFVF_TEXCOORDSIZE3(0));
    read(1);
    const bool three = omitted(
        "Coordinates of another form", [&] { bare(0); },
        "vertices without coordinates");
    show_stage(file, 0);
    return none && kept && three;
}

// Coordinates can come from the camera's view of a vertex. Each stage shows one
// texel to a pixel, first by the place of the strip, then by what a mirror at
// each of its corners would see and last by the normals of the corners.
bool generated_pixels()
{
    using Place = std::array<float, 3>;
    struct Mirror {
        float x, y, z;
        Place normal;
    };
    constexpr unsigned box = 160;
    constexpr float half = 0.5F, root = 0.70710678F;
    ImageFile file;
    plain_states();
    // The world is turned upright and moved, and the view undoes both. Only in
    // front of the camera do the corners have the places below.
    Matrix world = matrix_base, view = matrix_base;
    world._11 = world._22 = view._11 = view._22 = 0;
    world._12 = view._21 = 1;
    world._21 = view._12 = -1;
    world._41 = 3;
    view._42 = 3;
    transform_set(D3DTS_WORLD, &world);
    transform_set(D3DTS_VIEW, &view);
    transform_set(D3DTS_PROJECTION, &matrix_base);
    auto across = [](unsigned x) { return 2 * (x - 0.5F) / width - 1; };
    auto down = [](unsigned y) { return 1 - 2 * (y - 0.5F) / height; };
    auto draw = [&](unsigned left, unsigned source) {
        Mirror corners[4];
        for (unsigned i = 0; i < 4; ++i) {
            auto &c = corners[i];
            c.x = across(i & 1 ? left + box : left);
            c.y = down(i & 2 ? box : 0);
            c.z = 0.5F;
            const Place seen{i & 1 ? half : -half, i & 2 ? half : -half, -root};
            if (source == D3DTSS_TCI_CAMERASPACENORMAL) {
                c.normal = seen;
                continue;
            }
            // The mirror's normal lies halfway between the way back to the
            // camera and the way to what the corner should show.
            const float reach = std::sqrt(c.x * c.x + c.y * c.y + c.z * c.z);
            c.normal = {seen[0] - c.x / reach, seen[1] - c.y / reach,
                        seen[2] - c.z / reach};
            float length = 0;
            for (const auto n : c.normal) {
                length += n * n;
            }
            for (auto &n : c.normal) {
                n /= std::sqrt(length);
            }
        }
        draw_strip(corners, D3DFVF_XYZ | D3DFVF_NORMAL);
    };
    auto read = [&](unsigned stage, unsigned source, unsigned count,
                    const Matrix &move) {
        show_stage(file, stage);
        // These vertices have no set for the stages below.
        for (unsigned below = 0; below < stage; ++below) {
            texture_set_cached(below, nullptr);
        }
        transform_set(D3DTS_TEXTURE0 + stage, &move);
        texture_stage_state_set_cached(stage, D3DTSS_TEXCOORDINDEX, source);
        texture_stage_state_set_cached(stage, D3DTSS_TEXTURETRANSFORMFLAGS,
                                       count);
    };
    auto show = [&](unsigned stage, unsigned source, unsigned count,
                    const Matrix &move) {
        read(stage, source, count, move);
        draw(stage * box, source);
    };
    auto same = [&](const char *name, Area area) {
        return same_pixels(name, area, [](unsigned x, unsigned y) {
            return texel(x % image_size, y % image_size);
        });
    };
    picture_screen("places", 0);
    for (unsigned stage = 0; stage < D3DTSS_MAXSTAGES; ++stage) {
        Matrix move{};
        move._11 = width / 2.0F / image_size;
        move._41 = (width / 2.0F + 0.5F - stage * box) / image_size;
        move._22 = height / -2.0F / image_size;
        move._42 = (height / 2.0F + 0.5F) / image_size;
        show(stage, D3DTSS_TCI_CAMERASPACEPOSITION, D3DTTFF_COUNT3, move);
    }
    const bool places =
        same("Coordinates from the place", {0, 0, 4 * box, box});
    auto directions = [&](const char *name, unsigned source) {
        picture_screen("directions", 0);
        for (unsigned stage = 0; stage < D3DTSS_MAXSTAGES; ++stage) {
            // The third row counts too. It is worth 2 texels here.
            Matrix move{};
            move._11 = move._22 = float(box) / image_size;
            move._31 = 2.0F / image_size;
            move._41 = box * half / image_size + root * move._31;
            move._42 = box * half / image_size;
            show(stage, source, D3DTTFF_COUNT2, move);
        }
        return same(name, {0, 0, 4 * box, box});
    };
    const bool mirrors = directions("Coordinates from a reflection",
                                    D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR);
    const bool normals =
        directions("Coordinates from the normal", D3DTSS_TCI_CAMERASPACENORMAL);
    // Corners without normals get the last one of the strip before. It turns
    // only x around. The corners are all 1 from the camera.
    Mirror before[4]{};
    before[3].normal = {1, 0, 0};
    draw_strip(before, D3DFVF_XYZ | D3DFVF_NORMAL);
    Place bare[4];
    for (unsigned i = 0; i < 4; ++i) {
        const float x = across(i & 1 ? 3 * box : 2 * box);
        const float y = down(i & 2 ? 2 * box : box);
        bare[i] = {x, y, std::sqrt(1 - x * x - y * y)};
    }
    Matrix turned{};
    turned._11 = width / -2.0F / image_size;
    turned._41 = (width / 2.0F + 0.5F - 2 * box) / image_size;
    turned._22 = height / -2.0F / image_size;
    turned._42 = (height / 2.0F + 0.5F - box) / image_size;
    picture_screen("kept normal", 0);
    read(0, D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR, D3DTTFF_COUNT2, turned);
    draw_strip(bare, D3DFVF_XYZ);
    const bool kept = same("Coordinates from a normal of the last strip",
                           {2 * box, box, 3 * box, 2 * box});
    auto refused = [&](const char *name, unsigned source, unsigned count,
                       const char *state) {
        return omitted(
            name, [&] { show(1, source, count, matrix_base); }, state);
    };
    const bool object =
        refused("Coordinates from the model", D3DTSS_TCI_OBJECT, D3DTTFF_COUNT2,
                "generated texture coordinates");
    const bool projected =
        refused("A projected view", D3DTSS_TCI_CAMERASPACEPOSITION,
                D3DTTFF_COUNT3 | D3DTTFF_PROJECTED, "texture transform");
    auto *image = file.texture(0);
    image->Format |= D3DFORMAT_CUBEMAP;
    const bool cube = refused("A cube", D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR,
                              D3DTTFF_COUNT3, "cube texture");
    image->Format &= ~D3DFORMAT_CUBEMAP;
    show_stage(file, 0);
    transform_set(D3DTS_WORLD, &matrix_base);
    transform_set(D3DTS_VIEW, &matrix_base);
    return places && mirrors && normals && kept && object && projected && cube;
}

// A picture names the states it could not show. Each strip here differs from
// the plain one by what its line says.
bool states_counted()
{
    ImageFile file;
    transform_set(D3DTS_VIEW, &matrix_base);
    transform_set(D3DTS_PROJECTION, &matrix_base);
    plain_states();
    show_stage(file, 0);
    picture_screen("states", 0);
    auto draw = [] { draw_image({0, 0, width, height}); };
    draw();
    const bool plain = picture_untranslated().empty();
    render_state_set_cached(D3DRS_ZFUNC, D3DCMP_GREATER);
    draw();
    render_state_set_cached(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    texture_stage_state_set_cached(0, D3DTSS_COLORSIGN, D3DTSIGN_RSIGNED);
    draw();
    texture_stage_state_set_cached(0, D3DTSS_COLORSIGN, 0);
    // The renderer falls short of a bias where a whole triangle is nearer than
    // one half. One that reaches further back has all of it, and one beside
    // the screen does not show.
    texture_set_cached(0, nullptr);
    draw_flat({0, 0, width, height}, 0.3F, 0.3F, red);
    render_state_set_cached(D3DRS_ZBIAS, 7);
    draw_flat({0, 0, width, height}, 0.5F, 0.5F, red);
    draw_flat({0, 0, width, height}, 0.3F, 0.6F, red);
    draw_flat({width + 1, 0, 2 * width, height}, 0.3F, 0.3F, red);
    draw_flat({0, 0, width, height}, 0.3F, 0.3F, red);
    render_state_set_cached(D3DRS_ZBIAS, 0);
    const auto counts = picture_untranslated();
    picture_take();
    for (const auto &[name, draws] : counts) {
        std::printf("Not drawn, %s in %u\n", std::string(name).c_str(), draws);
    }
    return plain && counts == std::map<std::string_view, unsigned>{
                                  {"D3DRS_ZBIAS", 1},
                                  {"D3DRS_ZFUNC", 1},
                                  {"D3DTSS_COLORSIGN", 1}};
}

// The console's widescreen setting widens the game's view and the picture on
// the television together. A square in the world must look square with either.
bool square_shown(unsigned flags)
{
    present_parameters.Flags = flags;
    look();
    draw_rectangle(-2, 2, 2, -2);
    const auto area =
        window_area(picture_take(), 960, 640, NGB_SHADER_DIRECTORY);
    present_parameters.Flags = 0;
    const int across = int(area.right - area.left);
    const int down = int(area.bottom - area.top);
    std::printf("World square, presentation flags %x, shown as %d by %d\n",
                flags, across, down);
    std::fflush(stdout);
    return std::abs(across - down) <= 1;
}
} // namespace

void check_screen_pixels()
{
    const bool movie = movie_pixels();
    const bool kept = kept_pixels();
    const bool sprite = sprite_pixels();
    // Pixel centers are whole coordinates, or halves without the half pixel.
    const bool world = world_pixels("World rectangle", {101, 61, 301, 161});
    D3DDevice_SetScreenSpaceOffset(-0.5F, -0.5F);
    const bool moved = world_pixels(
        "World rectangle with the half pixel undone", {100, 60, 300, 160});
    D3DDevice_SetScreenSpaceOffset(0, 0);
    const bool narrow = square_shown(0);
    const bool wide = square_shown(D3DPRESENTFLAG_WIDESCREEN);
    const bool bias = bias_pixels();
    const bool untested = untested_pixels();
    const bool fog = fog_pixels();
    assert(movie && sprite && world && moved && narrow && wide);
    const bool clear = clear_pixels();
    const bool added = added_pixels();
    const bool coordinates = coordinate_pixels();
    const bool levels = level_pixels();
    const bool slanted = slanted_levels();
    const bool choices = level_choices();
    const bool generated = generated_pixels();
    const bool counted = states_counted();
    assert(bias && untested && fog && clear && added && slanted);
    assert(kept && coordinates && levels && choices && generated && counted);
    extern bool shadow_buffer_filled(), shadows_received(), fades_drawn(),
        frozen_pictures_drawn(), lines_drawn(), strips_drawn(), sprites_drawn(),
        banners_drawn(), water_drawn();
    const bool filled = shadow_buffer_filled();
    const bool received = shadows_received();
    const bool fades = fades_drawn();
    const bool frozen = frozen_pictures_drawn();
    assert(filled && received && fades && frozen);
    const bool lines = lines_drawn();
    const bool strips = strips_drawn();
    const bool sprites = sprites_drawn();
    const bool banners = banners_drawn();
    assert(lines && strips && sprites && banners);
    const bool water = water_drawn();
    assert(water);
}
