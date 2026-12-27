// Feed the game's draw adapter synthetic device state and inspect the sealed
// frame. No window, game assets or GPU are required.
#include "source_frame.h"
#include "model_draws.h"
#include "vertex_data.h"
#include <d3d8.h>
#include "d3d8/device.h"
#include "d3d8/format.h"
#include "d3d8/math.h"
#include "d3d8/push_buffer.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/mirror.h"
#include "screen/buffer.h"
#include "shadow/buffer.h"
#include "stage/dock.h"
#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <limits>

D3DDevice d3d_device;
D3DDevice *D3D__pDevice = &d3d_device;
unsigned D3D__RenderState[D3DRS_MAX];
unsigned D3D__TextureState[D3DTSS_MAXSTAGES][D3DTSS_MAX];
VertexShader fvf_vertex_shader;
VertexStream vertex_streams[VERTEX_STREAMS];
D3DPRESENT_PARAMETERS present_parameters;
ScreenBuffer screen_buffers[SCREEN_BUFFERS];
Dock docks[DOCKS];
Mirror mirrors[MIRRORS];
MirrorTarget mirror_targets[MIRROR_TARGETS];
D3DTexture *caster_shadow_texture, *focus_shadow_texture;
D3DSurface *caster_color_target, *focus_color_target;
PixelShader *bump_pixel_shader;
int draw_queue_buckets[DRAW_GROUPS];

