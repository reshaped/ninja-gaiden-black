// Bend a known picture by a known map of slopes, as the game's water and the
// ripples around its drops do, or by the normals of a hidden unit, or show what
// a mirror sees, and compare the pixels. All of it is synthetic
// and no disc is read. The game's own functions take the copy of the screen and
// set every state. The expected colors are worked out here from the
// instructions of the vertex programs and from the combiners of the pixel
// shaders in src/render/reflector.cpp, src/render/distortion.cpp,
// src/render/skinned_shader.cpp and src/screen/ripple.cpp.
#include "disc_picture.h"
#include "app/draws.h"
#include "camera/view.h"
#include "camera/water.h"
#include "game/play.h"
#include "graphics_memory.h"
#include "lighting/fog.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/room.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/matrix_stack.h"
#include "model/file.h"
#include "model/model.h"
#include "model_bindings.h"
#include "render/distortion.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/mesh_pass.h"
#include "render/mirror.h"
#include "render/reflector.h"
#include "render/shader.h"
#include "render/skinned_shader.h"
#include "render/state_cache.h"
#include "render/vertex.h"
#include "render/vertex_draw.h"
#include "render/xpr.h"
#include "screen/buffer.h"
#include "screen/ripple.h"
#include "stage/dock.h"
#include "stage/stage.h"
#include <d3d8.h>
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <numbers>
#include <numeric>
#include <optional>
#include <utility>
#include <vector>

ShaderPair *reflector_pair_screen_acquire();
ShaderPair *reflector_pair_mirror_and_screen_acquire();
void reflector_mirror_states_set(Reflector *reflector);
void mirror_plane_stencil_draw(void *argument);
void mirror_stencil_states_restore();
void screen_small_capture_draw();
void screen_buffers_release();
int dock_pass_texture_clear(DockPass *pass);
int dock_pass_scroll_draw(DockPass *pass);
int dock_pass_texture_copy(DockPass *pass);
extern Dock docks[DOCKS];
extern float skinned_ratio_numerator, skinned_ratio_denominator;

struct DistortionPoint { // as src/stage/set/cave.cpp has it
    Vector position;
    float alpha;
    unsigned char room;
    char pad_15[0xb];
};
extern DistortionPoint cave_distortion_points[];
extern PatchVertex cave_distortion_quad[4];
extern int cave_distortion_point_count;
extern float cave_distortion_scroll_offset;
extern float cave_distortion_offset_u, cave_distortion_offset_v;
int cave_distortion_make(Stage *stage);
void cave_distortion_draw(ModelFile **file);
int cave_distortion_release();
void ripple_draw(Ripple *ripple);
extern D3DSurface *screen_render_target, *screen_depth_buffer;

namespace
{
constexpr unsigned width = 720, height = 480;
using Rgb = std::array<double, 3>;
using Pair = std::array<double, 2>;

constexpr unsigned map_size = 16;
struct Slope {
    int across, down;
};
// Every slope of the map goes over into the next, also from the last texel to
// the first.
Slope slope_at(unsigned x, unsigned y)
{
    const double turn = 2 * 3.14159265358979 / map_size;
    return {int(std::lround(127 * std::sin(turn * x + 0.4))),
            int(std::lround(-110 * std::cos(turn * (x + 2.0 * y))))};
}

// Another map, which is not the first one moved or turned.
Slope other_slope_at(unsigned x, unsigned y)
{
    const auto from = slope_at(y, x);
    return {from.across / 2 - 60, from.down};
}

// The chip interleaves the bits of the column and the row.
unsigned map_place(unsigned x, unsigned y)
{
    unsigned at = 0;
    for (unsigned bit = 0; bit < 4; ++bit) {
        at |= (x >> bit & 1) << 2 * bit | (y >> bit & 1) << (2 * bit + 1);
    }
    return at;
}

constexpr unsigned glass_size = 32;

// A map of slopes, an image of colors and the texture that a mirror draws into,
// in a file as a model brings them.
struct SlopeFile {
    static constexpr unsigned texels = map_size * map_size;
    Pack pack{};
    unsigned sections[2]{offsetof(SlopeFile, meshes), offsetof(SlopeFile, xpr)};
    unsigned info = 0;
    Pack meshes{};
    XPR_HEADER xpr{XPR_MAGIC, sizeof(SlopeFile) - offsetof(SlopeFile, xpr),
                   offsetof(SlopeFile, slopes) - offsetof(SlopeFile, xpr)};
    unsigned block[9]{XPR_BLOCK_MARK, 28, 0, 3};
    unsigned headers[3][5]{
        {D3DCOMMON_TYPE_TEXTURE | 1, 0, 0, 0x04420029 | D3DFMT_V8U8 << 8, 0},
        {D3DCOMMON_TYPE_TEXTURE | 1, sizeof slopes + sizeof smaller, 0,
         0x04410029 | D3DFMT_A8R8G8B8 << 8, 0},
        {D3DCOMMON_TYPE_TEXTURE | 1,
         sizeof slopes + sizeof smaller + sizeof colors, 0,
         0x05510029 | D3DFMT_A8R8G8B8 << 8, 0}};
    unsigned end[3]{~0U};
    signed char slopes[texels][2]; // across and down
    // The bias that the water sets keeps the chip from this level.
    signed char smaller[texels / 4][2]{};
    D3DCOLOR colors[texels];
    D3DCOLOR glass[glass_size * glass_size]; // nothing shows these

