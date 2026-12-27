// What the picture layer makes of a strip's vertices. The strips are synthetic
// and no disc is read. They pass through the SDK's setters, and the results are
// worked out by hand.
#include "disc_picture.h"
#include "source_frame.h"
#include "math/matrix_stack.h"
#include "render/draw_queue.h"
#include "render/state_cache.h"
#include "ui/draw_list.h"
#include "graphics_memory.h"
#include "d3d8/device.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"
#include <d3d8.h>
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
using ngb::frame::Vertex;
using Vec3 = std::array<float, 3>;

template <class Corner>
void submit(const std::vector<Corner> &corners, unsigned long format,
            std::span<const uint16_t> strip)
{
    const unsigned bytes = unsigned(corners.size() * sizeof(Corner));
    auto *buffer = D3DDevice_CreateVertexBuffer2(bytes);
    std::memcpy(ngb::graphics_data(buffer, buffer->Data, bytes), corners.data(),
                bytes);
    vertex_shader_set_cached(format);
    D3DDevice_SetStreamSource(0, buffer, sizeof(Corner));
    picture_screen("vertices", 0);
    picture_strip(DRAW_GROUP_FRAME, strip);
    D3DDevice_SetStreamSource(0, nullptr, 0);
    assert(!D3DResource_Release(buffer));
}

// The vertices of one strip as the renderer would get them.
template <class Corner>
std::vector<Vertex> converted(const std::vector<Corner> &corners,
                              unsigned long format,
                              std::vector<uint16_t> strip = {0, 1, 2})
{
    submit(corners, format, strip);
    const auto frame = picture_take();
    assert(frame.draws().size() == 1);
    const auto &draw = frame.draws()[0];
    const std::set<uint16_t> unique(strip.begin(), strip.end());
    assert(draw.vertices.size() == unique.size());
    std::vector<Vertex> named;
    for (const auto index : draw.indices) {
        named.push_back(draw.vertices[index]);
    }
    assert(named.size() == strip.size());
    return named;
}

// A strip in the middle of its buffer brings its own vertices and no others.
void check_range()
{
    std::vector<Vec3> corners;
    for (unsigned i = 0; i < 100; ++i) {
        corners.push_back({float(i), 0, 1});
    }
    const auto strip = converted(corners, D3DFVF_XYZ, {41, 40, 43});
    assert(strip[0].x == 41 && strip[1].x == 40 && strip[2].x == 43);
    std::puts("A strip brought only vertices 41, 40 and 43 of 100");
}

struct Lit {
    float x, y, z;
    Vec3 normal;
};
struct Tinted {
    float x, y, z;
    Vec3 normal;
    D3DCOLOR color;
};
constexpr unsigned long lit_format = D3DFVF_XYZ | D3DFVF_NORMAL;

// An eighth of what the screen can tell apart. A narrow highlight is steep, and
// the SDK's square roots are not exact.
constexpr float close = 1 / 2040.0F;

bool same(const char *name, const std::vector<Vertex> &vertices,
          const std::vector<ngb::frame::Color> &expected,
          ngb::frame::Color Vertex::*which = &Vertex::color)
{
    assert(vertices.size() == expected.size());
    bool right = true;
    std::printf("%s", name);
    for (size_t i = 0; i < expected.size(); ++i) {
        const auto &got = vertices[i].*which;
        std::printf(", %.4f %.4f %.4f %.4f", got[0], got[1], got[2], got[3]);
        for (unsigned n = 0; n < got.size(); ++n) {
            right &= std::fabs(got[n] - expected[i][n]) < close;
        }
    }
    std::puts(right ? "" : ", WRONG");
    std::fflush(stdout);
    return right;
}

// An unsupported state omits one draw and preserves the state and its value.
template <class Corner>
bool rejected(const char *name, const std::vector<Corner> &corners,
              unsigned long format, std::optional<unsigned> value = {})
{
    constexpr uint16_t strip[]{0, 1, 2};
    submit(corners, format, strip);
    const auto &source = picture_under_way();
    const auto &losses = source.omitted();
    const auto loss = losses.find(name);
    const bool named = losses.size() == 1 && loss != losses.end() &&
                       loss->second.draws == 1 &&
                       (!value || loss->second.first->value == *value) &&
                       source.approximated().empty();
    const bool empty = picture_take().draws().empty();
    std::printf("Strip left out for %s%s\n", name,
                named && empty ? "" : ", WRONG");
    return named && empty;
}