namespace
{
struct Corner {
    float x, y, z;
    unsigned color;
    float u, v;
};
Corner corners[8];
D3DSurface depth;
D3DResource stream;

void setup()
{
    for (auto &input : fvf_vertex_shader.inputs) {
        input.format = D3DVSDT_NONE;
    }
    auto &inputs = fvf_vertex_shader.inputs;
    inputs[VERTEX_INPUT_POSITION].format = VERTEX_FORMAT_FLOATS(3);
    inputs[VERTEX_INPUT_DIFFUSE].format = D3DVSDT_D3DCOLOR;
    inputs[VERTEX_INPUT_DIFFUSE].offset = offsetof(Corner, color);
    inputs[VERTEX_INPUT_TEXCOORD0].format = VERTEX_FORMAT_FLOATS(2);
    inputs[VERTEX_INPUT_TEXCOORD0].offset = offsetof(Corner, u);
    vertex_streams[0] = {sizeof(Corner), 0, &stream};
    auto &device = d3d_device;
    device.vertex_shader = &fvf_vertex_shader;
    device.vertex_shader_handle = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;
    for (auto index : {D3DTS_WORLD, D3DTS_VIEW, D3DTS_PROJECTION}) {
        auto &m = device.transforms[index];
        m._11 = m._22 = m._33 = m._44 = 1;
    }
    device.depth_buffer = &depth;
    auto &r = D3D__RenderState;
    r[D3DRS_ZENABLE] = D3DZB_TRUE;
    r[D3DRS_ZWRITEENABLE] = 0;
    r[D3DRS_ALPHABLENDENABLE] = 1;
    r[D3DRS_BLENDOP] = D3DBLENDOP_ADD;
    r[D3DRS_SRCBLEND] = D3DBLEND_SRCALPHA;
    r[D3DRS_DESTBLEND] = D3DBLEND_ONE;
    r[D3DRS_CULLMODE] = D3DCULL_NONE;
    r[D3DRS_COLORWRITEENABLE] = D3DCOLORWRITEENABLE_ALL;
    r[D3DRS_ZFUNC] = D3DCMP_LESSEQUAL;
    r[D3DRS_SHADEMODE] = 0x1d01;
    r[D3DRS_DEPTHCLIPCONTROL] = 1;
    r[D3DRS_FILLMODE] = D3DFILL_SOLID;
    r[D3DRS_FRONTFACE] = 0x900;
    r[D3DRS_LOGICOP] = D3DLOGICOP_NONE;
    for (auto &s : D3D__TextureState) {
        s[D3DTSS_COLOROP] = D3DTOP_DISABLE;
        s[D3DTSS_ALPHAOP] = D3DTOP_DISABLE;
        s[D3DTSS_RESULTARG] = D3DTA_CURRENT;
        s[D3DTSS_MINFILTER] = s[D3DTSS_MAGFILTER] = D3DTEXF_LINEAR;
        s[D3DTSS_ADDRESSU] = s[D3DTSS_ADDRESSV] = D3DTADDRESS_CLAMP;
        s[D3DTSS_MIPFILTER] = D3DTEXF_NONE;
    }
    for (unsigned i = 0; i < 8; ++i) {
        const float u = i % 4 < 2 ? 1 : 0;
        const float v = i % 4 == 0 || i % 4 == 3 ? 1 : 0;
        corners[i] = {float(i / 4) - 1 + u / 2, v / 2, 0.5F, 0xff33cc99, u, v};
    }
}

using namespace ngb::frame;
constexpr uint16_t strip[]{0, 1, 2};

void quads()
{
    ngb::SourceImages images;
    ngb::SourceFrame frame(images);
    D3DTexture texture{};
    images.screens.fill(texture,
                        std::make_shared<const Frame>(Builder(8, 8).finish()));
    d3d_device.textures[0] = &texture;
    auto &s = D3D__TextureState[0];
    s[D3DTSS_COLOROP] = s[D3DTSS_ALPHAOP] = D3DTOP_MODULATE;
    s[D3DTSS_COLORARG1] = s[D3DTSS_ALPHAARG1] = D3DTA_TEXTURE;
    s[D3DTSS_COLORARG2] = s[D3DTSS_ALPHAARG2] = D3DTA_DIFFUSE;
    const auto data = std::as_bytes(std::span(corners));
    assert(frame.shape(D3DPT_QUADLIST, data, sizeof(Corner)));
    const auto picture = frame.finish();
    assert(picture->draws().size() == 1);
    const auto &draw = picture->draws().front();
    assert(draw.state.primitive == Primitive::triangles);
    assert(draw.state.blend == Blend::add && draw.state.depth_test &&
           !draw.state.depth_write && draw.state.snapshot);
    constexpr unsigned triangles[]{0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7};
    assert(std::ranges::equal(draw.indices, triangles));
    assert(draw.vertices.size() == 8);
    for (unsigned i = 0; i < 8; ++i) {
        const auto &v = draw.vertices[i];
        assert(v.x == corners[i].x && v.y == corners[i].y &&
               v.z == corners[i].z);
        assert(v.u == corners[i].u && v.v == corners[i].v);
        assert(v.color[0] == 0.2F && v.color[1] == 0.8F);
    }
    d3d_device.textures[0] = nullptr;
    setup();
}

void stages()
{
    ngb::SourceImages images;
    auto &first = D3D__TextureState[0];
    auto &second = D3D__TextureState[1];
    first[D3DTSS_COLOROP] = D3DTOP_SELECTARG1;
    first[D3DTSS_COLORARG1] = D3DTA_DIFFUSE;
    second[D3DTSS_COLOROP] = D3DTOP_MODULATE4X;
    second[D3DTSS_COLORARG1] = D3DTA_TEXTURE;
    second[D3DTSS_COLORARG2] = D3DTA_CURRENT;
    State state;
    images.material(state);
    assert(state.stage_count == 2 && state.stages[0].alpha == Combine::diffuse);
    assert(state.stages[1].alpha == Combine::current &&
           state.stages[1].rgb == Combine::current_4x);
    first[D3DTSS_ALPHAOP] = D3DTOP_MODULATE2X;
    first[D3DTSS_ALPHAARG1] = D3DTA_TEXTURE;
    first[D3DTSS_ALPHAARG2] = D3DTA_CURRENT;
    D3DTexture stale{};
    d3d_device.textures[3] = &stale;
    State mixed;
    images.material(mixed, 0,
                    [](const D3DResource &) -> uint32_t { std::abort(); });
    assert(mixed.stages[0].rgb == Combine::diffuse &&
           mixed.stages[0].alpha == Combine::current_2x);
    d3d_device.textures[3] = nullptr;
    setup();
}

void outcomes()
{
    ngb::SourceImages images;
    ngb::SourceFrame frame(images);
    auto submit = [&](unsigned type, size_t count) {
        frame.begin_submission(17, 4, type);
        const auto data = std::as_bytes(std::span(corners).first(count));
        return frame.shape(type, data, sizeof(Corner));
    };
    const auto &omitted = frame.omitted();
    const auto &approximated = frame.approximated();
    assert(submit(D3DPT_QUADLIST, 4));
    assert(!submit(D3DPT_TRIANGLESTRIP, 2)); // no triangle, so nothing is lost
    assert(omitted.empty() && approximated.empty());
    assert(!submit(D3DPT_TRIANGLEFAN, 4) && !submit(D3DPT_TRIANGLEFAN, 4));
    const auto &fans = omitted.at("vertices without indices");
    const auto &e = *fans.first;
    assert(fans.draws == 2 && e.turn == 17 && e.task == 4 &&
           e.shader == d3d_device.vertex_shader_handle);
    assert(e.primitive == D3DPT_TRIANGLEFAN && e.value == D3DPT_TRIANGLEFAN);
    D3D__RenderState[D3DRS_WRAP0] = 7;
    assert(submit(D3DPT_QUADLIST, 4));
    D3D__RenderState[D3DRS_WRAP0] = 0;
    assert(approximated.at("D3DRS_WRAP0").first->value == 7);
    // One state can leave one draw out and only change another.
    PixelShader shader{};
    d3d_device.pixel_shader = &shader;
    assert(frame.strip(strip) && !submit(D3DPT_QUADLIST, 4));
    d3d_device.pixel_shader = nullptr;
    assert(omitted.at("pixel shader").draws == 1 &&
           approximated.at("pixel shader").draws == 1);
    // Only a draw without a reason gets a name of its own.
    frame.leave_out();
    assert(!omitted.contains("a draw without indices"));
    frame.begin_submission(17, 4, D3DPT_QUADLIST);
    frame.leave_out();
    assert(omitted.at("a draw without indices").draws == 1);

    // A gap must not fetch the bad vertex. A draw that has it is left out.
    const float saved = corners[1].x;
    corners[1].x = std::numeric_limits<float>::quiet_NaN();
    constexpr uint16_t sparse[]{0, 2, 3, 3, 7};
    assert(frame.strip(sparse));
    assert(!submit(D3DPT_QUADLIST, 4));
    corners[1].x = saved;
    auto &world = d3d_device.transforms[D3DTS_WORLD]._11;
    world = std::numeric_limits<float>::infinity();
    assert(!submit(D3DPT_QUADLIST, 4));
    world = 1;
    assert(omitted.at("a number that no picture can have").draws == 2);
    // So is a mesh of the port that is given the game's camera.
    State state;
    state.view_projection[0] = std::numeric_limits<float>::infinity();
    const auto mesh = std::make_shared<const MeshData>(std::vector<Vertex>(3),
                                                       std::vector<uint32_t>{});
    D3DSurface screen{};
    d3d_device.render_target = &screen;
    assert(!frame.addition(state, mesh));
    d3d_device.render_target = nullptr;
    assert(omitted.at("a number that no picture can have").draws == 3);
    const auto picture = frame.finish();
    const auto &last = picture->draws().back();
    constexpr unsigned compact[]{0, 1, 2, 2, 3};
    assert(last.vertices.size() == 4 &&
           std::ranges::equal(last.indices, compact));
    assert(last.vertices[3].x == 0); // vertex 7. Vertex 3 is at -1.
}

void mirror_clears()
{
    ngb::SourceImages images;
    ngb::SourceFrame frame(images);
    D3DTexture texture[2]{};
    D3DSurface color[2]{}, z[2]{};
    constexpr unsigned color_base = 0x41000, depth_base = 0x52000;
    for (unsigned i = 0; i < 2; ++i) {
        texture[i].Data = color[i].Data = color_base + i;
        z[i].Data = depth_base + i;
        texture[i].Size = color[i].Size = z[i].Size =
            15 | (15 << D3DSIZE_HEIGHT_SHIFT);
        auto &target = mirror_targets[i];
        target.used = 1;
        target.color_texture = &texture[i];
        target.color_surface = &color[i];
        target.depth_surface = &z[i];
    }
    // Clear two targets between draws, then switch back to the first.
    constexpr unsigned both =
        D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL;
    constexpr unsigned target = PUSH_COMMAND(0x20c, 3);
    constexpr unsigned rect = PUSH_COMMAND(0x1d98, 2);
    constexpr unsigned clear = PUSH_COMMAND(NV097_SET_ZSTENCIL_CLEAR_VALUE, 3);
    constexpr unsigned pitch = (64 << 16) | 64;
    constexpr unsigned words[]{
        target,     pitch,    color_base, depth_base,     rect,
        15 << 16,   15 << 16, clear,      0xffffff00,     0xffff3a6d,
        both,       target,   pitch,      color_base + 1, depth_base + 1,
        rect,       15 << 16, 15 << 16,   clear,          0xffffff00,
        0xff26ffb4, both,     target,     pitch,          color_base,
        depth_base};
    d3d_device.render_target = &color[0];
    d3d_device.depth_buffer = &z[0];
    frame.commands(words, std::end(words));
    assert(frame.omitted().empty() && frame.approximated().empty());
    const auto data = std::as_bytes(std::span(corners));
    const auto bad = frame.held_shape(D3DPT_TRIANGLEFAN, data, sizeof(Corner));
    assert(!bad.joined && bad.keep);
    const auto empty = frame.held_shape(
        D3DPT_TRIANGLESTRIP, data.first(sizeof(Corner)), sizeof(Corner));
    assert(!empty.joined && empty.keep);
    D3D__RenderState[D3DRS_CULLMODE] = 0xdead;
    const auto rejected = frame.held_strip(strip);
    assert(!rejected.joined && rejected.keep);
    D3D__RenderState[D3DRS_CULLMODE] = D3DCULL_NONE;
    const auto joined = frame.held_strip(strip);
    assert(joined.joined && joined.keep);

    // Leave that mirror bound on a disabled stage. Even rejecting a later
    // stage cannot seal its drawing pass. Reading it should seal it once.
    d3d_device.render_target = nullptr;
    d3d_device.depth_buffer = &depth;
    d3d_device.textures[3] = &texture[0];
    assert(frame.strip(strip));
    auto &s = D3D__TextureState[0];
    s[D3DTSS_COLOROP] = D3DTOP_SELECTARG1;
    s[D3DTSS_COLORARG1] = D3DTA_TEXTURE;
    d3d_device.textures[0] = &texture[0];
    D3D__TextureState[1][D3DTSS_COLOROP] = 0xdead;
    assert(!frame.strip(strip));
    d3d_device.render_target = &color[0];
    d3d_device.textures[0] = nullptr;
    setup();
    d3d_device.depth_buffer = &z[0];
    assert(frame.held_strip(strip).joined);
    d3d_device.render_target = nullptr;
    d3d_device.textures[3] = nullptr;
    d3d_device.textures[0] = &texture[0];
    s[D3DTSS_COLOROP] = D3DTOP_SELECTARG1;
    s[D3DTSS_COLORARG1] = D3DTA_TEXTURE;
    assert(frame.strip(strip) && frame.strip(strip));
    const auto picture = frame.finish();
    assert(picture->boundaries().size() == 1 && picture->draws().size() == 3);
    const auto first = images.screens.contents(texture[0]);
    const auto second = images.screens.contents(texture[1]);
    assert(first && first->draws().size() == 2 && first->clear()[0] == 1);
    assert(second && second->draws().empty() && second->clear()[1] == 1);
    assert(first->clear()[1] < second->clear()[1]);
    assert(first->clear()[2] < second->clear()[2]);
    mirror_targets[0] = mirror_targets[1] = {};
    d3d_device.textures[0] = nullptr;
    setup();
}

void visibility()
{
    ngb::SourceImages images;
    ngb::SourceFrame frame(images);
    D3D__RenderState[D3DRS_COLORWRITEENABLE] = 0;
    constexpr unsigned start[] = {PUSH_COMMAND(NV097_CLEAR_REPORT_VALUE, 1), 0};
    auto end = [&](unsigned report) {
        const unsigned words[] = {
            PUSH_COMMAND(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE + 4, 1), report};
        frame.commands(words, std::end(words));
    };
    frame.commands(start, std::end(start));
    end(0);
    frame.commands(start, std::end(start));
    D3D__RenderState[D3DRS_CULLMODE] = 0xdead;
    assert(!frame.test_strip(strip));
    D3D__RenderState[D3DRS_CULLMODE] = D3DCULL_NONE;
    end(1);
    frame.commands(start, std::end(start));
    assert(frame.test_strip(strip));
    assert(frame.test_strip(strip));
    end(2);
    frame.commands(start, std::end(start));
    assert(frame.test_strip(strip));
    end(3);
    assert(!frame.test_strip(strip));
    const auto picture = frame.finish();
    const auto draws = picture->draws();
    assert(draws.size() == 3 && draws[0].state.counter == 1 &&
           draws[1].state.counter == 1 && draws[2].state.counter == 2);
    const auto &tests = frame.tests();
    constexpr uint64_t counts[]{91, 7};
    assert(tests.size() == 4 && tests[0].report == 0 && tests[3].report == 3);
    assert(tests[0].samples(counts) == 0 && tests[1].samples(counts) == 0 &&
           tests[2].samples(counts) == 91 && tests[3].samples(counts) == 7);
    setup();
}
} // namespace