    SlopeFile()
    {
        pack.count = 2;
        pack.offsets = offsetof(SlopeFile, sections);
        pack.second_table = offsetof(SlopeFile, info);
        meshes.offsets = meshes.second_table = sizeof meshes;
        for (unsigned y = 0; y < map_size; ++y) {
            for (unsigned x = 0; x < map_size; ++x) {
                const unsigned at = map_place(x, y);
                const auto slope = slope_at(x, y);
                slopes[at][0] = static_cast<signed char>(slope.across);
                slopes[at][1] = static_cast<signed char>(slope.down);
                // Its alpha fades from row to row.
                colors[at] = D3DCOLOR_ARGB(255 - 16 * y, 0, 90, 0);
            }
        }
        std::ranges::fill(glass, D3DCOLOR_ARGB(255, 255, 0, 255));
        bind();
    }
    void bind()
    {
        ngb::bind_model(file(), sizeof *this);
        ngb::model_header(&xpr)->textures = texture(0);
    }
    ~SlopeFile()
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

// The slope at a place of the map, mixed from the four nearest texels.
Pair slope(Pair at)
{
    const double x = at[0] * map_size - 0.5, y = at[1] * map_size - 0.5;
    const double left = std::floor(x), top = std::floor(y);
    Pair mixed{};
    for (unsigned n = 0; n < 4; ++n) {
        const unsigned right = n & 1, low = n >> 1;
        const double share = (right ? x - left : 1 - (x - left)) *
                             (low ? y - top : 1 - (y - top));
        const auto texel = slope_at(unsigned(int(left) + int(right)) % map_size,
                                    unsigned(int(top) + int(low)) % map_size);
        mixed[0] += share * texel.across / 127;
        mixed[1] += share * texel.down / 127;
    }
    return mixed;
}

// The picture under the water gets redder to the right and greener downward.
constexpr double blue = 96;
Rgb ground(double u, double v)
{
    return {255 * u, 255 * v, blue};
}

void draw_ground()
{
    struct Corner {
        float x, y, z, w;
        D3DCOLOR color;
    };
    std::array<Corner, 4> corners;
    for (unsigned i = 0; i < 4; ++i) {
        const bool right = i & 1, low = i & 2;
        // Its first color is on the edge of the first pixel.
        corners[i] = {
            right ? width - 0.5F : -0.5F, low ? height - 0.5F : -0.5F, 1, 1,
            D3DCOLOR_ARGB(255, right ? 255 : 0, low ? 255 : 0, unsigned(blue))};
    }
    render_state_set_cached(D3DRS_ZENABLE, D3DZB_FALSE);
    render_state_set_cached(D3DRS_ZWRITEENABLE, 0);
    render_state_set_cached(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached(D3DRS_ALPHATESTENABLE, 0);
    render_state_set_cached(D3DRS_FOGENABLE, 0);
    render_state_set_cached(D3DRS_SPECULARENABLE, 0);
    render_state_set_cached(D3DRS_LIGHTING, 0);
    render_state_set_cached(D3DRS_CULLMODE, D3DCULL_NONE);
    texture_set_cached(0, nullptr);
    texture_stage_state_set_cached(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
    texture_stage_state_set_cached(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    vertex_shader_set_cached(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    D3DDevice_DrawVerticesUP(D3DPT_TRIANGLESTRIP, 4, corners.data(),
                             sizeof corners[0]);
}

struct SurfaceVertex { // as reflector_bump_declaration has it
    float x, y, z, nx, ny, nz, u, v;
};

// Two triangles that lean away from the camera, in the coordinates of a model
// that is half as large as the world, and moved.
constexpr Vector moved{0.5F, -1, 3, 1};
constexpr std::array<Vector, 4> surface{
    Vector{-3, 1.5F, 13, 1}, Vector{4, 2.5F, 15, 1}, Vector{-2, -1.2F, 4, 1},
    Vector{2.2F, -1, 3.6F, 1}};

Matrix surface_place()
{
    Matrix place{};
    place._11 = place._22 = place._33 = 2;
    place._44 = 1;
    place._41 = moved.x;
    place._42 = moved.y;
    place._43 = moved.z;
    return place;
}

// A corner of the world in the coordinates of the model.
D3DVECTOR corner(unsigned i)
{
    const auto &at = surface[i];
    return {(at.x - moved.x) / 2, (at.y - moved.y) / 2, (at.z - moved.z) / 2};
}

// Draw a strip of a model through these vertices.
template <class Vertex>
void draw_strip(const std::array<Vertex, 4> &vertices,
                int group = DRAW_GROUP_FRAME)
{
    auto *buffer = D3DDevice_CreateVertexBuffer2(sizeof vertices);
    std::memcpy(ngb::graphics_data(buffer, buffer->Data, sizeof vertices),
                vertices.data(), sizeof vertices);
    D3DDevice_SetStreamSource(0, buffer, sizeof vertices[0]);
    std::array<uint16_t, 4> strip;
    std::iota(strip.begin(), strip.end(), uint16_t(0));
    picture_strip(group, strip);
    D3DDevice_SetStreamSource(0, nullptr, 0);
    assert(!D3DResource_Release(buffer));
}

void draw_surface()
{
    std::array<SurfaceVertex, 4> vertices{};
    for (unsigned i = 0; i < 4; ++i) {
        const auto at = corner(i);
        vertices[i].x = at.x;
        vertices[i].y = at.y;
        vertices[i].z = at.z;
        vertices[i].ny = 1;
    }
    draw_strip(vertices);
}

// Where a point of the picture lies in a triangle of the surface. D3D counts
// from the center of the first pixel. The numbers of the corners go evenly over
// the triangle in the world, and not over the picture.
struct Hit {
    std::array<double, 3> part;
    double inside; // the least of the parts in the picture
};
Hit hit(unsigned first, double x, double y)
{
    const auto &lens = camera_matrices.projection;
    std::array<Pair, 3> at;
    for (unsigned i = 0; i < 3; ++i) {
        const auto &p = surface[first + i];
        at[i] = {(1 + p.x * lens._11 / p.z) * width / 2,
                 (1 - p.y * lens._22 / p.z) * height / 2};
    }
    auto side = [&](const Pair &a, const Pair &b) {
        return (b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0]);
    };
    std::array<double, 3> part{side(at[1], at[2]), side(at[2], at[0]),
                               side(at[0], at[1])};
    const double area = part[0] + part[1] + part[2];
    Hit found{};
    double sum = 0;
    found.inside = 1;
    for (unsigned i = 0; i < 3; ++i) {
        part[i] /= area;
        found.inside = std::fmin(found.inside, part[i]);
        found.part[i] = part[i] / surface[first + i].z;
        sum += found.part[i];
    }
    for (auto &each : found.part) {
        each /= sum;
    }
    return found;
}

// The water of the test. Its second matrix is the one for the copy.
struct Water {
    Reflector reflector{};
    int textures[1]{0};

    explicit Water(SlopeFile &file)
    {
        reflector.file = file.file();
        reflector.mirror_id = REFLECTOR_NO_MIRROR;
        reflector.kind = REFLECTOR_BUMP_SCREEN;
        reflector.stage_3_texture = REFLECTOR_NO_TEXTURE;
        reflector.texture_count = 1;
        reflector.textures = textures;
        reflector.constant_c112 = {1.1F, 0.35F, 0, 0};
        for (auto &bump : reflector.bumps) {
            bump = matrix_base;
        }
        auto &bump = reflector.bumps[1];
        bump.m[0] = -0.2F;
        bump.m[1] = 0.09F;
        bump.m[4] = -0.06F;
        bump.m[5] = -0.16F;
    }
};

// What the program and the combiners make of a pixel of one triangle.
Rgb bent(const Water &water, const Fog *fog, unsigned first, const Hit &hit)
{
    const auto &lens = camera_matrices.projection;
    const auto &scale = water.reflector.constant_c112;
    Pair map{}, shown{};
    double away = 0;
    for (unsigned i = 0; i < 3; ++i) {
        const auto &p = surface[first + i];
        const double part = hit.part[i];
        map[0] += part * (double(p.x) * scale.x + scale.y);
        map[1] += part * (double(p.z) * scale.x + scale.y);
        // The program divides by the depth at each corner.
        shown[0] += part * (1 + p.x * lens._11 / p.z) / 2;
        shown[1] += part * (1 - p.y * lens._22 / p.z) / 2;
        away += part * p.z;
    }
    const auto by = slope(map);
    const auto &m = water.reflector.bumps[1].m;
    const double u = shown[0] - m[0] * by[0] - m[4] * by[1];
    const double v = shown[1] - m[1] * by[0] - m[5] * by[1];
    constexpr double edge = 0.5 / 256; // the center of the copy's last texel
    auto color =
        ground(std::clamp(u, edge, 1 - edge), std::clamp(v, edge, 1 - edge));
    if (fog) {
        const double share =
            std::clamp((away - fog->end) / (fog->start - fog->end), 0.0, 1.0);
        for (unsigned n = 0; n < 3; ++n) {
            color[n] = share * color[n] + (1 - share) * fog->color[n];
        }
    }
    return color;
}

// Compare a picture with what color gives for each pixel of the surface. It
// leaves out a pixel on an edge, and one that color has no answer for. The
// picture has to be whole but for draws left out under one name.
bool shows_at(const char *name,
              const std::function<std::optional<Rgb>(
                  unsigned, const Hit &, unsigned, unsigned)> &color,
              const char *without = nullptr)
{
    const auto lost = picture_untranslated();
    const auto pixels = frame_pixels(picture_take(), NGB_SHADER_DIRECTORY);
    unsigned wrong = 0, covered = 0;
    double most = 0;
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width; ++x) {
            const Hit hits[]{hit(0, x, y), hit(1, x, y)};
            constexpr double margin = 0.004;
            std::optional<Rgb> want =
                ground((x + 0.5) / width, (y + 0.5) / height);
            bool edge = false, on = false;
            for (unsigned first = 0; first < 2; ++first) {
                if (hits[first].inside > margin) {
                    want = color(first, hits[first], x, y);
                    on = true;
                }
                edge |= std::fabs(hits[first].inside) <= margin;
            }
            if (!want || (edge && !on)) {
                continue;
            }
            covered += on;
            const auto *p = &pixels[(size_t(y) * width + x) * 4];
            double off = 0;
            for (unsigned n = 0; n < 3; ++n) {
                off = std::fmax(off, std::fabs(p[n] - (*want)[n]));
            }
            most = std::fmax(most, off);
            wrong += off > 2;
        }
    }
    std::printf("%s, %u pixels differ, %u covered, at most %.2f off%s%s\n",
                name, wrong, covered, most, lost.empty() ? "" : ", left out ",
                lost.empty() ? "" : std::string(lost.begin()->first).c_str());
    std::fflush(stdout);
    return !wrong && covered > 20000 &&
           (without ? lost.size() == 1 && lost.count(without) : lost.empty());
}

bool shows(
    const char *name,
    const std::function<std::optional<Rgb>(unsigned, const Hit &)> &color)
{
    return shows_at(name, [&](unsigned first, const Hit &hit, unsigned,
                              unsigned) { return color(first, hit); });
}

void unchanged()
{
}

// Begin a picture of the ground, with the copy of it, and leave the states as
// the pass of a mesh does.
void begin(const char *name, bool copied = true,
           const std::function<void()> &first = unchanged)
{
    picture_frame(name, 0xff000000);
    first();
    render_state_set_cached(D3DRS_VERTEXBLEND, D3DVBF_DISABLE);
    draw_ground();
    if (copied) {
        screen_small_capture_draw();
    }
    transform_set(D3DTS_VIEW, &camera_matrices.view);
    transform_set(D3DTS_PROJECTION, &camera_matrices.projection);
    __declspec(align(16)) static const Matrix place = surface_place();
    transform_set_cached(D3DTS_WORLD, &place);
    render_state_set_cached(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached(D3DRS_ZWRITEENABLE, 1);
    render_state_set_cached(D3DRS_STENCILENABLE, 0);
}

// Take the copy of the ground and draw the water over the ground.
void draw_water(const char *name, Water &water, const ShaderPair &pair,
                const std::function<void()> &change = unchanged,
                bool copied = true,
                const std::function<void()> &first = unchanged)
{
    begin(name, copied, first);
    // The last model's fog. The water keeps it for the next.
    render_state_set_cached(D3DRS_FOGTABLEMODE, D3DFOG_LINEAR);
    fog_states_save();
    vertex_shader_set_cached(pair.vertex_shader);
    pixel_shader_set_cached(pair.pixel_shader);
    reflector_bump_states_set(&water.reflector);
    change();
    draw_surface();
    reflector_bump_states_restore();
    vertex_shader_set_cached(0);
    render_state_set_cached(D3DRS_FOGENABLE, 0);
    render_state_set_cached(D3DRS_SPECULARENABLE, 0);
    transform_set_cached(D3DTS_WORLD, &matrix_base);
}

// Whether the picture goes without the water and says why.
bool left_out(const char *why, Water &water, const ShaderPair &pair,
              const std::function<void()> &change = unchanged,
              bool copied = true)
{
    draw_water(why, water, pair, change, copied);
    const auto names = picture_untranslated();
    picture_take();
    const bool named = names.size() == 1 && names.count(why);
    std::printf("Water left out for %s, %s\n",
                names.empty() ? "nothing"
                              : std::string(names.begin()->first).c_str(),
                named ? "as it should be" : why);
    std::fflush(stdout);
    return named;
}
} // namespace

namespace
{
struct RippleVertex { // as distortion_vertex_shader_load has it
    D3DVECTOR at;
    D3DCOLOR color;
    float u, v, more[4];
};
constexpr std::array<Pair, 4> ripple_places{Pair{0.1, 0.2}, Pair{1.3, 0.1},
                                            Pair{0.3, 1.4}, Pair{1.2, 1.1}};
constexpr std::array<unsigned, 4> ripple_alphas{255, 90, 200, 20};

// A map in a texture that the game makes at the start and writes itself, as
// ripple_texture_create does.
struct MadeMap {
    D3DTexture *texture = nullptr;

    MadeMap()
    {
        assert(
            !device_create_texture(map_size, map_size, D3DFMT_V8U8, &texture));
    }
    ~MadeMap()
    {
        texture_set_cached(0, nullptr);
        [[maybe_unused]] const auto left = D3DResource_Release(texture);
        assert(!left);
    }
    void write(Slope slope_of(unsigned, unsigned))
    {
        signed char texels[map_size * map_size][2];
        for (unsigned y = 0; y < map_size; ++y) {
            for (unsigned x = 0; x < map_size; ++x) {
                const auto slope = slope_of(x, y);
                auto *texel = texels[map_place(x, y)];
                texel[0] = static_cast<signed char>(slope.across);
                texel[1] = static_cast<signed char>(slope.down);
            }
        }
        std::memcpy(ngb::graphics_data(texture, texture->Data, sizeof texels),
                    texels, sizeof texels);
    }
};

void begin_ripple(const char *name, bool copied = true)
{
    begin(name, copied);
    render_state_set_cached(D3DRS_ZWRITEENABLE, 0);
    render_state_set_cached(D3DRS_ALPHAREF, 0);
    render_state_set_cached(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
    // The shader takes no fog, whatever the map has.
    render_state_set_cached(D3DRS_FOGENABLE, 1);
    render_state_set_cached(D3DRS_FOGTABLEMODE, D3DFOG_LINEAR);
    render_state_set_cached(D3DRS_FOGSTART, float_bits(1));
    render_state_set_cached(D3DRS_FOGEND, float_bits(5));
    blend_mode_set(BLEND_MODE_ALPHA);
    for (const unsigned stage : {0, 1, 2}) {
        texture_stage_state_set_cached(stage, D3DTSS_ADDRESSU,
                                       D3DTADDRESS_WRAP);
        texture_stage_state_set_cached(stage, D3DTSS_ADDRESSV,
                                       D3DTADDRESS_WRAP);
        D3DDevice_SetTextureStageState(stage, D3DTSS_MIPFILTER, D3DTEXF_NONE);
        D3DDevice_SetTextureStageState(stage, D3DTSS_MIPMAPLODBIAS, 0);
    }
}

void end_ripple()
{
    vertex_shader_set_cached(0);
    texture_set_cached(2, nullptr);
    render_state_set_cached(D3DRS_FOGENABLE, 0);
    render_state_set_cached(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached(D3DRS_ALPHATESTENABLE, 0);
    transform_set_cached(D3DTS_WORLD, &matrix_base);
}

void draw_ripple(const char *name, D3DTexture *map, D3DTexture *mask,
                 Distortion &ripple)
{
    begin_ripple(name);
    texture_set_cached(0, map);
    texture_set_cached(2, mask);
    distortion_draw(&ripple);
    std::array<RippleVertex, 4> vertices{};
    for (unsigned i = 0; i < 4; ++i) {
        auto &v = vertices[i];
        v.at = corner(i);
        v.color = D3DCOLOR_ARGB(ripple_alphas[i], 10, 20, 30);
        v.u = float(ripple_places[i][0]);
        v.v = float(ripple_places[i][1]);
    }
    draw_strip(vertices);
    distortion_end(nullptr);
    end_ripple();
}

// The texel of the map at a place. The chip takes the nearest one, so a place
// between two could be either.
std::optional<std::array<unsigned, 2>> map_texel(const Pair &map)
{
    std::array<unsigned, 2> texel;
    for (unsigned n = 0; n < 2; ++n) {
        const double at = map[n] * map_size;
        if (std::fabs(at - std::round(at)) < 0.02) {
            return {};
        }
        texel[n] = unsigned(std::floor(at)) % map_size;
    }
    return texel;
}

// What the ripple's programs and combiners make of a pixel over the ground.
std::optional<Rgb> rippled(const Distortion &ripple,
                           Slope slope_of(unsigned, unsigned), unsigned first,
                           const Hit &hit)
{
    const auto &lens = camera_matrices.projection;
    Pair map{}, shown{}, seen{};
    double alpha = 0, away = 0;
    for (unsigned i = 0; i < 3; ++i) {
        const auto &p = surface[first + i];
        const double part = hit.part[i];
        const Pair at{(1 + p.x * lens._11 / p.z) / 2,
                      (1 - p.y * lens._22 / p.z) / 2};
        for (unsigned n = 0; n < 2; ++n) {
            map[n] += part * ripple_places[first + i][n];
            shown[n] += part * at[n];
            seen[n] += part * p.z * at[n];
        }
        away += part * p.z;
        alpha += part * ripple_alphas[first + i] / 255;
    }
    const auto texel = map_texel(map);
    if (!texel) {
        return {};
    }
    const auto by = slope_of((*texel)[0], (*texel)[1]);
    const auto &m = ripple.bump;
    const double u = shown[0] + (m[0] * by.across + m[2] * by.down) / 127;
    const double v = shown[1] + (m[1] * by.across + m[3] * by.down) / 127;
    if (!ripple.two_stages) {
        // The mask fades by 16 from row to row, and mixes the nearest two.
        const double row = map[1] * map_size - 0.5, top = std::floor(row);
        auto of = [](double at) {
            return 255 - 16 * (int(at) % int(map_size));
        };
        alpha = std::lerp(of(top), of(top + 1), row - top) / 255;
    }
    alpha *= std::floor(ripple.alpha * 255) / 255;
    constexpr double edge = 0.5 / 256;
    const auto bent =
        ground(std::clamp(u, edge, 1 - edge), std::clamp(v, edge, 1 - edge));
    // Unlike the program's place, the pixel's own goes evenly over the picture.
    auto color =
        ground(seen[0] / away + 0.5 / width, seen[1] / away + 0.5 / height);
    for (unsigned n = 0; n < 3; ++n) {
        color[n] = bent[n] * alpha + color[n] * (1 - alpha);
    }
    return color;
}

bool ripples_drawn(SlopeFile &file)
{
    distortions_init();
    Distortion ripple{0.8F, {0.2F, -0.05F, 0.08F, 0.15F}, 0};
    bool right = true;
    for (const auto *name :
         {"Ripple with a mask", "Ripple with fading corners"}) {
        draw_ripple(name, file.texture(0), file.texture(1), ripple);
        right &= shows(name, [&](unsigned first, const Hit &hit) {
            return rippled(ripple, slope_at, first, hit);
        });
        ripple.two_stages = 1;
    }

    // The game makes the maps of the rings around a drop itself.
    MadeMap made;
    constexpr auto *unwritten = "Ripple with a map that nobody wrote";
    draw_ripple(unwritten, made.texture, nullptr, ripple);
    right &= picture_untranslated().contains("image that no file has");
    picture_take();
    for (const auto &[name, slope_of] :
         {std::pair{"Ripple with a map of the game's own", slope_at},
          std::pair{"Ripple with that map written again", other_slope_at}}) {
        made.write(slope_of);
        draw_ripple(name, made.texture, nullptr, ripple);
        right &= shows(name, [&](unsigned first, const Hit &hit) {
            return rippled(ripple, slope_of, first, hit);
        });
    }
    return right;
}

// What a shock wave is made of. Its strip has the places and colors of
// ripple_strip_vertices.
struct WaveCorner {
    Pair at; // in the picture
    double away;
    Pair map, shown;
    double alpha;
};
using Wave = std::array<WaveCorner, RIPPLE_STRIP_VERTICES>;

Wave wave_corners(const Ripple &ripple)
{
    const auto &lens = camera_matrices.projection;
    const auto &m = ripple.matrix;
    const double faded = std::fmin(3.0 * ripple.steps_left / 120, 1);
    Wave wave;
    for (unsigned i = 0; i < wave.size(); ++i) {
        const auto &from = ripple_strip_vertices[i];
        const auto to = [&](float by_x, float by_y, float by_z, float by) {
            return double(from.x) * by_x + double(from.y) * by_y +
                   double(from.z) * by_z + by;
        };
        const double x = to(m._11, m._21, m._31, m._41) * lens._11;
        const double y = to(m._12, m._22, m._32, m._42) * lens._22;
        const double z = to(m._13, m._23, m._33, m._43);
        // ripple_strip_project divides by this instead of the depth.
        const double near = camera.view_near + z * lens._33 + lens._43;
        wave[i] = {{(1 + x / z) * width / 2, (1 - y / z) * height / 2},
                   z,
                   {from.u, from.v},
                   {(1 + x / near) / 2, (1 - y / near) / 2},
                   std::floor((from.color & 255) * faded) / 255};
    }
    return wave;
}

// What the combiners make of a pixel, or nothing where that is not certain.
std::optional<Rgb> waved(const Ripple &ripple, const Wave &wave, double x,
                         double y, bool &on)
{
    const auto behind = ground((x + 0.5) / width, (y + 0.5) / height);
    on = false;
    for (unsigned first = 0; first + 2 < wave.size(); ++first) {
        const auto *corners = &wave[first];
        auto side = [&](const Pair &a, const Pair &b) {
            return (b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0]);
        };
        std::array<double, 3> part{side(corners[1].at, corners[2].at),
                                   side(corners[2].at, corners[0].at),
                                   side(corners[0].at, corners[1].at)};
        const double area = part[0] + part[1] + part[2];
        if (std::fabs(area) < 1) {
            continue; // it joins two columns of the strip
        }
        for (auto &each : part) {
            each /= area;
        }
        const double least = *std::ranges::min_element(part);
        if (std::fabs(least) < 0.01) {
            return {};
        }
        if (least < 0) {
            continue;
        }
        on = true;
        double sum = 0;
        for (unsigned i = 0; i < 3; ++i) {
            part[i] /= corners[i].away;
            sum += part[i];
        }
        Pair map{}, shown{};
        double alpha = 0;
        for (unsigned i = 0; i < 3; ++i) {
            const double share = part[i] / sum;
            for (unsigned n = 0; n < 2; ++n) {
                map[n] += share * corners[i].map[n];
                shown[n] += share * corners[i].shown[n];
            }
            alpha += share * corners[i].alpha;
        }
        const auto texel = map_texel(map);
        if (!texel) {
            return {};
        }
        const auto by = slope_at((*texel)[0], (*texel)[1]);
        const double reach = 0.1 * ripple.steps_left / 120 / 127;
        constexpr double edge = 0.5 / 256;
        auto color =
            ground(std::clamp(shown[0] + reach * by.across, edge, 1 - edge),
                   std::clamp(shown[1] + reach * by.down, edge, 1 - edge));
        for (unsigned n = 0; n < 3; ++n) {
            color[n] = std::lerp(behind[n], color[n], alpha);
        }
        return color;
    }
    return behind;
}

bool wave_shown(const char *name, const Ripple &ripple,
                std::span<const ngb::frame::Frame> turns, bool whole)
{
    const auto pixels = frame_pixels(turns, NGB_SHADER_DIRECTORY);
    const auto wave = wave_corners(ripple);
    unsigned wrong = 0, covered = 0;
    double most = 0;
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width; ++x) {
            bool on = false;
            const auto want = waved(ripple, wave, x, y, on);
            if (!want) {
                continue;
            }
            covered += on;
            const auto *p = &pixels[(size_t(y) * width + x) * 4];
            double off = 0;
            for (unsigned n = 0; n < 3; ++n) {
                off = std::fmax(off, std::fabs(p[n] - (*want)[n]));
            }
            most = std::fmax(most, off);
            wrong += off > 2;
        }
    }
    std::printf("%s, %u pixels differ, %u covered, at most %.2f off%s\n", name,
                wrong, covered, most, whole ? "" : ", not whole");
    std::fflush(stdout);
    return !wrong && covered > 20000 && whole;
}

// The game draws a shock wave as plain vertices with a pixel shader.
bool waves_drawn()
{
    MadeMap map;
    map.write(slope_at);
    ripples_init();
    std::array<D3DTexture *, RIPPLE_TEXTURES> own;
    std::ranges::copy(ripple_textures, own.begin());
    std::ranges::fill(ripple_textures, map.texture);
    auto &ripple = screen_ripples[0];
    ripple.matrix = matrix_base;
    ripple.matrix._11 = 2.4F;
    ripple.matrix._12 = 0.4F;
    ripple.matrix._13 = 0.7F;
    ripple.matrix._21 = -0.3F;
    ripple.matrix._22 = 1.9F;
    ripple.matrix._23 = 1.6F;
    ripple.matrix._41 = 0.3F;
    ripple.matrix._42 = 0.1F;
    ripple.matrix._43 = 7;
    const auto draw = [&](const char *name, int steps_left, bool copied) {
        ripple.steps_left = steps_left;
        begin_ripple(name, copied);
        texture_set_cached(3, nullptr);
        ripple_draw(&ripple);
        end_ripple();
        return picture_untranslated();
    };
    std::vector<ngb::frame::Frame> turns;
    bool right = true;
    const auto show = [&](const char *name, int steps_left, bool copied) {
        const bool whole = draw(name, steps_left, copied).empty();
        turns.push_back(picture_take());
        right &= wave_shown(name, ripple, turns, whole);
    };
    show("Shock wave", RIPPLE_SHORT_STEPS, true);
    show("Shock wave that fades", 20, true);
    show("Shock wave over the copy of the turn before", RIPPLE_SHORT_STEPS,
         false);

    // The game draws none into a copy of the screen.
    begin_ripple("Shock wave in a copy");
    auto *level = D3DTexture_GetSurfaceLevel2(screen_buffers[1].texture, 0);
    D3DDevice_SetRenderTarget(level, nullptr);
    ripple_draw(&ripple);
    D3DDevice_SetRenderTarget(screen_render_target, screen_depth_buffer);
    D3DResource_Release(level);
    end_ripple();
    right &=
        picture_untranslated().contains("shader over a copy of the screen");
    picture_take();

    begin_device_frame();
    right &= draw("Shock wave without a copy", 20, false)
                 .contains("image of the screen in the world");
    picture_take();

    std::ranges::copy(own, ripple_textures);
    ripple.steps_left = RIPPLE_FREE;
    return right;
}
} // namespace

namespace
{
// One matrix for each weight of a vertex. They differ, and so do the normals
// they give, but every corner lands where the surface has it.
struct Bone {
    std::array<double, 3> scale, at;
};
constexpr std::array<Bone, 3> bones{Bone{{2, 2, 2}, {0.5, -1, 3}},
                                    Bone{{1, 1.5, 0.5}, {-0.5, 0.25, 1}},
                                    Bone{{0.5, 1, 1.5}, {0.25, 0.5, -1}}};
constexpr std::array<std::array<double, 2>, 4> weights{
    std::array{0.25, 0.5}, std::array{0.75, 0.125}, std::array{0.5, 0.25},
    std::array{1.0, 0.0}};
constexpr std::array<std::array<double, 3>, 4> normals{
    std::array{0.3, 0.1, -0.4}, std::array{-0.25, 0.2, -0.35},
    std::array{0.1, -0.3, -0.45}, std::array{0.2, 0.15, -0.5}};

// The shares of the matrices at a corner of a mesh with so many weights. The
// last matrix takes what the weights leave.
std::array<double, 3> shares(unsigned count, unsigned corner)
{
    std::array<double, 3> of{};
    double left = 1;
    for (unsigned i = 0; i < count; ++i) {
        of[i] = weights[corner][i];
        left -= of[i];
    }
    of[count] = left;
    return of;
}

double mixed(const std::array<double, 3> &of, std::array<double, 3> Bone::*part,
             unsigned axis)
{
    double sum = 0;
    for (unsigned i = 0; i < bones.size(); ++i) {
        sum += of[i] * (bones[i].*part)[axis];
    }
    return sum;
}

// A fog lies over the hidden units that starts in front of the eye, where it
// does not reach the distance of 0 that the programs give, or behind it.
constexpr std::array<float, 3> fog_starts{1, -3, 1};
constexpr float fog_end = 5;
constexpr Rgb fog_color{20, 200, 230};

template <unsigned count> void draw_hidden_unit(const char *name)
{
    // As skinned_shader_pair_make has it: a place, the weights, a normal and
    // coordinates.
    constexpr unsigned weight = 3, normal = weight + count;
    using Vertex = std::array<float, normal + 5>;
    begin(name);
    __declspec(align(16)) static std::array<Matrix, 3> worlds;
    for (unsigned i = 0; i < bones.size(); ++i) {
        auto &m = worlds[i] = matrix_base;
        m._11 = float(bones[i].scale[0]);
        m._22 = float(bones[i].scale[1]);
        m._33 = float(bones[i].scale[2]);
        m._41 = float(bones[i].at[0]);
        m._42 = float(bones[i].at[1]);
        m._43 = float(bones[i].at[2]);
        transform_set_cached(D3DTRANSFORMSTATETYPE(D3DTS_WORLD + i), &m);
    }
    texture_stage_combiner_set(0, COMBINER_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    render_state_set_cached(D3DRS_FOGENABLE, 1);
    render_state_set_cached(D3DRS_FOGTABLEMODE, D3DFOG_LINEAR);
    render_state_set_cached(D3DRS_FOGSTART, float_bits(fog_starts[count]));
    render_state_set_cached(D3DRS_FOGEND, float_bits(fog_end));
    render_state_set_cached(D3DRS_FOGCOLOR,
                            D3DCOLOR_ARGB(255, unsigned(fog_color[0]),
                                          unsigned(fog_color[1]),
                                          unsigned(fog_color[2])));
    constexpr std::array set{skinned_states_set_unweighted,
                             skinned_states_set_one_weight,
                             skinned_states_set_two_weights};
    const std::array pairs{skinned_pair_unweighted, skinned_pair_one_weight,
                           skinned_pair_two_weights};
    set[count](nullptr);
    vertex_shader_set_cached(pairs[count]->vertex_shader);
    std::array<Vertex, 4> vertices{};
    for (unsigned i = 0; i < 4; ++i) {
        const auto of = shares(count, i);
        const std::array to{surface[i].x, surface[i].y, surface[i].z};
        for (unsigned axis = 0; axis < 3; ++axis) {
            vertices[i][axis] = float((to[axis] - mixed(of, &Bone::at, axis)) /
                                      mixed(of, &Bone::scale, axis));
            vertices[i][normal + axis] = float(normals[i][axis]);
        }
        for (unsigned n = 0; n < count; ++n) {
            vertices[i][weight + n] = float(weights[i][n]);
        }
    }
    draw_strip(vertices);
    vertex_shader_set_cached(0);
    render_state_set_cached(D3DRS_FOGENABLE, 0);
    transform_set_cached(D3DTS_WORLD, &matrix_base);
}

// The programs break the line of sight at the surface as glass would, and take
// the screen's copy where the broken line would meet it. A weighted normal
// brings its z along as its w, which the chip then divides by at each pixel.
Rgb refracted(unsigned count, unsigned first, const Hit &hit)
{
    const auto &lens = camera_matrices.projection;
    const double ratio = skinned_ratio_numerator / skinned_ratio_denominator;
    std::array<double, 3> place{};
    for (unsigned i = 0; i < 3; ++i) {
        const auto of = shares(count, first + i);
        std::array<double, 3> normal;
        for (unsigned axis = 0; axis < 3; ++axis) {
            normal[axis] =
                normals[first + i][axis] * mixed(of, &Bone::scale, axis);
        }
        const double facing = -normal[2];
        const double bend =
            std::sqrt(std::fabs(ratio * ratio + facing * facing - 1)) - facing;
        const auto &p = surface[first + i];
        const double x = p.x * lens._11 - normal[0] * bend / ratio;
        const double y = p.y * lens._22 - normal[1] * bend / ratio;
        const double w = p.z - (count ? normal[2] * bend / ratio : 0);
        place[0] += hit.part[i] * (x / p.z + 1) / 2;
        place[1] += hit.part[i] * (1 - y / p.z) / 2;
        place[2] += hit.part[i] * (w / p.z + 1) / 2;
    }
    constexpr double edge = 0.5 / 256;
    auto color = ground(std::clamp(place[0] / place[2], edge, 1 - edge),
                        std::clamp(place[1] / place[2], edge, 1 - edge));
    const double clear =
        std::fmin(fog_end / (fog_end - fog_starts[count]), 1.0);
    for (unsigned n = 0; n < 3; ++n) {
        color[n] = std::lerp(fog_color[n], color[n], clear);
    }
    return color;
}

bool hidden_units_drawn()
{
    skinned_shaders_init();
    // So the test needs no number of the game's.
    const auto above = std::exchange(skinned_ratio_numerator, 1.0F);
    const auto below = std::exchange(skinned_ratio_denominator, 1.25F);
    bool right = true;
    auto check = [&]<unsigned count>(const char *name) {
        draw_hidden_unit<count>(name);
        right &= shows(name, [](unsigned first, const Hit &hit) {
            return refracted(count, first, hit);
        });
    };
    check.template operator()<0>("Hidden unit without weights");
    check.template operator()<1>("Hidden unit with a weight");
    check.template operator()<2>("Hidden unit with two weights");
    skinned_ratio_numerator = above;
    skinned_ratio_denominator = below;
    return right;
}
} // namespace

namespace
{
constexpr unsigned warp_width = 512, warp_height = 256, noise_size = 128,
                   shape_size = 16;
constexpr Rgb unswept{250, 10, 60};

// The place of a texel among the interleaved bits of its column and row, as far
// as the smaller side has them.
unsigned interleaved(unsigned x, unsigned y, unsigned bits)
{
    unsigned at = 0;
    for (unsigned bit = 0; bit < bits; ++bit) {
        at |= (x >> bit & 1) << 2 * bit | (y >> bit & 1) << (2 * bit + 1);
    }
    return at;
}

// The model of a cave with the three textures that its haze takes.
struct CaveFile {
    static constexpr unsigned textures = 11;
    Pack pack{};
    unsigned sections[2]{offsetof(CaveFile, meshes), offsetof(CaveFile, xpr)};
    unsigned info = 0;
    Pack meshes{};
    XPR_HEADER xpr{XPR_MAGIC, sizeof(CaveFile) - offsetof(CaveFile, xpr),
                   offsetof(CaveFile, warp) - offsetof(CaveFile, xpr)};
    unsigned block[9]{XPR_BLOCK_MARK, 28, 0, textures};
    unsigned headers[textures][5];
    unsigned end[3]{~0U};
    D3DCOLOR warp[warp_width * warp_height];
    D3DCOLOR noise[noise_size * noise_size];
    D3DCOLOR shape[shape_size * shape_size];