// A model of three bones brings two weights, and the last bone gets the rest.
// The second bone turns the model's x upward, and the third turns it away from
// the camera and moves it there. The light comes from above.
bool check_three_bones(const Matrix &second)
{
    struct Joined {
        float x, y, z, first, second;
        Vec3 normal;
    };
    constexpr unsigned long format = D3DFVF_XYZB2 | D3DFVF_NORMAL;
    auto set = [](int state, unsigned value) {
        render_state_set_cached(state, value);
    };
    Matrix third = matrix_base;
    third._11 = third._33 = 0;
    third._13 = 1;
    third._31 = -1;
    third._43 = 8;
    transform_set(D3DTS_WORLD1, &second);
    transform_set(D3DTS_WORLD2, &third);
    constexpr Vec3 across{1, 0, 0};
    const std::vector<Joined> bones{{1, 0, 0, 0, 1, across},
                                    {1, 0, 0, 0, 0, across},
                                    {1, 0, 0, 0.125F, 0.25F, across}};
    set(D3DRS_VERTEXBLEND, 3);
    const auto got = converted(bones, format);
    bool right = same("Three bones", got,
                      {{0.25F, 0.25F, 0.5F, 0.6F},
                       {0, 0, 0, 0.6F},
                       {0.0625F, 0.0625F, 0.125F, 0.6F}});
    const std::vector<std::array<float, 6>> places{
        {0, 1, 0, 0, 1, 0},
        {0, 0, 9, 0, 0, 1},
        {0.125F, 0.25F, 5.625F, 0.125F, 0.25F, 0.625F}};
    for (size_t i = 0; i < places.size(); ++i) {
        const auto &v = got[i];
        const std::array<float, 6> at{v.x, v.y, v.z, v.nx, v.ny, v.nz};
        if (at != places[i]) {
            std::printf("Three bones put vertex %zu at %g %g %g, WRONG\n", i,
                        v.x, v.y, v.z);
            right = false;
        }
    }
    // The normal of the last vertex is 0.684653 long.
    constexpr float leaning = 0.365148F;
    set(D3DRS_NORMALIZENORMALS, 1);
    right &= same("Three bones, unit normals", converted(bones, format),
                  {{0.25F, 0.25F, 0.5F, 0.6F},
                   {0, 0, 0, 0.6F},
                   {leaning / 4, leaning / 4, leaning / 2, 0.6F}});
    set(D3DRS_NORMALIZENORMALS, 0);
    // Vertices without weights can follow, but only onto one place.
    const std::vector<Lit> bare(3, {1, 0, 0, across});
    right &= rejected("vertex blend", bare, lit_format, 3);
    transform_set(D3DTS_WORLD1, &matrix_base);
    right &= rejected("vertex blend", bare, lit_format, 3);
    transform_set(D3DTS_WORLD2, &matrix_base);
    right &= converted(bare, lit_format)[0].x == 1;
    // No model of the game asks for these.
    for (const unsigned mode : {0, 1, 2, 4, 5}) {
        set(D3DRS_VERTEXBLEND, mode);
        right &= rejected("vertex blend", bones, format, mode);
    }
    set(D3DRS_VERTEXBLEND, 5);
    right &= rejected("vertex input", std::vector<std::array<float, 9>>(3),
                      D3DFVF_XYZB3 | D3DFVF_NORMAL, 1);
    set(D3DRS_VERTEXBLEND, D3DVBF_DISABLE);
    transform_set(D3DTS_WORLD1, &second);
    return right;
}

void put_light(const D3DLIGHT8 &light)
{
    assert(!D3DDevice_SetLight(0, &light));
    assert(!D3DDevice_LightEnable(0, 1));
}

// A light straight down onto the world, and one 2 above its center.
D3DLIGHT8 light_down()
{
    D3DLIGHT8 light{};
    light.Type = D3DLIGHT_DIRECTIONAL;
    light.Direction = {0, -3, 0};
    light.Diffuse = {0.5F, 0.25F, 1, 1};
    return light;
}

