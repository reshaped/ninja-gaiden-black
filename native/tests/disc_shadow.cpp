// Fill a stage's shadow buffer with the game's own caster pass, from a model
// whose depths are worked out by hand. Synthetic, and no disc is read.
#include "disc_picture.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model_bindings.h"
#include "render/draw_queue.h"
#include "render/state_cache.h"
#include "render/xpr.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/projector.h"
#include "shadow/receiver.h"
#include "d3d8/device.h"
#include <d3d8.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

extern D3DSurface *saved_render_target, *saved_depth_buffer;
extern ShadowCaster shadow_casters[];

namespace
{
constexpr unsigned width = 64, height = 32;
// The light stands 10 from a target of radius 2. Its near plane is 8 away and
// its far plane 48, so a depth of z lands at 1.2 * (1 - 8 / z) of the range.
// From the near plane a view as wide as the target reaches sideways by a
// quarter of the way along its edge, and by root 15 quarters of it ahead.
constexpr float distance = 10, reach = 2;
constexpr double near = 12, far = 16; // 0.4 and 0.6 of the range
const double lens = std::sqrt(15.0);
constexpr std::array<float, 3> place{3, -2, 1}; // of the light and the model

// A strip that covers whole texels, with a depth of its own at each side.
struct Caster {
    unsigned left, top, right, bottom;
    double from, to;
};
constexpr Caster casters[]{
    {4, 4, 20, 20, near, near},
    {12, 8, 28, 28, far, far}, // partly behind the first
    {36, 4, 60, 28, near, far},
};
constexpr unsigned strips = std::size(casters);
constexpr double early = 0.25; // of a texel, before the first one it covers

// One mesh with one run of vertices and a material for each strip.
struct CasterFile {
    Pack pack{};
    unsigned sections[2]{offsetof(CasterFile, meshes),
                         offsetof(CasterFile, xpr)};
    unsigned info = 1 << 16;
    Pack meshes{};
    unsigned offset = sizeof(Pack) + sizeof(unsigned);
    unsigned mesh[36 + 8 * strips]{};
    XPR_HEADER xpr{XPR_MAGIC, sizeof(CasterFile) - offsetof(CasterFile, xpr),
                   offsetof(CasterFile, corners) - offsetof(CasterFile, xpr)};
    unsigned head[9]{XPR_BLOCK_MARK, 28};
    unsigned block[2]{XPR_BLOCK_MARK,
                      sizeof counts + sizeof run + sizeof materials};
    unsigned counts[2]{1, strips};
    unsigned run[8]{D3DFVF_XYZ, 0, 0, 4 * strips, sizeof(corners[0]), 1};
    unsigned materials[strips][24]{};
    unsigned headers[2][3]{{D3DCOMMON_TYPE_VERTEXBUFFER | 1, 0},
                           {D3DCOMMON_TYPE_INDEXBUFFER | 1, sizeof corners}};
    unsigned end = ~0U;
    std::array<float, 3> corners[4 * strips];
    unsigned short indices[4 * strips];

    CasterFile()
    {
        pack.count = 2;
        pack.offsets = offsetof(CasterFile, sections);
        pack.second_table = offsetof(CasterFile, info);
        meshes.count = 1;
        meshes.offsets = meshes.second_table = sizeof meshes;
        mesh[2] = strips;
        for (unsigned i = 0; i < strips; ++i) {
            auto &material = materials[i];
            material[4] = MATERIAL_DRAW_RUN_INDICES;
            material[5] = i * 4 * sizeof *indices;
            material[6] = 4 * sizeof *indices;
            const auto &c = casters[i];
            for (unsigned j = 0; j < 4; ++j) {
                const double z = j & 1 ? c.to : c.from;
                // D3D puts the center of a texel on a whole coordinate, so the
                // texel begins half a one before. Start a little earlier still,
                // so that leaving out that half would cover other texels.
                const double x = (j & 1 ? c.right : c.left) - 0.5 - early;
                const double y = (j & 2 ? c.bottom : c.top) - 0.5 - early;
                corners[4 * i + j] = {float((2 * x / width - 1) * z / lens),
                                      float((1 - 2 * y / height) * z / lens),
                                      float(z)};
                indices[4 * i + j] = (unsigned short)(4 * i + j);
            }
        }
        ngb::bind_model(file(), sizeof *this);
        model_file_xpr_bind(file(), &xpr);
    }
    ~CasterFile()
    {
        D3DDevice_SetStreamSource(0, nullptr, 0);
        ngb::release_model(file());
        ngb::model_bytes_replaced(this, sizeof *this);
    }
    ModelFile *file()
    {
        return reinterpret_cast<ModelFile *>(this);
    }
};

// The depth in steps that the pass leaves at a texel. Each strip gains the same
// amount from one column to the next, and is pushed back by that much.
double expected(unsigned x, unsigned y)
{
    constexpr double steps = 0xffffff;
    double nearest = 1;
    for (const auto &c : casters) {
        if (x < c.left || x >= c.right || y < c.top || y >= c.bottom) {
            continue;
        }
        const double from = 1.2 * (1 - 8 / c.from);
        const double gain = (1.2 * (1 - 8 / c.to) - from) / (c.right - c.left);
        nearest =
            std::fmin(nearest, from + (x + 0.5 + early - c.left) * gain + gain);
    }
    return nearest * steps;
}

struct Light {
    CasterFile file;
    Model model{};
    ModelNode node{};
    Matrix matrix{};