unsigned char *ngb::vertex_data(D3DResource *buffer, unsigned bytes)
{
    assert(buffer == &stream && bytes <= sizeof corners);
    return reinterpret_cast<unsigned char *>(corners);
}
unsigned ngb::model_load(const D3DResource *)
{
    return 0;
}
const ngb::content::XprResource &ngb::model_resource(D3DResource *)
{
    std::abort();
}
const unsigned char *ngb::written_texels(const D3DResource *, unsigned &)
{
    return nullptr;
}

int main()
{
    setup();
    quads();
    stages();
    outcomes();
    mirror_clears();
    visibility();
}

// All test targets have 16 four-byte columns. No lighting or mip bias.
unsigned surface_pitch(D3DSurface *surface)
{
    assert(surface->Size == (15 | (15 << D3DSIZE_HEIGHT_SHIFT)));
    return 64;
}
int float_truncate(float x)
{
    assert(x == 0.5F);
    return 0;
}
void power_curve_fit(float, float *, float *)
{
    std::abort();
}
int d3d_matrix_invert(D3DMATRIX *, const D3DMATRIX *, int)
{
    std::abort();
}
void d3d_matrix_multiply(D3DMATRIX *, const D3DMATRIX *, const D3DMATRIX *)
{
    std::abort();
}
void d3d_vector_normalize(D3DVECTOR *)
{
    std::abort();
}
void d3d_vector_transform(D3DVECTOR *, const D3DVECTOR *, float,
                          const D3DMATRIX *)
{
    std::abort();
}