D3DLIGHT8 light_above()
{
    D3DLIGHT8 light{};
    light.Type = D3DLIGHT_POINT;
    light.Position = {0, 2, 0};
    light.Range = 5;
    light.Attenuation[0] = 1;
    light.Attenuation[1] = 0.25F;
    light.Attenuation[2] = 0.125F;
    light.Diffuse = {0.8F, 0.4F, 1, 1};
    light.Ambient = {0.2F, 0, 0, 1};
    return light;
}

// The colors that lights, material and vertices make together, in the space of
// a camera that looks along the world's x.
bool check_lights()
{
    constexpr Vec3 up{0, 1, 0}, down{0, -1, 0}, slant{0.8F, 0.6F, 0};
    Matrix view = matrix_base;
    view._11 = view._33 = 0;
    view._13 = 1;
    view._31 = -1;
    view._43 = 7;
    transform_set(D3DTS_VIEW, &view);
    transform_set(D3DTS_WORLD, &matrix_base);
    auto set = [](unsigned state, unsigned value) {
        render_state_set_cached(D3DRENDERSTATETYPE(state), value);
    };
    set(D3DRS_LIGHTING, 1);
    set(D3DRS_NORMALIZENORMALS, 0);
    set(D3DRS_AMBIENT, 0xffff3300); // 1, 0.2 and 0
    auto &material = D3D__pDevice->materials[0];
    material = {};
    material.Diffuse = {0.5F, 1, 0.5F, 0.6F};
    material.Ambient = {0.25F, 0.5F, 1, 1};
    material.Emissive = {0, 0.1F, 0, 0};
    const std::vector<Lit> flat{
        {0, 0, 0, up}, {1, 0, 0, slant}, {0, 0, 1, down}};
    bool right = true;
    // The ambient light alone makes 0.25, 0.1 and 0, and the glow 0.1 of green.
    right &= same("No lights", converted(flat, lit_format),
                  {{0.25F, 0.2F, 0, 0.6F},
                   {0.25F, 0.2F, 0, 0.6F},
                   {0.25F, 0.2F, 0, 0.6F}});
    put_light(light_down());
    right &= same("A light from above", converted(flat, lit_format),
                  {{0.5F, 0.45F, 0.5F, 0.6F},
                   {0.4F, 0.35F, 0.3F, 0.6F},
                   {0.25F, 0.2F, 0, 0.6F}});
    // More light than a color holds is cut off.
    material.Emissive = {0.7F, 0, 0, 0};
    right &= same("Too much light", converted(flat, lit_format),
                  {{1, 0.35F, 0.5F, 0.6F},
                   {1, 0.25F, 0.3F, 0.6F},
                   {0.95F, 0.1F, 0, 0.6F}});
    material.Emissive = {};

    // Twice as large, a normal keeps half its length until the game asks for
    // unit normals. Twice as wide, it also turns.
    auto resize = [&](float x, float y, float z) {
        Matrix world{};
        world._11 = x;
        world._22 = y;
        world._33 = z;
        world._44 = 1;
        transform_set(D3DTS_WORLD, &world);
    };
    auto resized = [&](float x, float y, float z) {
        resize(x, y, z);
        return converted(flat, lit_format);
    };
    set(D3DRS_AMBIENT, 0);
    right &= same("Twice the size", resized(2, 2, 2),
                  {{0.125F, 0.125F, 0.25F, 0.6F},
                   {0.075F, 0.075F, 0.15F, 0.6F},
                   {0, 0, 0, 0.6F}});
    right &= same("Twice as high", resized(1, 2, 1),
                  {{0.125F, 0.125F, 0.25F, 0.6F},
                   {0.075F, 0.075F, 0.15F, 0.6F},
                   {0, 0, 0, 0.6F}});
    set(D3DRS_NORMALIZENORMALS, 1);
    right &= same("Twice the size, unit normals", resized(2, 2, 2),
                  {{0.25F, 0.25F, 0.5F, 0.6F},
                   {0.15F, 0.15F, 0.3F, 0.6F},
                   {0, 0, 0, 0.6F}});
    // The slanted normal becomes 0.8 and 0.3 over the root of 0.73.
    constexpr float lean = 0.351123F;
    right &= same("Twice as high, unit normals", resized(1, 2, 1),
                  {{0.25F, 0.25F, 0.5F, 0.6F},
                   {lean / 4, lean / 4, lean / 2, 0.6F},
                   {0, 0, 0, 0.6F}});
    right &= same("Mirrored", resized(-1, 1, 1),
                  {{0.25F, 0.25F, 0.5F, 0.6F},
                   {0.15F, 0.15F, 0.3F, 0.6F},
                   {0, 0, 0, 0.6F}});
    resize(1, 0, 1);
    right &= rejected("normals under a flat matrix", flat, lit_format);

    // Two bones share a vertex. The second turns the model's x upward. A
    // quarter and three quarters make a normal of that much, 0.790569 long.
    struct Blended {
        float x, y, z, share;
        Vec3 normal;
    };
    Matrix turned = matrix_base;
    turned._11 = turned._22 = 0;
    turned._12 = 1;
    turned._21 = -1;
    transform_set(D3DTS_WORLD, &matrix_base);
    transform_set(D3DTS_WORLD1, &turned);
    constexpr Vec3 across{1, 0, 0};
    const std::vector<Blended> bones{
        {0, 0, 0, 1, across}, {1, 0, 0, 0, across}, {0, 0, 1, 0.25F, across}};
    auto blended = [&] {
        set(D3DRS_VERTEXBLEND, 1);
        auto result = converted(bones, D3DFVF_XYZB1 | D3DFVF_NORMAL);
        set(D3DRS_VERTEXBLEND, D3DVBF_DISABLE);
        return result;
    };
    constexpr float shared = 0.948683F;
    right &= same("Two bones, unit normals", blended(),
                  {{0, 0, 0, 0.6F},
                   {0.25F, 0.25F, 0.5F, 0.6F},
                   {shared / 4, shared / 4, shared / 2, 0.6F}});
    // Twice the size, the second bone's normal counts four times as much. The
    // SDK leaves out its determinant of 8 but not the half.
    turned._12 = 2;
    turned._21 = -2;
    turned._33 = 2;
    transform_set(D3DTS_WORLD1, &turned);
    constexpr float heavy = 0.996546F;
    right &= same("Two bones of two sizes, unit normals", blended(),
                  {{0, 0, 0, 0.6F},
                   {0.25F, 0.25F, 0.5F, 0.6F},
                   {heavy / 4, heavy / 4, heavy / 2, 0.6F}});
    turned._12 = 1;
    turned._21 = -1;
    turned._33 = 1;
    transform_set(D3DTS_WORLD1, &turned);
    set(D3DRS_NORMALIZENORMALS, 0);
    right &= same("Two bones", blended(),
                  {{0, 0, 0, 0.6F},
                   {0.25F, 0.25F, 0.5F, 0.6F},
                   {0.1875F, 0.1875F, 0.375F, 0.6F}});
    right &= check_three_bones(turned);

    // The lamp stands 2, 4 and 6 above these. It reaches 5, and its light falls
    // to a half and to a quarter on the way. Each model is made elsewhere and
    // moved there, with its x turned upward, by one matrix or by two.
    const std::vector<Lit> steps{
        {-7, 0, 0, across}, {-9, 0, 0, across}, {-11, 0, 0, across}};
    const std::vector<Blended> bent{{-7, 0, 0, 1, across},
                                    {-9, 0, 0, 0.5F, across},
                                    {-11, 0, 0, 0, across}};
    turned._42 = 7;
    transform_set(D3DTS_WORLD, &turned);
    transform_set(D3DTS_WORLD1, &turned);
    material.Ambient = {0.5F, 0.5F, 0.5F, 1};
    put_light(light_above());
    const std::vector<ngb::frame::Color> fallen{{0.25F, 0.2F, 0.25F, 0.6F},
                                                {0.125F, 0.1F, 0.125F, 0.6F},
                                                {0, 0, 0, 0.6F}};
    right &= same("A lamp and its range", converted(steps, lit_format), fallen);
    set(D3DRS_VERTEXBLEND, 1);
    right &= same("The same between two bones",
                  converted(bent, D3DFVF_XYZB1 | D3DFVF_NORMAL), fallen);
    set(D3DRS_VERTEXBLEND, D3DVBF_DISABLE);
    transform_set(D3DTS_WORLD, &matrix_base);
    D3DDevice_LightEnable(0, 0);

    // The vertex can replace the material's ambient and diffuse color. The
    // second also decides how opaque the surface is.
    const std::vector<Tinted> tinted(3, {0, 0, 0, up, 0x66ff9933});
    constexpr unsigned long tinted_format = lit_format | D3DFVF_DIFFUSE;
    auto one = [&](const char *name, ngb::frame::Color expected) {
        return same(name, converted(tinted, tinted_format),
                    {expected, expected, expected});
    };
    set(D3DRS_AMBIENT, 0xff336699); // 0.2, 0.4 and 0.6
    set(D3DRS_COLORVERTEX, 1);
    set(D3DRS_AMBIENTMATERIALSOURCE, 1);
    set(D3DRS_DIFFUSEMATERIALSOURCE, 0);
    right &= one("Ambient color of the vertex", {0.2F, 0.24F, 0.12F, 0.6F});
    set(D3DRS_DIFFUSEMATERIALSOURCE, 1);
    right &= one("Both colors of the vertex", {0.2F, 0.24F, 0.12F, 0.4F});
    put_light(light_down());
    right &= one("Both under a light", {0.7F, 0.39F, 0.32F, 0.4F});
    D3DDevice_LightEnable(0, 0);
    // The game's impact effect shines without limit for its first step. The
    // chip still gives nothing to a surface that faces away, or to a color of
    // zero from the vertex. The material's zero is the SDK's to multiply, which
    // leaves no number, and the chip shows that as a full color.
    auto burst = light_down();
    burst.Diffuse = {INFINITY, INFINITY, 0.5F, 1};
    put_light(burst);
    set(D3DRS_AMBIENT, 0);
    set(D3DRS_AMBIENTMATERIALSOURCE, 0);
    const std::vector<Tinted> black(3, {0, 0, 0, up, 0x66ff0033});
    right &= same("An infinite light on a vertex color",
                  converted(black, tinted_format),
                  {{1, 0, 0.1F, 0.4F}, {1, 0, 0.1F, 0.4F}, {1, 0, 0.1F, 0.4F}});
    set(D3DRS_DIFFUSEMATERIALSOURCE, 0);
    material.Diffuse = {0.5F, 0, 0.5F, 0.6F};
    right &=
        same("An infinite light on a material", converted(flat, lit_format),
             {{1, 1, 0.25F, 0.6F}, {1, 1, 0.15F, 0.6F}, {0, 0, 0, 0.6F}});
    material.Diffuse = {0.5F, 1, 0.5F, 0.6F};
    set(D3DRS_DIFFUSEMATERIALSOURCE, 1);
    set(D3DRS_AMBIENT, 0xff336699);
    D3DDevice_LightEnable(0, 0);
    set(D3DRS_AMBIENTMATERIALSOURCE, 2);
    right &= one("A second color the vertex lacks", {0.1F, 0.2F, 0.3F, 0.4F});
    set(D3DRS_COLORVERTEX, 0);
    right &= one("Vertex colors off", {0.1F, 0.2F, 0.3F, 0.6F});
    set(D3DRS_LIGHTING, 0);
    right &= one("Lighting off", {1, 0.6F, 0.2F, 0.4F});
    set(D3DRS_LIGHTING, 1);

    set(D3DRS_COLORVERTEX, 1);
    set(D3DRS_AMBIENTMATERIALSOURCE, 1);
    set(D3DRS_EMISSIVEMATERIALSOURCE, 1);
    right &=
        rejected("ambient and emissive vertex color", tinted, tinted_format);
    set(D3DRS_EMISSIVEMATERIALSOURCE, 0);
    set(D3DRS_AMBIENTMATERIALSOURCE, 0);
    set(D3DRS_DIFFUSEMATERIALSOURCE, 3);
    right &= rejected("material color source", tinted, tinted_format);
    set(D3DRS_DIFFUSEMATERIALSOURCE, 0);
    // Nothing in this target calls the setters of these two.
    D3D__RenderState[D3DRS_TWOSIDEDLIGHTING] = 1;
    right &= rejected("two-sided light", flat, lit_format);
    D3D__RenderState[D3DRS_TWOSIDEDLIGHTING] = 0;
    auto &mode = D3D__pDevice->constant_mode;
    const auto old_mode = std::exchange(mode, D3DSCM_192CONSTANTS);
    right &= rejected("light beside a program's constants", flat, lit_format);
    mode = old_mode;
    auto light = light_above();
    light.Attenuation[1] = -1;
    put_light(light);
    right &= rejected("light that grows with distance", flat, lit_format);
    light = light_down();
    light.Type = D3DLIGHT_SPOT;
    light.Theta = 0.5F;
    light.Phi = 1;
    light.Falloff = 1;
    put_light(light);
    right &= rejected("spot light", flat, lit_format);
    put_light(light_down());
    D3DDevice_LightEnable(0, 0);
    set(D3DRS_LIGHTING, 0);
    transform_set(D3DTS_VIEW, &matrix_base);
    return right;
}