    Light()
    {
        auto *device = D3D__pDevice;
        saved_render_target = device->render_target;
        saved_depth_buffer = device->depth_buffer;
        D3DTexture *texture = nullptr;
        assert(device_create_texture(width, height, D3DFMT_LIN_D24S8,
                                     &texture) >= 0);
        caster_shadow_texture_set(texture);
        // The game's views count x to the left. The model is turned to match.
        matrix._11 = -1;
        matrix._22 = matrix._33 = matrix._44 = 1;
        matrix._41 = place[0];
        matrix._42 = place[1];
        matrix._43 = place[2];
        model.file = file.file();
        node.matrix = &matrix;
        shadow_casters[0] = {&model, &node};
        shadow_casters[1] = {};
        shadow_eye = {place[0], place[1], place[2], 1};
        shadow_target = {place[0], place[1], place[2] + distance, reach};
        caster_view_set();
    }
    ~Light()
    {
        shadow_casters[0] = {};
        caster_shadow_texture = nullptr;
        caster_color_target = nullptr;
        saved_render_target = saved_depth_buffer = nullptr;
    }
};

// Whether the picture refuses this pass and names the reason.
bool refuses(const char *reason, auto draw)
{
    picture_screen("shadow", 0);
    std::string said;
    try {
        draw();
    } catch (const std::runtime_error &error) {
        said = error.what();
    }
    D3DDevice_SetRenderTarget(saved_render_target, saved_depth_buffer);
    picture_take();
    std::printf("Shadow buffer stops the picture. %s\n", said.c_str());
    return said.find(reason) != std::string::npos;
}

// Draw the first strip into the buffer without the game's pass around it.
void strip_alone(const D3DRECT *cleared, unsigned flags)
{
    auto *level = D3DTexture_GetSurfaceLevel2_inline(caster_shadow_texture, 0);
    D3DDevice_SetRenderTarget(caster_color_target, level);
    if (flags) {
        D3DDevice_Clear(cleared ? 1 : 0, cleared, flags, 0, 1, 0);
    }
    view_set_cached(&caster_view.view);
    projection_set_cached(&caster_view.projection);
    render_state_set_cached(D3DRS_COLORWRITEENABLE, 0);
    const auto &run = model_mesh(shadow_casters[0].model, 0)->runs->runs[0];
    vertex_shader_set_cached(run.vertex_shader);
    D3DDevice_SetStreamSource(0, run.vertices, run.stride);
    material_strip_draw(
        model_mesh(shadow_casters[0].model, 0)->parts[0].material);
}
} // namespace