    CaveFile()
    {
        pack.count = 2;
        pack.offsets = offsetof(CaveFile, sections);
        pack.second_table = offsetof(CaveFile, info);
        meshes.offsets = meshes.second_table = sizeof meshes;
        auto header = [&](unsigned index, unsigned data, unsigned size) {
            const unsigned words[5]{D3DCOMMON_TYPE_TEXTURE | 1, data, 0,
                                    size | 0x10029 | D3DFMT_A8R8G8B8 << 8, 0};
            std::ranges::copy(words, headers[index]);
        };
        for (unsigned i = 0; i < textures; ++i) {
            header(i, sizeof warp + sizeof noise, 0x04400000);
        }
        header(8, 0, 0x08900000);
        header(9, sizeof warp, 0x07700000);
        std::ranges::fill(warp, D3DCOLOR_ARGB(255, unsigned(unswept[0]),
                                              unsigned(unswept[1]),
                                              unsigned(unswept[2])));
        for (unsigned y = 0; y < shape_size; ++y) {
            for (unsigned x = 0; x < shape_size; ++x) {
                shape[interleaved(x, y, 4)] =
                    D3DCOLOR_ARGB(shape_alpha(x, y), 1, 2, 3);
            }
        }
        ngb::bind_model(file(), sizeof *this);
        ngb::model_header(&xpr)->textures =
            reinterpret_cast<D3DTexture *>(headers[0]);
    }
    ~CaveFile()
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
    static unsigned shape_alpha(unsigned x, unsigned y)
    {
        return 10 * x + 5 * y;
    }
};

// Mix the four texels around a place that counts texels, where texel gives
// each.
template <class Texel> Rgb mixed_texels(double x, double y, Texel texel)
{
    x -= 0.5;
    y -= 0.5;
    const double left = std::floor(x), top = std::floor(y);
    Rgb sum{};
    for (unsigned n = 0; n < 4; ++n) {
        const int right = n & 1, low = n >> 1;
        const double share = (right ? x - left : 1 - (x - left)) *
                             (low ? y - top : 1 - (y - top));
        const Rgb each = texel(int(left) + right, int(top) + low);
        for (unsigned i = 0; i < 3; ++i) {
            sum[i] += share * each[i];
        }
    }
    return sum;
}

// What cave_distortion_program puts into a texel of its texture. The quad ends
// a texel short on the right and below, and holds the screen upside down.
Rgb warped(const CaveFile &file, double scroll, int column, int row)
{
    column = std::clamp(column, 0, int(warp_width) - 1);
    row = std::clamp(row, 0, int(warp_height) - 1);
    if (column == warp_width - 1 || row == warp_height - 1) {
        return unswept;
    }
    const double x = (column + 0.5) / (warp_width - 1);
    const double y = 1 - (row + 0.5) / (warp_height - 1);
    const auto noise = mixed_texels(
        WARP_NOISE_SPAN * x * noise_size,
        (scroll + WARP_NOISE_SPAN * y) * noise_size, [&](int u, int v) {
            const auto texel = file.noise[interleaved(
                unsigned(u) % noise_size, unsigned(v) % noise_size, 7)];
            return Rgb{double(texel >> 16 & 255), double(texel >> 8 & 255),
                       double(texel & 255)};
        });
    std::array<double, 3> push;
    for (unsigned i = 0; i < 3; ++i) {
        push[i] = std::fmax((noise[i] - 128) / 127, -1);
    }
    const double to_x = WARP_REACH_ACROSS * push[0] / width + x * push[2];
    const double to_y = WARP_REACH_DOWN * push[1] / height + y * push[2];
    return ground(std::clamp(to_x, 0.5 / width, 1 - 0.5 / width),
                  std::clamp(to_y, 0.5 / height, 1 - 0.5 / height));
}

bool haze_drawn()
{
    const auto owned = std::make_unique<CaveFile>();
    auto &file = *owned;
    Model model{};
    model.file = file.file();
    const auto stage = std::make_unique<Stage>();
    stage->model = &model;
    assert(!cave_distortion_make(stage.get()));
    // Waves that move the picture much further than the game's noise does, and
    // past its left and upper edges.
    for (unsigned y = 0; y < noise_size; ++y) {
        for (unsigned x = 0; x < noise_size; ++x) {
            auto wave = [](unsigned at, unsigned from) {
                const double turn =
                    2 * std::numbers::pi * (at + from) / noise_size;
                return unsigned(std::lround(128 + 120 * std::sin(turn)));
            };
            file.noise[interleaved(x, y, 7)] = D3DCOLOR_ARGB(
                255, wave(x, 80), wave(y, 80), 160 + wave(x + y, 80) / 3);
        }
    }

    // One patch in front of the camera is larger than the screen.
    constexpr float away = 8, half = 9;
    constexpr double opacity = 204;
    const auto count = std::exchange(cave_distortion_point_count, 1);
    const auto point = cave_distortion_points[0];
    cave_distortion_points[0].position = {0, 0, away, 1};
    cave_distortion_points[0].alpha = float(opacity / 255);
    constexpr unsigned char room = 3;
    cave_distortion_points[0].room = room;
    const auto room_before = rooms[room].state;
    rooms[room].state = ROOM_PLACED;
    const auto stage_before = std::exchange(room_stages[room], 7);
    const auto id = std::exchange(stages[0].id, 7);
    const auto used = std::exchange(stages[0].used, 1);
    auto &frame = map_frames[map_frame_current].to_world;
    const auto frame_before = std::exchange(frame, matrix_base);
    const auto camera_before =
        std::exchange(camera.position, Vector{0, 0, 0, 1});
    const auto quad = std::to_array(cave_distortion_quad);
    for (unsigned i = 0; i < 4; ++i) {
        const float x = i & 1 ? 1 : -1, y = i >> 1 ? -1 : 1;
        cave_distortion_quad[i] = {
            {half * x, half * y, 0}, {}, (1 + x) / 2, (1 - y) / 2};
    }

    begin("Haze");
    render_state_set_cached(D3DRS_FOGENABLE, 0);
    for (unsigned i = 0; i < 3; ++i) {
        texture_stage_state_set_cached(i, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
        texture_stage_state_set_cached(i, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
        D3DDevice_SetTextureStageState(i, D3DTSS_MIPFILTER, D3DTEXF_NONE);
        D3DDevice_SetTextureStageState(i, D3DTSS_MIPMAPLODBIAS, 0);
        D3DDevice_SetTextureStageState(i, D3DTSS_COLORSIGN, 0);
    }
    auto *model_file = file.file();
    cave_distortion_draw(&model_file);

    std::ranges::copy(quad, cave_distortion_quad);
    camera.position = camera_before;
    frame = frame_before;
    stages[0].used = used;
    stages[0].id = id;
    room_stages[room] = stage_before;
    rooms[room].state = room_before;
    cave_distortion_points[0] = point;
    cave_distortion_point_count = count;

    const auto lost = picture_untranslated();
    const auto pixels = frame_pixels(picture_take(), NGB_SHADER_DIRECTORY);
    const auto &lens = camera_matrices.projection;
    unsigned wrong = 0;
    double most = 0;
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width; ++x) {
            // D3D counts from the center of the first pixel.
            const double across = double(x) / width, down = double(y) / height;
            const auto haze = mixed_texels(
                (across - 0.5 + cave_distortion_offset_u) * warp_width,
                (0.5 - down + cave_distortion_offset_v) * warp_height,
                [&](int column, int row) {
                    return warped(file, cave_distortion_scroll_offset, column,
                                  row);
                });
            // The patch's own coordinates, over all of its image.
            const double u =
                (1 + (2 * across - 1) / lens._11 * away / half) / 2;
            const double v = (1 - (1 - 2 * down) / lens._22 * away / half) / 2;
            const auto shape = mixed_texels(
                u * shape_size, v * shape_size, [](int column, int row) {
                    return Rgb{double(CaveFile::shape_alpha(
                        unsigned(std::clamp(column, 0, int(shape_size) - 1)),
                        unsigned(std::clamp(row, 0, int(shape_size) - 1))))};
                });
            const double alpha =
                std::fmin(2 * shape[0] / 255 * opacity / 255, 1);
            const auto behind = ground((x + 0.5) / width, (y + 0.5) / height);
            const auto *p = &pixels[(size_t(y) * width + x) * 4];
            double off = 0;
            for (unsigned n = 0; n < 3; ++n) {
                off = std::fmax(
                    off,
                    std::fabs(p[n] - std::lerp(behind[n], haze[n], alpha)));
            }
            most = std::fmax(most, off);
            wrong += off > 1.5;
        }
    }
    std::printf("Haze, %u pixels differ, at most %.2f off", wrong, most);
    for (const auto &[name, draws] : lost) {
        std::printf(", left out %s", std::string(name).c_str());
    }
    std::printf("\n");
    std::fflush(stdout);
    cave_distortion_release();
    return !wrong && lost.empty();
}
// The third image has another color in its right half. The normal alone shows
// the left half, and only the slope reaches the right one. Nothing lights the
// draw, so the images and the vertices' specular color give all of a pixel's.
bool bump_drawn()
{
    struct Vertex {
        D3DVECTOR at, normal;
        unsigned specular;
        float u, v;
    };
    SlopeFile file;
    constexpr unsigned short slope = 8 << 10 | 15; // a light of 8 of 63
    for (auto &texel : file.slopes) {
        std::memcpy(texel, &slope, sizeof slope);
    }
    file.headers[0][3] = 0x04420029 | D3DFMT_R6G5B5 << 8;
    for (unsigned at = 0; at < SlopeFile::texels; ++at) {
        const bool right = at >> 6 & 1; // the highest bit of the column
        file.colors[at] = right ? D3DCOLOR_ARGB(255, 100, 50, 0)
                                : D3DCOLOR_ARGB(255, 40, 60, 80);
    }
    ngb::model_bytes_replaced(&file, sizeof file);

    begin("Bump", false);
    texture_set_cached(0, file.texture(1));
    texture_set_cached(1, file.texture(0));
    texture_set_cached(2, file.texture(1));
    for (unsigned i = 0; i < 3; ++i) {
        const auto set = [i](D3DTEXTURESTAGESTATETYPE state, unsigned value) {
            texture_stage_state_set_cached(i, state, value);
        };
        set(D3DTSS_COLOROP, i ? D3DTOP_BLENDTEXTUREALPHA : D3DTOP_SELECTARG1);
        set(D3DTSS_COLORARG1, D3DTA_TEXTURE);
        set(D3DTSS_TEXCOORDINDEX, i == 2 ? D3DTSS_TCI_CAMERASPACENORMAL : 0);
        set(D3DTSS_TEXTURETRANSFORMFLAGS, i == 2 ? D3DTTFF_COUNT2 : 0);
        set(D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
        set(D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
        D3DDevice_SetTextureStageState(i, D3DTSS_MIPFILTER, D3DTEXF_NONE);
    }
    render_state_set_cached(D3DRS_LIGHTING, 0);
    render_state_set_cached(D3DRS_SPECULARENABLE, 1);
    transform_set(D3DTRANSFORMSTATETYPE(D3DTS_TEXTURE0 + 2), &matrix_base);
    bump_pixel_shader_create();
    material_bump_begin(nullptr);
    vertex_shader_set_cached(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_SPECULAR |
                             D3DFVF_TEX1);
    std::array<Vertex, 4> vertices;
    for (unsigned i = 0; i < 4; ++i) {
        // The world is twice as large as the model, also for its normals.
        vertices[i] = {corner(i),
                       {0.125F, 0.25F, 0},
                       D3DCOLOR_ARGB(0, 30, 20, 10),
                       0.25F,
                       0.5F};
    }
    draw_strip(vertices);
    material_bump_end(nullptr);
    render_state_set_cached(D3DRS_SPECULARENABLE, 0);
    render_state_set_cached(D3DRS_LIGHTING, 1);
    for (unsigned i = 1; i < 3; ++i) {
        texture_stage_state_set_cached(i, D3DTSS_COLOROP, D3DTOP_DISABLE);
        texture_stage_state_set_cached(i, D3DTSS_TEXCOORDINDEX, i);
        texture_stage_state_set_cached(i, D3DTSS_TEXTURETRANSFORMFLAGS,
                                       D3DTTFF_DISABLE);
    }
    D3DDevice_SetTextureStageState(2, D3DTSS_MIPMAPLODBIAS, 0);

    const auto lost = picture_untranslated();
    const auto pixels = frame_pixels(picture_take(), NGB_SHADER_DIRECTORY);
    constexpr double light = 4 * 8 / 63.0;
    constexpr Rgb expected{40 + light * 100 + 30, 60 + light * 50 + 20,
                           80 + 10};
    unsigned covered = 0;
    for (size_t at = 0; at < pixels.size(); at += 4) {
        bool same = true;
        for (unsigned n = 0; n < 3; ++n) {
            same &= std::fabs(pixels[at + n] - expected[n]) < 1.5;
        }
        covered += same;
    }
    const bool right = covered > width * height / 10 && lost.empty();
    std::printf("Bump, %u pixels with the third image moved%s\n", covered,
                right ? "" : ", WRONG");
    for (const auto &[name, draws] : lost) {
        std::printf("left out %s\n", std::string(name).c_str());
    }
    return right;
}
} // namespace

namespace
{
// A level mirror below the camera sees two upright walls behind it. The one in
// front has one color and hides the left half of the other, as the mirror has
// it. Under them it sees nothing.
constexpr float mirror_level = -2;
constexpr int mirror_id = 5;
constexpr double front = 5, back = 10;
constexpr double wall_edge = 1.1, wall_foot = -0.5; // in the mirror's picture
using Rgba = std::array<double, 4>;
constexpr Rgba front_color{200, 60, 220, 120};
constexpr D3DCOLOR mirror_ground = D3DCOLOR_ARGB(255, 64, 96, 128);
constexpr Vector mirror_scale{0.5F, 1, 0.25F, 0.4F};
constexpr Rgba nothing_color{32, 96, 32, 102}; // the product of the two

// The color of the wall behind at a place of the mirror's picture, which goes
// from -1 to 1 to the right and up.
Rgba back_color(double x, double y)
{
    return {255 * (x + wall_edge) / (2 * wall_edge),
            255 * (y - wall_foot) / (wall_edge - wall_foot), 40, 255};
}

void draw_wall(double away, double right,
               const std::function<Rgba(double, double)> &color)
{
    struct Corner {
        float x, y, z;
        D3DCOLOR color;
    };
    const auto &lens = camera_matrices.projection;
    std::array<Corner, 4> corners;
    for (unsigned i = 0; i < 4; ++i) {
        const double x = i & 1 ? right : -wall_edge;
        const double y = i & 2 ? wall_foot : wall_edge;
        // The camera under the mirror's plane lies on its back, so up is down
        // to it. It should have left and right the other way around as well,
        // but the game's cameras that look along z have x to the left, and
        // this test's view has it to the right.
        const auto c = color(x, y);
        corners[i] = {float(x * away / lens._11),
                      float(2 * mirror_level - y * away / lens._22),
                      float(away),
                      D3DCOLOR_ARGB(unsigned(c[3]), unsigned(c[0] + 0.5),
                                    unsigned(c[1] + 0.5), unsigned(c[2]))};
    }
    draw_strip(corners, DRAW_GROUP_MIRROR);
}

void draw_what_a_mirror_sees(Mirror &mirror,
                             const std::function<void()> &more = unchanged,
                             D3DTexture *own = nullptr)
{
    const auto before = std::exchange(clear_color, mirror_ground);
    mirror_draw_begin(&mirror);
    clear_color = before;
    if (own) {
        // pyramid_targets_clear asks its texture for the surface. The surface
        // of a mirror in the registry does not know its texture. The color is
        // mirror_ground by mirror_scale, as mirror_draw_begin has it.
        auto *level = D3DTexture_GetSurfaceLevel2(own, 0);
        D3DDevice_SetRenderTarget(level, D3D__pDevice->depth_surface);
        D3DResource_Release(level);
        D3DDevice_Clear(0, nullptr,
                        D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL,
                        D3DCOLOR_ARGB(102, 32, 96, 32), 1, 0);
    }
    transform_set_cached(D3DTS_WORLD, &matrix_base);
    vertex_shader_set_cached(D3DFVF_XYZ | D3DFVF_DIFFUSE);
    render_state_set_cached(D3DRS_ZWRITEENABLE, 1);
    render_state_set_cached(D3DRS_VERTEXBLEND, D3DVBF_DISABLE);
    render_state_set_cached(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached(D3DRS_ALPHATESTENABLE, 0);
    render_state_set_cached(D3DRS_FOGENABLE, 0);
    render_state_set_cached(D3DRS_SPECULARENABLE, 0);
    render_state_set_cached(D3DRS_LIGHTING, 0);
    render_state_set_cached(D3DRS_CULLMODE, D3DCULL_NONE);
    texture_set_cached(0, nullptr);
    texture_stage_state_set_cached(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
    texture_stage_state_set_cached(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    // Only the mirror's depth buffer can hide the second behind the first.
    draw_wall(front, 0, [](double, double) { return front_color; });
    draw_wall(back, wall_edge, back_color);
    more();
    mirror_plane_stencil_draw(&mirror);
    mirror_stencil_states_restore();
    mirror_draw_end(&mirror);
}

// What the mirror's texture has at a place, or nothing close to where two
// colors meet.
std::optional<Rgba> seen(double u, double v)
{
    constexpr double half = 0.5 / glass_size;
    // D3D counts from the center of the first pixel.
    const double x = 2 * (std::clamp(u, half, 1 - half) - half) - 1;
    const double y = 1 - 2 * (std::clamp(v, half, 1 - half) - half);
    constexpr double texel = 2.0 / glass_size;
    if (std::fabs(y - wall_foot) < 1.1 * texel) {
        return {};
    }
    if (y < wall_foot) {
        return nothing_color;
    }
    if (std::fabs(x) < 1.1 * texel) {
        return {};
    }
    return x < 0 ? front_color : back_color(x, y);
}

// What the program and the combiners make of a pixel of water with a mirror.
std::optional<Rgb> mirrored(const Water &water, const Fog *fog, unsigned first,
                            const Hit &hit, bool bound = true)
{
    const auto &lens = camera_matrices.projection;
    const auto &scale = water.reflector.constant_c112;
    Pair map{}, shown{}, facing{};
    for (unsigned i = 0; i < 3; ++i) {
        const auto &p = surface[first + i];
        const double part = hit.part[i];
        map[0] += part * (double(p.x) * scale.x + scale.y);
        map[1] += part * (double(p.z) * scale.x + scale.y);
        // The mirror's picture has left and right the other way around.
        shown[0] += part * (1 - p.x * lens._11 / p.z) / 2;
        shown[1] += part * (1 - p.y * lens._22 / p.z) / 2;
        const double away = std::sqrt(double(p.x) * p.x + double(p.y) * p.y +
                                      double(p.z) * p.z);
        facing[0] += part * (0.5 - 0.5 * p.x / away);
        facing[1] += part * (0.5 - 0.5 * p.z / away);
    }
    const auto by = slope(map);
    auto moved_by = [&](const Pair &at, const Matrix &matrix) {
        const auto &m = matrix.m;
        return Pair{at[0] + m[0] * by[0] + m[4] * by[1],
                    at[1] + m[1] * by[0] + m[5] * by[1]};
    };
    const auto place = moved_by(shown, water.reflector.bumps[0]);
    const auto color = bound ? seen(place[0], place[1]) : Rgba{};
    if (!color) {
        return {};
    }
    // The image's alpha fades by 16 from row to row, down to the last.
    const auto row = moved_by(facing, water.reflector.bumps[2])[1] * map_size;
    const double share =
        (255 - 16 * std::clamp(row - 0.5, 0.0, map_size - 1.0)) / 255;
    auto below = bent(water, nullptr, first, hit);
    double clear = 1;
    if (fog) {
        double away = 0;
        for (unsigned i = 0; i < 3; ++i) {
            away += hit.part[i] * surface[first + i].z;
        }
        clear =
            std::clamp((away - fog->end) / (fog->start - fog->end), 0.0, 1.0);
    }
    for (unsigned n = 0; n < 3; ++n) {
        below[n] *= (1 - share) * clear;
        below[n] += fog ? (1 - clear) * fog->color[n] : 0;
        below[n] = std::fmin(below[n] + share * (*color)[n], 255);
    }
    return below;
}

// The fog of a glass begins in front of the distance that its program gives.
constexpr float glass_fog_start = 0.2F, glass_fog_end = 1.7F;

void draw_glass(const char *name, SlopeFile &file, Reflector &glass,
                const std::function<void()> &first)
{
    begin(name, false, first);
    const bool own = glass.kind == REFLECTOR_MIRROR_STAGE_1;
    texture_set_cached(0, own ? file.texture(1) : nullptr);
    texture_stage_combiner_set(0, COMBINER_TEXTURE);
    texture_stage_state_set_cached(
        1, D3DTSS_COLOROP, own ? D3DTOP_BLENDTEXTUREALPHA : D3DTOP_DISABLE);
    texture_stage_state_set_cached(1, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached(1, D3DTSS_COLORARG2, D3DTA_CURRENT);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAOP,
                                   own ? D3DTOP_SELECTARG2 : D3DTOP_DISABLE);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAARG2, D3DTA_CURRENT);
    for (unsigned stage = 0; stage < 2; ++stage) {
        for (const auto axis : {D3DTSS_ADDRESSU, D3DTSS_ADDRESSV}) {
            texture_stage_state_set_cached(stage, axis, D3DTADDRESS_CLAMP);
        }
        texture_stage_state_set_cached(stage, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
        texture_stage_state_set_cached(stage, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
        D3DDevice_SetTextureStageState(stage, D3DTSS_MIPFILTER, D3DTEXF_NONE);
        D3DDevice_SetTextureStageState(stage, D3DTSS_MIPMAPLODBIAS, 0);
        D3DDevice_SetTextureStageState(stage, D3DTSS_COLORSIGN, 0);
    }
    render_state_set_cached(D3DRS_FOGENABLE, 1);
    render_state_set_cached(D3DRS_FOGTABLEMODE, D3DFOG_LINEAR);
    render_state_set_cached(D3DRS_FOGSTART, float_bits(glass_fog_start));
    render_state_set_cached(D3DRS_FOGEND, float_bits(glass_fog_end));
    render_state_set_cached(D3DRS_FOGCOLOR,
                            D3DCOLOR_ARGB(255, unsigned(fog_color[0]),
                                          unsigned(fog_color[1]),
                                          unsigned(fog_color[2])));
    render_state_set_cached(D3DRS_ALPHATESTENABLE, 0);
    render_state_set_cached(D3DRS_SPECULARENABLE, 0);
    render_state_set_cached(D3DRS_CULLMODE, D3DCULL_NONE);
    blend_mode_set(BLEND_MODE_ALPHA);
    vertex_shader_set_cached(glass.pair->vertex_shader);
    pixel_shader_set_cached(nullptr);
    reflector_mirror_states_set(&glass);
    std::array<SurfaceVertex, 4> vertices{};
    for (unsigned i = 0; i < 4; ++i) {
        const auto at = corner(i);
        const auto &n = normals[i];
        vertices[i] = {at.x,        at.y,        at.z, float(n[0]),
                       float(n[1]), float(n[2]), 0,    0.5F};
    }
    draw_strip(vertices);
    vertex_shader_set_cached(0);
    render_state_set_cached(D3DRS_FOGENABLE, 0);
    render_state_set_cached(D3DRS_ALPHABLENDENABLE, 0);
    texture_stage_state_set_cached(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    transform_set_cached(D3DTS_WORLD, &matrix_base);
}

// The programs look the corner up in the mirror's picture, moved by how far the
// normal leans, and fade by how much the surface faces the camera. They take
// the normal through the model's matrix, which makes it twice as long.
std::optional<Rgb> glassy(const Reflector &glass, unsigned first,
                          const Hit &hit, unsigned x, unsigned y)
{
    const auto &lens = camera_matrices.projection;
    Pair place{};
    Rgba tint{};
    for (unsigned i = 0; i < 3; ++i) {
        const auto &p = surface[first + i];
        auto n = normals[first + i];
        const double length = std::hypot(n[0], n[1], n[2]);
        for (auto &each : n) {
            each *= 2 / length;
        }
        const double deep = p.z * lens._33 + lens._43;
        const double lean = -2 * n[2] * glass.distortion;
        const Pair at{
            (1 + p.x * lens._11 / deep + lean * n[0]) / 2,
            (1 + (p.y - 2 * mirror_level) * lens._22 / deep - lean * n[1]) / 2};
        const double facing =
            -(n[0] * p.x + n[1] * p.y + n[2] * p.z) / std::hypot(p.x, p.y, p.z);
        const double strong =
            std::pow(1 - facing, 4) * glass.fresnel_scale + glass.fresnel_base;
        const auto &one = glass.color, &two = glass.second_color;
        Rgba color{one.x, one.y, one.z, one.w * strong};
        if (glass.kind == REFLECTOR_MIRROR_STAGE_0) {
            const std::array less{two.x, two.y, two.z, two.w};
            for (unsigned c = 0; c < 4; ++c) {
                color[c] -= less[c] * (1 - strong);
            }
        }
        for (unsigned k = 0; k < 2; ++k) {
            place[k] += hit.part[i] * std::clamp(at[k], 0.0, 1.0);
        }
        for (unsigned c = 0; c < 4; ++c) {
            tint[c] += hit.part[i] * std::clamp(color[c], 0.0, 1.0);
        }
    }
    const auto color = seen(place[0], place[1]);
    if (!color) {
        return {};
    }
    const double clear = (glass_fog_end - glass.second_color.x) /
                         (glass_fog_end - glass_fog_start);
    double alpha = tint[3];
    const auto behind = ground((x + 0.5) / width, (y + 0.5) / height);
    Rgb shown;
    for (unsigned c = 0; c < 3; ++c) {
        if (glass.kind == REFLECTOR_MIRROR_STAGE_0) {
            shown[c] = (*color)[c] * tint[c];
        } else {
            // The glass's own image is a dark green.
            shown[c] = std::lerp(c == 1 ? 90 * tint[c] : 0, (*color)[c],
                                 (*color)[3] / 255);
        }
        shown[c] = std::lerp(fog_color[c], shown[c], clear);
    }
    // Its middle rows are the eighth and the ninth.
    alpha *= glass.kind == REFLECTOR_MIRROR_STAGE_0 ? (*color)[3] / 255
                                                    : (255 - 16 * 7.5) / 255;
    for (unsigned c = 0; c < 3; ++c) {
        shown[c] = std::lerp(behind[c], shown[c], alpha);
    }
    return shown;
}

bool mirrors_drawn(SlopeFile &file)
{
    auto &frame = map_frames[map_frame_current].to_world;
    const auto frame_before = std::exchange(frame, matrix_base);
    const auto camera_before = camera;
    camera.position = {0, 0, 0, 1};
    camera.target = {0, 0, 10, 1};
    camera.roll = 0;
    MirrorDesc desc{};
    desc.point = {0, mirror_level, 0, 1};
    desc.normal = {0, 1, 0, 0};
    desc.clear_scale = mirror_scale;
    desc.id = mirror_id;
    desc.color_item = 2;
    desc.depth_item = MIRROR_ITEM_NONE;
    auto *mirror = mirror_add(file.file(), &desc);
    assert(mirror && mirror->mirror_target);
    const std::function<void()> look = [&] {
        draw_what_a_mirror_sees(*mirror);
    };

    Water water(file);
    water.reflector.kind = REFLECTOR_BUMP_MIRROR_AND_SCREEN;
    water.reflector.mirror_id = mirror_id;
    water.reflector.stage_3_texture = 1;
    auto turn = [&](unsigned i, std::array<float, 4> by) {
        auto &m = water.reflector.bumps[i].m;
        m[0] = by[0];
        m[1] = by[1];
        m[4] = by[2];
        m[5] = by[3];
    };
    turn(0, {0.12F, -0.05F, 0.04F, 0.09F});
    turn(2, {0.05F, 0.2F, -0.1F, 0.15F});
    auto *pair = reflector_pair_mirror_and_screen_acquire();
    bool right = left_out("image of a mirror", water, *pair);
    auto check_water = [&](const char *name, const std::function<void()> &first,
                           const Fog *fog = nullptr) {
        draw_water(name, water, *pair, unchanged, true, first);
        right &= shows(name, [&](unsigned corner, const Hit &hit) {
            return mirrored(water, fog, corner, hit);
        });
    };
    check_water("Water with a mirror", look);
    // The game draws for a mirror only while its surface is there to show it.
    check_water("Water with the mirror of the last picture", unchanged);
    check_water("Water with the mirror of an older picture", unchanged);
    Fog fogs[]{{{20, 200, 230, 255}, D3DFOG_LINEAR, 5, 12, 0}};
    FogFile fog_file{fogs, nullptr};
    auto *&section = map_sections[MAP_SECTION_FOG];
    auto *const section_before =
        std::exchange(section, reinterpret_cast<unsigned *>(&fog_file));
    auto &index = water_fog_indices[0][WATER_FOG_SURFACE];
    const int index_before = std::exchange(index, 0);
    check_water("Water with a mirror in fog", look, fogs);
    index = index_before;
    section = section_before;
    // The mirror goes on without a draw that cannot be shown.
    draw_water("Water whose mirror lacks a draw", water, *pair, unchanged, true,
               [&] {
                   draw_what_a_mirror_sees(*mirror, [&] {
                       vertex_shader_set_cached(pair->vertex_shader);
                       draw_wall(1, wall_edge, back_color);
                       vertex_shader_set_cached(D3DFVF_XYZ | D3DFVF_DIFFUSE);
                   });
               });
    right &= shows_at(
        "Water whose mirror lacks a draw",
        [&](unsigned corner, const Hit &hit, unsigned, unsigned) {
            return mirrored(water, nullptr, corner, hit);
        },
        "shader over a copy of the screen");
    // The pyramid's mirror is not in the registry, and also goes on without
    // such a draw, or one with a state that no picture has.
    const std::pair<const char *, std::function<void()>> mores[]{
        {nullptr, unchanged},
        {"shader over a copy of the screen",
         [&] {
             vertex_shader_set_cached(pair->vertex_shader);
             draw_wall(1, wall_edge, back_color);
             vertex_shader_set_cached(D3DFVF_XYZ | D3DFVF_DIFFUSE);
         }},
        {"copy of the screen in a mirror",
         [&] {
             texture_set_cached(0, screen_buffers[1].texture);
             texture_stage_state_set_cached(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
             draw_wall(1, wall_edge, back_color);
             texture_set_cached(0, nullptr);
             texture_stage_state_set_cached(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
         }},
        {"blend operation", [] {
             render_state_set_cached(D3DRS_BLENDOP, D3DBLENDOP(0x800a));
             render_state_set_cached(D3DRS_ALPHABLENDENABLE, 1);
             draw_wall(1, wall_edge, back_color);
             render_state_set_cached(D3DRS_BLENDOP, D3DBLENDOP_ADD);
             render_state_set_cached(D3DRS_ALPHABLENDENABLE, 0);
         }}};
    for (const auto &[why, more] : mores) {
        constexpr auto *name = "Water with a mirror of its own";
        draw_water(name, water, *pair, unchanged, true, [&] {
            draw_what_a_mirror_sees(*mirror, more, file.texture(2));
        });
        right &= shows_at(
            name,
            [&](unsigned corner, const Hit &hit, unsigned, unsigned) {
                return mirrored(water, nullptr, corner, hit);
            },
            why);
    }
    // From under water the game takes the mirror's texture away.
    draw_water("Water without its mirror", water, *pair,
               [] { texture_set_cached(1, nullptr); });
    right &=
        shows("Water without its mirror", [&](unsigned corner, const Hit &hit) {
            return mirrored(water, nullptr, corner, hit, false);
        });

    // Another file at the same address has another mirror.
    for (unsigned stage = 0; stage < D3DTSS_MAXSTAGES; ++stage) {
        texture_set_cached(stage, nullptr);
    }
    ngb::release_model(file.file());
    ngb::model_bytes_replaced(&file, sizeof file);
    file.bind();
    right &= left_out("image of a mirror", water, *pair);
    shader_pair_release(pair);

    for (const auto kind :
         {REFLECTOR_MIRROR_STAGE_0, REFLECTOR_MIRROR_STAGE_1}) {
        ReflectorDesc of{};
        of.point = desc.point;
        of.normal = desc.normal;
        of.id = 7;
        of.mirror_id = mirror_id;
        of.kind = kind;
        of.color = {0.9F, 0.8F, 1, 0.9F};
        of.second_color = {0.6F, 0.1F, 0.3F, 0.05F};
        of.distortion = 0.08F;
        of.fresnel_base = 0.7F;
        of.fresnel_scale = 0.25F;
        auto *glass = reflector_start(file.file(), &of);
        assert(glass && glass->pair);
        const auto *name = kind == REFLECTOR_MIRROR_STAGE_0
                               ? "Glass of a mirror"
                               : "Glass of a mirror over an image";
        draw_glass(name, file, *glass, look);
        // The pixel's own place is what lies behind it.
        right &= shows_at(
            name, [&](unsigned first, const Hit &hit, unsigned x, unsigned y) {
                return glassy(*glass, first, hit, x, y);
            });
        shader_pair_release(glass->pair);
        *glass = {};
    }
    mirror_target_release(mirror->mirror_target);
    *mirror = {};
    camera = camera_before;
    frame = frame_before;
    return right;
}

// Under water a dock lays the screen of the turn before over this one, by the
// alpha of an image that moves.
bool dock_passes_drawn(SlopeFile &file)
{
    DockPass pass{};
    pass.on = 1;
    pass.scrolled = file.texture(1);
    pass.texture = file.texture(2);
    pass.scroll_u = 0.25F;
    pass.scroll_v = 0.3125F;
    const auto before = std::exchange(docks[0].pass, pass);

    // What the copy has at a texel, from the coordinates that
    // dock_pass_texture_copy gives its corners. The ground is even between its
    // pixels.
    constexpr double inset = 5;
    auto kept = [](int across, int down) {
        const auto at = [](int texel, unsigned side) {
            texel = std::clamp(texel, 0, int(glass_size) - 1);
            return (inset + (texel + 0.5) / glass_size * (side - 2 * inset)) /
                   side;
        };
        return ground(at(across, width), at(down, height));
    };
    auto mixed = [](double x, double y, auto texel) {
        const int left = int(std::floor(x)), top = int(std::floor(y));
        auto sum = decltype(texel(0, 0)){};
        for (int n = 0; n < 4; ++n) {
            const int right = n & 1, low = n >> 1;
            const double share = (right ? x - left : 1 - (x - left)) *
                                 (low ? y - top : 1 - (y - top));
            const auto of = texel(left + right, top + low);
            for (size_t i = 0; i < sum.size(); ++i) {
                sum[i] += share * of[i];
            }
        }
        return sum;
    };
    // The alpha fades by a sixteenth from row to row of the image.
    auto faded = [&](unsigned y) {
        const double v = (y + 0.5) / height + 0.3125;
        return mixed(0, v * map_size - 0.5, [](int, int row) {
            return std::array{(255 - 16.0 * (row & 15)) / 255};
        })[0];
    };
    auto expected = [&](unsigned x, unsigned y) {
        const double u = (x + 0.5) / width, v = (y + 0.5) / height;
        auto shown = mixed(u * glass_size - 0.5, v * glass_size - 0.5, kept);
        for (auto &part : shown) {
            part *= faded(y);
        }
        return shown;
    };
    auto next = [&](const char *name) {
        picture_frame(name, 0xff000000);
        pass.frames = 1;
        dock_pass_scroll_draw(&pass);
    };

    picture_frame("Screen that a dock keeps", 0xff000000);
    draw_ground();
    dock_pass_texture_copy(&pass);
    bool right = picture_untranslated().empty();
    std::vector turns{picture_take()};
    for (const auto *name : {"Dock's pass", "Dock's pass a turn later"}) {
        next(name);
        const bool whole = picture_untranslated().empty();
        turns.push_back(picture_take());
        const auto pixels = frame_pixels(turns, NGB_SHADER_DIRECTORY);
        unsigned wrong = 0;
        double most = 0;
        for (unsigned y = 0; y < height; ++y) {
            for (unsigned x = 0; x < width; ++x) {
                const auto want = expected(x, y);
                const auto *p = &pixels[(size_t(y) * width + x) * 4];
                double off = 0;
                for (unsigned n = 0; n < 3; ++n) {
                    off = std::fmax(off, std::fabs(p[n] - want[n]));
                }
                most = std::fmax(most, off);
                wrong += off > 2;
            }
        }
        std::printf("%s, %u pixels differ, at most %.2f off%s\n", name, wrong,
                    most, whole ? "" : ", not whole");
        right &= !wrong && whole;
    }
    // As the camera goes under water, there is no screen before. The pass shows
    // the color that it clears its texture to, which is that of a fog here.
    Fog fogs[]{{{40, 200, 120, 255}, D3DFOG_LINEAR, 5, 12, 0}};
    FogFile fog_file{fogs, nullptr};
    auto *&section = map_sections[MAP_SECTION_FOG];
    auto *const section_before =
        std::exchange(section, reinterpret_cast<unsigned *>(&fog_file));
    auto &index = water_fog_indices[WATER_ABOVE][WATER_FOG_UNDER];
    const int index_before = std::exchange(index, 0);
    begin_device_frame();
    picture_frame("Dock's pass as the camera goes under", 0xff000000);
    dock_pass_texture_clear(&pass);
    index = index_before;
    section = section_before;
    dock_pass_scroll_draw(&pass);
    right &= picture_untranslated().empty();
    const auto under = frame_pixels(picture_take(), NGB_SHADER_DIRECTORY);
    unsigned wrong = 0;
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width; ++x) {
            const auto *p = &under[(size_t(y) * width + x) * 4];
            const double alpha = faded(y);
            wrong += std::fabs(p[0] - 40 * alpha) > 2 ||
                     std::fabs(p[1] - 200 * alpha) > 2 ||
                     std::fabs(p[2] - 120 * alpha) > 2;
        }
    }
    std::printf("Dock's pass as the camera goes under, %u pixels differ\n",
                wrong);
    right &= !wrong;
    // The game went on without a picture.
    begin_device_frame();
    next("Dock's pass without the screen before");
    right &= picture_untranslated().count("image of the screen in the world") &&
             picture_take().draws().empty();
    docks[0].pass = before;
    return right;
}
} // namespace

bool water_drawn()
{
    matrix_stack_reset();
    camera_reset();
    camera_projection_update();
    screen_buffers_create();
    SlopeFile file;
    Water water(file);
    const auto paused = std::exchange(world_paused, 1);
    auto *pair = reflector_pair_screen_acquire();
    assert(pair && pair->vertex_shader && pair->pixel_shader);

    // After a turn without a picture nobody knows what the copy has.
    begin_device_frame();
    bool right = left_out("image of the screen in the world", water, *pair,
                          unchanged, false);
    draw_water("Water", water, *pair);
    right &= shows("Water", [&](unsigned first, const Hit &hit) {
        return bent(water, nullptr, first, hit);
    });

    // The water has a fog of its own. The program works out its share at each
    // vertex. It reaches past both ends here.
    Fog fogs[]{{{20, 200, 230, 255}, D3DFOG_LINEAR, 5, 12, 0}};
    FogFile fog_file{fogs, nullptr};
    auto *&section = map_sections[MAP_SECTION_FOG];
    auto *const before =
        std::exchange(section, reinterpret_cast<unsigned *>(&fog_file));
    auto &index = water_fog_indices[0][WATER_FOG_SURFACE];
    const int index_before = std::exchange(index, 0);
    draw_water("Water in fog", water, *pair);
    right &= shows("Water in fog", [&](unsigned first, const Hit &hit) {
        return bent(water, fogs, first, hit);
    });
    // Without its pixel shader the chip takes the same number for a distance.
    right &= left_out("fog of a vertex program", water, *pair, [] {
        pixel_shader_set_cached(nullptr);
        texture_stage_combiner_set(0, COMBINER_TEXTURE);
        texture_stage_state_set_cached(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        render_state_set_cached(D3DRS_FOGTABLEMODE, D3DFOG_LINEAR);
        render_state_set_cached(D3DRS_FOGSTART, float_bits(1));
        render_state_set_cached(D3DRS_FOGEND, float_bits(5));
    });
    index = index_before;
    section = before;

    // What the picture cannot bend has a name.
    water.textures[0] = 1;
    right &= left_out("format of a map of slopes", water, *pair);
    water.textures[0] = 0;
    right &= left_out("filter over slopes without a sign", water, *pair, [] {
        texture_stage_state_set_cached(0, D3DTSS_COLORSIGN, 0);
    });
    right &= left_out("pixel shader without an image", water, *pair,
                      [] { texture_set_cached(2, nullptr); });
    shader_pair_release(pair);
    right &= mirrors_drawn(file);
    right &= dock_passes_drawn(file);
    world_paused = paused;
    right &= ripples_drawn(file);
    right &= waves_drawn();
    right &= bump_drawn();
    right &= hidden_units_drawn();
    right &= haze_drawn();
    screen_buffers_release();
    return right;
}