// The chip gives vertices without normals the last one it read, which belongs
// to the last vertex that the last strip named.
bool check_kept_normal()
{
    constexpr Vec3 up{0, 1, 0}, down{0, -1, 0}, leaning{0.8F, 0.6F, 0};
    const std::vector<Vec3> bare{{0, 0, 0}, {1, 0, 0}, {0, 0, 1}};
    auto set = [](unsigned state, unsigned value) {
        render_state_set_cached(D3DRENDERSTATETYPE(state), value);
    };
    set(D3DRS_LIGHTING, 1);
    set(D3DRS_AMBIENT, 0);
    set(D3DRS_NORMALIZENORMALS, 0);
    set(D3DRS_COLORVERTEX, 0);
    auto &material = D3D__pDevice->materials[0];
    material = {};
    material.Diffuse = {1, 1, 0.5F, 0.6F};
    put_light(light_down());
    auto lit = [&](const char *name, ngb::frame::Color expected) {
        return same(name, converted(bare, D3DFVF_XYZ),
                    {expected, expected, expected});
    };
    auto refused = [&] {
        return rejected("vertices without normals", bare, D3DFVF_XYZ);
    };
    // No strip has brought a normal yet, so the picture goes without this one.
    auto *early = D3DDevice_CreateVertexBuffer2(sizeof(Vec3));
    vertex_shader_set_cached(D3DFVF_XYZ);
    D3DDevice_SetStreamSource(0, early, sizeof(Vec3));
    picture_screen("vertices", 0);
    picture_strip(DRAW_GROUP_FRAME, std::array<uint16_t, 3>{});
    bool right =
        picture_untranslated() == std::map<std::string_view, unsigned>{
                                      {"vertices before the first normal", 1}};
    right &= picture_take().draws().empty();
    std::printf("A strip before the first normal was%s left out and named\n",
                right ? "" : " NOT");
    D3DDevice_SetStreamSource(0, nullptr, 0);
    assert(!D3DResource_Release(early));
    const std::vector<Lit> three{
        {0, 0, 0, up}, {1, 0, 0, leaning}, {0, 0, 1, down}};
    converted(three, lit_format, {2, 0, 1});
    right &=
        lit("The normal of the vertex named last", {0.3F, 0.15F, 0.3F, 0.6F});
    // It takes the place of the model's own normals, so it turns and shrinks
    // with the model that lacks them.
    Matrix twice = matrix_base;
    twice._11 = twice._22 = twice._33 = 2;
    transform_set(D3DTS_WORLD, &twice);
    right &= lit("The same on a model of twice the size",
                 {0.15F, 0.075F, 0.15F, 0.6F});
    transform_set(D3DTS_WORLD, &matrix_base);

    // The chip also reads vertices from memory, strips that are in no picture
    // and those of the game's own vertex programs.
    vertex_shader_set_cached(lit_format);
    picture_inline(D3DPT_TRIANGLESTRIP, 3, three.data(), sizeof(Lit));
    right &= lit("After vertices from memory", {0, 0, 0, 0.6F});
    const unsigned bytes = unsigned(three.size() * sizeof(Lit));
    auto *buffer = D3DDevice_CreateVertexBuffer2(bytes);
    std::memcpy(ngb::graphics_data(buffer, buffer->Data, bytes), three.data(),
                bytes);
    vertex_shader_set_cached(lit_format);
    D3DDevice_SetStreamSource(0, buffer, sizeof(Lit));
    const uint16_t strip[]{2, 1, 0};
    picture_strip(DRAW_GROUP_FRAME, strip);
    right &= lit("After a strip in no picture", {0.5F, 0.25F, 0.5F, 0.6F});
    auto other = [&](auto change) {
        vertex_shader_set_cached(lit_format);
        D3DDevice_SetStreamSource(0, buffer, sizeof(Lit));
        VertexShader layout = *D3D__pDevice->vertex_shader;
        change(layout);
        auto *shader = std::exchange(D3D__pDevice->vertex_shader, &layout);
        picture_strip(DRAW_GROUP_FRAME, strip);
        D3D__pDevice->vertex_shader = shader;
    };
    other([](VertexShader &program) {
        program.flags |= VERTEX_SHADER_PROGRAM;
        program.inputs[VERTEX_INPUT_NORMAL].format = D3DVSDT_NORMPACKED3;
    });
    right &= refused();
    // Nor is there a normal to keep when the vertex ends before it, or when it
    // comes from a stream of its own.
    other([](VertexShader &) {});
    vertex_shader_set_cached(lit_format);
    picture_inline(D3DPT_TRIANGLESTRIP, 3, three.data(), sizeof(Vec3));
    right &= refused();
    other([](VertexShader &) {});
    right &= lit("After a strip like the first", {0.5F, 0.25F, 0.5F, 0.6F});
    other([](VertexShader &layout) {
        layout.inputs[VERTEX_INPUT_NORMAL].stream = 1;
    });
    right &= refused();
    D3DDevice_SetStreamSource(0, nullptr, 0);
    assert(!D3DResource_Release(buffer));
    D3DDevice_LightEnable(0, 0);
    set(D3DRS_LIGHTING, 0);
    set(D3DRS_COLORVERTEX, 1);
    return right;
}