bool shadow_buffer_filled()
{
    // The game's pass counts on the depth test being on.
    render_state_set_cached(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached(D3DRS_ZWRITEENABLE, 1);
    Light light;
    picture_screen("shadow", 0);
    caster_shadow_draw();
    // A second pass into the buffer clears it, and stands apart from the first.
    shadow_casters[0].node->matrix->_43 += 1;
    caster_shadow_draw();
    shadow_casters[0].node->matrix->_43 -= 1;
    const auto frame = picture_take();
    assert(frame.draws().empty() && frame.boundaries().size() == 2);
    const ShadowPass pass{
        "casters", frame.boundaries()[0].nested,
        std::bit_cast<ngb::frame::Matrix>(caster_texture_matrix)};
    assert(pass.pass->width() == width && pass.pass->height() == height &&
           pass.pass->draws().size() == strips);
    auto depths = pass_depths(*pass.pass, NGB_SHADER_DIRECTORY);
    double worst = 0;
    unsigned covered = 0;
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width; ++x) {
            const double steps =
                std::nearbyint(depths.at(y * width + x) * double(0xffffff));
            worst = std::fmax(worst, std::abs(steps - expected(x, y)));
            covered += steps < 0xffffff;
        }
    }
    std::printf("Shadow buffer, %u texels covered, at most %.1f steps of 24 "
                "bits from the depths worked out by hand\n",
                covered, worst);
    // The comparison that the disc's passes go through must agree, and must
    // notice a shift by one texel.
    const auto report = check_shadow(pass, depths);
    const bool same = worst < 4 && !report.wrong && covered == report.covered;
    std::rotate(depths.begin(), depths.begin() + 1, depths.end());
    const bool noticed = check_shadow(pass, depths).wrong > height;

    // A light's view without a width has an infinite scale. The buffer is then
    // only cleared, and the strips are counted.
    shadow_target.w = 0;
    caster_view_set();
    picture_screen("shadow", 0);
    caster_shadow_draw();
    const auto counts = picture_untranslated();
    const auto empty = picture_take();
    const bool endless =
        counts == std::map<std::string_view, unsigned>{{"D3DTS_PROJECTION",
                                                        strips}} &&
        empty.boundaries().size() == 1 &&
        empty.boundaries()[0].nested->draws().empty();
    shadow_target.w = reach;
    caster_view_set();

    // The game clears the buffer before it looks for a caster that has a place.
    // Nothing of the pass before may be left where there is none.
    picture_screen("shadow", 0);
    caster_shadow_draw();
    shadow_casters[0].node->matrix = nullptr;
    caster_shadow_draw();
    shadow_casters[0].node->matrix = &light.matrix;
    picture_strip(DRAW_GROUP_FRAME, std::to_array<uint16_t>({0, 1, 2, 3}));
    const auto emptied = picture_take();
    const bool cleared =
        emptied.boundaries().size() == 2 &&
        emptied.boundaries()[0].nested->draws().size() == strips &&
        emptied.boundaries()[1].nested->draws().empty() &&
        std::ranges::all_of(
            pass_depths(*emptied.boundaries()[1].nested, NGB_SHADER_DIRECTORY),
            [](float depth) { return depth == 1; });

    auto with = [&](int state, unsigned value) {
        return [=] {
            render_state_set_cached(state, value);
            try {
                caster_shadow_draw();
            } catch (...) {
                render_state_set_cached(state, 0);
                throw;
            }
        };
    };
    const bool test = refuses("alpha test", with(D3DRS_ALPHATESTENABLE, 1));
    const bool stencil = refuses("stencil", with(D3DRS_STENCILENABLE, 1));
    constexpr unsigned both = D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL;
    const bool kept = refuses("not cleared", [] { strip_alone(nullptr, 0); });
    // The clear of another buffer, of the same size, is not this one's.
    const bool other = refuses("not cleared", [] {
        D3DTexture *texture = nullptr;
        assert(device_create_texture(width, height, D3DFMT_LIN_D24S8,
                                     &texture) >= 0);
        D3DDevice_SetRenderTarget(
            caster_color_target,
            D3DTexture_GetSurfaceLevel2_inline(texture, 0));
        D3DDevice_Clear(0, nullptr, both, 0, 1, 0);
        strip_alone(nullptr, 0);
    });
    // A strip of the picture itself ends the pass.
    const bool ended = refuses("not cleared", [] {
        caster_shadow_draw();
        constexpr std::array<uint16_t, 4> strip{0, 1, 2, 3};
        picture_strip(DRAW_GROUP_FRAME, strip);
        strip_alone(nullptr, 0);
    });
    // A strip with colors is none of the casters. It came before any of them.
    const bool colored =
        refuses("other than a caster's in a shadow buffer", [] {
            caster_shadow_draw();
            D3DDevice_SetRenderTarget(
                caster_color_target,
                D3DTexture_GetSurfaceLevel2_inline(caster_shadow_texture, 0));
            D3DDevice_Clear(0, nullptr, both, 0, 1, 0);
            for (unsigned i = 0; i < 2; ++i) {
                picture_strip(DRAW_GROUP_FRAME,
                              std::to_array<uint16_t>({0, 1, 2, 3}));
            }
        });
    const D3DRECT half{0, 0, width / 2, height};
    const bool part =
        refuses("clear of part", [&] { strip_alone(&half, both); });
    const bool depth = refuses("clear of part",
                               [] { strip_alone(nullptr, D3DCLEAR_ZBUFFER); });
    render_state_set_cached(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
    render_state_set_cached(D3DRS_SOLIDOFFSETENABLE, 0);
    return same && noticed && endless && cleared && test && stencil && kept &&
           other && ended && colored && part && depth;
}
