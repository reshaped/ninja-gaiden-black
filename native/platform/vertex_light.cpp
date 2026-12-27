#include "vertex_light.h"
#include "source_frame.h"
#include <d3d8.h>
#include "d3d8/device.h"
#include "d3d8/light.h"
#include "d3d8/math.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"

#include <cfloat>
#include <cmath>

namespace ngb
{
namespace
{
// What light_kinds holds for each slot, in two bits.
enum LightKind { none, directional, point, spot };

float dot(const Vec &a, const Vec &b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

Vec vec(const D3DVECTOR &v)
{
    return {v.x, v.y, v.z};
}

frame::Color color(const D3DCOLORVALUE &c)
{
    return {c.r, c.g, c.b, c.a};
}

Vec scaled(const Vec &v, float by)
{
    return {v[0] * by, v[1] * by, v[2] * by};
}

// On the chip nothing times anything is nothing, even times infinity. The game
// can make a light that bright, as effect_impact_update divides by the age of
// an effect that has just begun.
float chip_product(float a, float b)
{
    return a == 0 || b == 0 ? 0 : a * b;
}

// The chip cuts a color to what the screen can show, and takes one that is no
// number for a full one.
float cut(float color)
{
    return color < 1 ? std::fmax(color, 0.0F) : 1;
}
} // namespace

// transforms_send in sdk/d3d8/send/lighting.cpp gives the chip the inverse of
// each matrix, and the chip multiplies the normal by its transpose. When the
// game asks for unit normals the SDK leaves out the division by the
// determinant, so the lengths differ before the chip blends them.
EyeNormals::EyeNormals(unsigned bones)
    : bones_(bones), normalize_(D3D__RenderState[D3DRS_NORMALIZENORMALS])
{
    const auto *transforms = D3D__pDevice->transforms;
    for (unsigned i = 0; i < bones; ++i) {
        alignas(16) D3DMATRIX eye;
        d3d_matrix_multiply(&eye, &transforms[D3DTS_WORLD + i],
                            &transforms[D3DTS_VIEW]);
        if (d3d_matrix_invert(&inverses_[i], &eye, !normalize_)) {
            unsupported("normals under a flat matrix", i);
        }
    }
}

Vec EyeNormals::turn(const Vec &normal, const Shares &shares) const
{
    Vec turned{};
    for (unsigned i = 0; i < bones_; ++i) {
        for (unsigned axis = 0; axis < 3; ++axis) {
            const auto *row = inverses_[i].m[axis];
            turned[axis] +=
                shares[i] *
                (normal[0] * row[0] + normal[1] * row[1] + normal[2] * row[2]);
        }
    }
    const float square = dot(turned, turned);
    return normalize_ && square > 0 ? scaled(turned, 1 / std::sqrt(square))
                                    : turned;
}

// The game sets no other viewer than the one the chip starts with, at the
// camera's own place.
Vec reflection(const Vec &eye, const Vec &normal)
{
    const auto view =
        scaled(eye, 1 / std::fmax(std::sqrt(dot(eye, eye)), FLT_MIN));
    const auto back = scaled(normal, 2 * dot(normal, view));
    return {view[0] - back[0], view[1] - back[1], view[2] - back[2]};
}

VertexLight::VertexLight()
    : lit_(D3D__RenderState[D3DRS_LIGHTING]),
      shiny_(D3D__RenderState[D3DRS_SPECULARENABLE])
{
    if (!lit_) {
        return;
    }
    const auto &r = D3D__RenderState;
    const auto &device = *D3D__pDevice;
    if (device.constant_mode == D3DSCM_192CONSTANTS) {
        unsupported("light beside a program's constants", device.constant_mode);
    }
    if (r[D3DRS_TWOSIDEDLIGHTING]) {
        unsupported("two-sided light", r[D3DRS_TWOSIDEDLIGHTING]);
    }
    const auto &material = device.materials[0];
    ambient_ = source(D3DRS_AMBIENTMATERIALSOURCE, material.Ambient);
    diffuse_ = source(D3DRS_DIFFUSEMATERIALSOURCE, material.Diffuse);
    specular_ = source(D3DRS_SPECULARMATERIALSOURCE, material.Specular);
    emissive_ = source(D3DRS_EMISSIVEMATERIALSOURCE, material.Emissive);
    if (ambient_.from && emissive_.from) {
        // The chip multiplies one color by the vertex's, not two.
        unsupported("ambient and emissive vertex color", emissive_.from);
    }
    const unsigned scene = r[D3DRS_AMBIENT];
    scene_ =
        ambient_.sent({(scene >> 16 & 255) / 255.F, (scene >> 8 & 255) / 255.F,
                       (scene & 255) / 255.F, 1});
    for (unsigned slot = 0; slot < lamps_.size(); ++slot) {
        add(slot);
    }
    if (!shiny_ || !lamp_count_) {
        return;
    }
    if (r[D3DRS_LOCALVIEWER]) {
        unsupported("highlights for a near viewer", r[D3DRS_LOCALVIEWER]);
    }
    // The SDK reads past its tables just above this power.
    if (!(material.Power >= 0 && material.Power < 1290)) {
        unsupported("power of a highlight", float_bits(material.Power));
    }
    power_curve_fit(material.Power, &curve_[0], &curve_[1]);
    curve_[2] = 1 + curve_[0] - curve_[1];
}

// The chip has no power function. The SDK fits it this curve, which leaves zero
// before 1 and reaches 1 there. For a longer normal it goes on to rise, until
// the divisor reaches zero, and past that the chip gives nothing.
float VertexLight::highlight(float x) const
{
    const float rise = x + curve_[0], run = x * curve_[1] + curve_[2];
    return rise > 0 && run > 0 ? rise / run : 0;
}

// color_material_sources in sdk/d3d8/send/lighting.cpp falls back on the
// material for a color that the vertices lack.
VertexLight::Source VertexLight::source(unsigned state,
                                        const D3DCOLORVALUE &material)
{
    const unsigned flags = D3D__pDevice->vertex_shader->flags;
    unsigned from =
        D3D__RenderState[D3DRS_COLORVERTEX] ? D3D__RenderState[state] : 0;
    if ((from == 1 && !(flags & VERTEX_SHADER_DIFFUSE)) ||
        (from == 2 && !(flags & VERTEX_SHADER_SPECULAR))) {
        from = 0;
    }
    if (from > 2) {
        unsupported("material color source", from);
    }
    return {from, color(material)};
}

Vec VertexLight::Source::sent(const D3DCOLORVALUE &light) const
{
    if (from) {
        return {light.r, light.g, light.b};
    }
    return {material[0] * light.r, material[1] * light.g,
            material[2] * light.b};
}

float VertexLight::Source::finish(float sum, const VertexColors &vertex,
                                  unsigned i) const
{
    return from ? chip_product(sum, pick(vertex)[i]) : sum;
}

void VertexLight::add(unsigned slot)
{
    const auto &device = *D3D__pDevice;
    const unsigned kind = device.light_kinds >> 2 * slot & 3;
    if (kind == none) {
        return;
    }
    const auto &entry = *device.lights_on[slot];
    const auto &light = entry.light;
    const auto &view = device.transforms[D3DTS_VIEW];
    auto &lamp = lamps_[lamp_count_++];
    lamp.local = kind == point;
    lamp.ambient = ambient_.sent(light.Ambient);
    lamp.diffuse = diffuse_.sent(light.Diffuse);
    lamp.specular = specular_.sent(light.Specular);
    D3DVECTOR to;
    if (kind == directional) {
        d3d_vector_transform(&to, &entry.direction, 0, &view);
        d3d_vector_normalize(&to);
        D3DVECTOR half{to.x, to.y, to.z - 1};
        d3d_vector_normalize(&half);
        lamp.half = vec(half);
    } else if (kind == point) {
        d3d_vector_transform(&to, &light.Position, 1, &view);
        lamp.range = light.Range;
        for (unsigned i = 0; i < lamp.fade.size(); ++i) {
            lamp.fade[i] = light.Attenuation[i];
            if (!(lamp.fade[i] >= 0)) {
                unsupported("light that grows with distance", slot);
            }
        }
    } else {
        unsupported("spot light", slot);
    }
    lamp.to = vec(to);
}

// The chip adds up all the light before it cuts the sum to what a color holds.
//
// The SDK sends the half vector only with a direction. For a light at a place
// the chip makes its own, from the direction to the light and the direction to
// a near viewer. Without a near viewer that second one is zero, so it is the
// light's own direction that meets the normal. Published captures of tests on
// an Xbox show it, and the SDK starts the chip with the same registers.
VertexColors VertexLight::shade(const Vec &eye, const Vec &normal,
                                const VertexColors &vertex) const
{
    if (!lit_) {
        return {vertex.diffuse, shiny_ ? vertex.specular : frame::Color{}};
    }
    Vec ambient = scene_, diffuse{}, specular{};
    for (unsigned n = 0; n < lamp_count_; ++n) {
        const auto &lamp = lamps_[n];
        Vec to = lamp.to, half = lamp.half;
        float share = 1;
        if (lamp.local) {
            for (unsigned i = 0; i < to.size(); ++i) {
                to[i] -= eye[i];
            }
            const float square = dot(to, to), distance = std::sqrt(square);
            if (distance > lamp.range) {
                continue;
            }
            // Next to the light either divisor can reach zero.
            share /= std::fmax(lamp.fade[0] + lamp.fade[1] * distance +
                                   lamp.fade[2] * square,
                               FLT_MIN);
            half = to = scaled(to, 1 / std::fmax(distance, FLT_MIN));
        }
        const float facing = share * std::fmax(dot(normal, to), 0.0F);
        const float shine =
            shiny_ && facing > 0 ? share * highlight(dot(normal, half)) : 0;
        for (unsigned i = 0; i < ambient.size(); ++i) {
            ambient[i] += chip_product(lamp.ambient[i], share);
            diffuse[i] += chip_product(lamp.diffuse[i], facing);
            specular[i] += chip_product(lamp.specular[i], shine);
        }
    }
    const auto &glow = emissive_.pick(vertex);
    VertexColors result{};
    for (unsigned i = 0; i < ambient.size(); ++i) {
        result.diffuse[i] =
            cut(ambient_.finish(ambient[i], vertex, i) +
                diffuse_.finish(diffuse[i], vertex, i) + glow[i]);
        result.specular[i] = cut(specular_.finish(specular[i], vertex, i));
    }
    result.diffuse[3] = cut(diffuse_.pick(vertex)[3]);
    return result;
}
} // namespace ngb