// Highlights go into a color of their own. The camera looks along the world's
// x, so a viewer without a place is toward the negative x.
bool check_highlights()
{
    constexpr float root = 0.70710678F;
    constexpr Vec3 up{0, 1, 0}, middle{-root, root, 0}, under{-0.8F, -0.6F, 0};
    const std::vector<Lit> flat{
        {0, 0, 0, middle}, {1, 0, 0, up}, {0, 0, 1, under}};
    Matrix view = matrix_base;
    view._11 = view._33 = 0;
    view._13 = 1;
    view._31 = -1;
    view._43 = 7;
    transform_set(D3DTS_VIEW, &view);
    transform_set(D3DTS_WORLD, &matrix_base);
    auto set = [](unsigned state, unsigned value) {
        render_state_set_cached(D3DRENDERSTATETYPE(state), value);
    };
    set(D3DRS_LIGHTING, 1);
    set(D3DRS_AMBIENT, 0);
    set(D3DRS_NORMALIZENORMALS, 0);
    set(D3DRS_COLORVERTEX, 1);
    set(D3DRS_AMBIENTMATERIALSOURCE, 0);
    set(D3DRS_DIFFUSEMATERIALSOURCE, 0);
    set(D3DRS_SPECULARMATERIALSOURCE, 0);
    auto &material = D3D__pDevice->materials[0];
    material = {};
    material.Specular = {0.5F, 1, 0.25F, 1};
    auto light = light_down();
    light.Specular = {0.8F, 0.6F, 1, 1};
    put_light(light);
    auto shine = [&](const char *name,
                     const std::vector<ngb::frame::Color> &expected) {
        return same(name, converted(flat, lit_format), expected,
                    &Vertex::specular);
    };
    bool right = shine("Highlights off", {{}, {}, {}});
    set(D3DRS_SPECULARENABLE, 1);
    // Between the light and the viewer every power gives one. A high one gives
    // nothing at 45 degrees from there. The third normal faces the middle, but
    // turns away from the light.
    material.Power = 32;
    right &= shine("A narrow highlight", {{0.4F, 0.6F, 0.25F, 0}, {}, {}});
    material.Power = 0;
    right &= shine("The widest highlight",
                   {{0.4F, 0.6F, 0.25F, 0}, {0.4F, 0.6F, 0.25F, 0}, {}});
    // Under a power of 1 the SDK makes the curve without its tables. For a half
    // it is (x - 1/4096) / (0.5001221 x + 0.4996338), and x is root.
    material.Power = 0.5F;
    constexpr float wide = 0.8284127F;
    right &=
        shine("A power of a half", {{0.4F, 0.6F, 0.25F, 0},
                                    {0.4F * wide, 0.6F * wide, 0.25F * wide, 0},
                                    {}});
    light.Specular = {8, 6, 10, 1};
    put_light(light);
    right &= shine("More than a color holds", {{1, 1, 1, 0}, {1, 1, 1, 0}, {}});

    light.Specular = {INFINITY, INFINITY, 0, 1};
    put_light(light);
    material.Specular = {0.5F, 0, 0.25F, 1};
    material.Power = 32;
    right &= shine("An infinite highlight", {{1, 1, 0, 0}, {}, {}});

    // Published captures of an Xbox draw this curve in white for normals of
    // four lengths. The first shows nothing and the second 2 of 255. The third
    // is full and the last shows nothing again.
    light.Specular = material.Specular = {1, 1, 1, 1};
    put_light(light);
    material.Power = 125;
    auto length = [&](const char *name, float by, float expected) {
        const std::vector<Lit> scaled(3, {0, 0, 0, {-root * by, root * by, 0}});
        const ngb::frame::Color all{expected, expected, expected, 0};
        return same(name, converted(scaled, lit_format), {all, all, all},
                    &Vertex::specular);
    };
    right &= length("A normal of 0.972", 0.972F, 0);
    right &= length("A normal of 0.973", 0.973F, 0.0073F);
    right &= length("A normal of 1.008", 1.008F, 1);
    right &= length("A normal of 1.009", 1.009F, 0);
    material.Specular = {0.5F, 1, 0.25F, 1};

    // A lamp 2 above the center, at half its light. Its highlight stands where
    // the normal points at the lamp, wherever the viewer is.
    light = light_above();
    light.Specular = {0.8F, 0.6F, 1, 1};
    put_light(light);
    material.Power = 32;
    const std::vector<Lit> below{
        {0, 0, 0, up}, {0, 0, 0, middle}, {0, -4, 0, up}};
    right &= same("The highlight of a lamp", converted(below, lit_format),
                  {{0.2F, 0.3F, 0.125F, 0}, {}, {}}, &Vertex::specular);

    // A vertex can bring the material's highlight color, or one of its own
    // where nothing is lit.
    struct Shiny {
        float x, y, z;
        Vec3 normal;
        D3DCOLOR color, specular;
    };
    const std::vector<Shiny> own(3, {0, 0, 0, up, 0xffffffff, 0x80ff9933});
    auto brought = [&](const char *name, ngb::frame::Color expected) {
        return same(
            name, converted(own, lit_format | D3DFVF_DIFFUSE | D3DFVF_SPECULAR),
            {expected, expected, expected}, &Vertex::specular);
    };
    set(D3DRS_SPECULARMATERIALSOURCE, 2);
    right &= brought("Highlight color of the vertex", {0.4F, 0.18F, 0.1F, 0});
    set(D3DRS_SPECULARMATERIALSOURCE, 0);
    D3DDevice_LightEnable(0, 0);
    right &= brought("No light to shine", {});
    set(D3DRS_LIGHTING, 0);
    right &= brought("Unlit", {1, 0.6F, 0.2F, 128 / 255.0F});
    set(D3DRS_SPECULARENABLE, 0);
    right &= brought("Unlit with highlights off", {});

    set(D3DRS_LIGHTING, 1);
    set(D3DRS_SPECULARENABLE, 1);
    put_light(light_down());
    auto refused = [&](const char *name) {
        return rejected(name, flat, lit_format);
    };
    set(D3DRS_LOCALVIEWER, 1);
    right &= refused("highlights for a near viewer");
    set(D3DRS_LOCALVIEWER, 0);
    for (const float power : {2000.0F, -1.0F, NAN}) {
        material.Power = power;
        right &= refused("power of a highlight");
    }
    material = {};
    set(D3DRS_SPECULARENABLE, 0);
    D3DDevice_LightEnable(0, 0);
    set(D3DRS_LIGHTING, 0);
    transform_set(D3DTS_VIEW, &matrix_base);
    return right;
}
} // namespace

void check_strip_vertices()
{
    matrix_stack_reset();
    transform_set(D3DTS_VIEW, &matrix_base);
    transform_set(D3DTS_PROJECTION, &matrix_base);
    // Every stage lets the vertex color through.
    draw_list_states_set(0);
    texture_stage_state_set_cached(0, D3DTSS_COLORARG2, D3DTA_CURRENT);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAARG2, D3DTA_CURRENT);
    check_range();
    const bool kept = check_kept_normal();
    const bool lights = check_lights();
    const bool highlights = check_highlights();
    assert(kept && lights && highlights);
}
