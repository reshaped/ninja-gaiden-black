// one layout for the host and the shader. the matrix columns here are the
// rows of the game's row-vector matrices
#include "combine.h"
#ifdef __METAL_VERSION__
#include <metal_stdlib>
using namespace metal;
#define NGB_MATRIX float4x4
#define NGB_UINT uint
#else
#define NGB_MATRIX ngb::frame::Matrix
#define NGB_UINT uint32_t
#endif

struct RasterUniforms {
    NGB_MATRIX world;
    NGB_MATRIX view_projection;
    float width, height;
    NGB_UINT screen; // 2 where the picture is denser than its frame says
    NGB_UINT stage_count;
    ngb::frame::Combine operations[8];
    float factor[4];
    float lod_bias[4];
    NGB_UINT bump, divided;
    float alpha_cutoff;
    NGB_UINT projected;
    NGB_MATRIX projector;
    float fog_color[4];
    NGB_UINT fog;
    float start, end, density;
    float level[3];
    NGB_UINT receiver; // texels of the depth image to one of the game's
    float shaded[4], lit[4];
    float numbers[4]; // of the screen filter, or of the map of slopes
    NGB_UINT screen_filter, bend;
    NGB_UINT cut_out; // a bit for each stage that weighs colors by alpha
    NGB_UINT unused;
    float seen[4], share[4]; // for the mirror under a map of slopes
    // The first and the last place in the image of a flat draw, across and
    // down. A dense picture takes nothing from beyond them.
    float area[4];
};

#undef NGB_MATRIX
#undef NGB_UINT

#ifdef __METAL_VERSION__
struct RasterVertex {
    packed_float3 position;
    packed_float2 uv;
    packed_float4 color;
    packed_float3 normal;
    float rhw;
    packed_float2 mask_uv;
    packed_float4 extra_uv;
    packed_float4 specular;
};

static_assert(sizeof(RasterVertex) == 92);
static_assert(sizeof(RasterUniforms) == 448);

struct Varying {
    float4 position [[position]];
    float4 color;
    float2 uv;
    float2 mask_uv;
    float4 extra_uv;
    float4 specular;
    float3 world;
};

vertex Varying ngb_vertex(uint index [[vertex_id]],
                          device const RasterVertex *vertices [[buffer(0)]],
                          constant RasterUniforms &data [[buffer(1)]])
{
    RasterVertex v = vertices[index];
    Varying out;
    float4 p = float4(float3(v.position), data.screen ? 1.0f : v.rhw);
    float4 world = data.world * p;
    out.position = data.view_projection * world;
    if (data.screen) {
        p.xy = p.xy * float2(2.0f / data.width, -2.0f / data.height) +
               float2(-1, 1);
        out.position = p / v.rhw;
    }
    out.world = world.xyz;
    out.color = v.color;
    out.uv = v.uv;
    out.mask_uv = v.mask_uv;
    out.extra_uv = v.extra_uv;
    out.specular = v.specular;
    return out;
}

#include "stages.h"

static float4 fog(float4 color, Varying in, constant RasterUniforms &data)
{
    if (!data.fog) {
        return color;
    }
    float distance = 1.0f / in.position.w;
    float t = distance * data.density;
    float visibility = data.fog == 4 ? in.specular.a :
                       data.fog == 1 ? exp(-t) :
                       data.fog == 2 ? exp(-t * t) :
                       (data.end - distance) / (data.end - data.start);
    float3 haze(data.fog_color[0], data.fog_color[1], data.fog_color[2]);
    return float4(mix(haze, color.rgb, saturate(visibility)), color.a);
}

// src/screen/filter.cpp, screen_filter_shaders_create. The registers between
// the combiners reach from -1 to 1, and an unsigned input takes none below 0.
static float4 screen_filter(Varying in, array<texture2d<float>, 4> images,
                            array<sampler, 4> uv, constant RasterUniforms &data)
{
    float4 first = images[0].sample(uv[0], in.uv);
    float4 numbers(data.numbers[0], data.numbers[1],
                   data.numbers[2], data.numbers[3]);
    if (data.screen_filter == 2) {
        return saturate(2 * (first + numbers) - 1);
    }
    if (data.screen_filter == 3) {
        // The dot products of src/stage/set/cave.cpp, cave_distortion_draw.
        float2 at = slopes(first.rg) * numbers.xy +
                    in.mask_uv * slopes(first.bb).x;
        return float4(images[1].sample(uv[1], at).rgb, numbers.w);
    }
    float4 pair = first * numbers.x +
                  images[1].sample(uv[1], in.mask_uv) * numbers.y;
    float4 other = images[2].sample(uv[2], in.extra_uv.xy) * numbers.z +
                   images[3].sample(uv[3], in.extra_uv.zw) * numbers.w;
    return saturate(saturate(pair) + saturate(other));
}

// Where a map of slopes moves a place in an image.
static float2 bent(float2 slope, constant float *by)
{
    return slope.x * float2(by[0], by[1]) + slope.y * float2(by[2], by[3]);
}

// A linear sample that counts the color of each texel by its alpha. What lies
// beside a shape on the screen has a color that nobody sees while each pixel
// takes a single texel. A larger picture would mix it into the edges.
static float4 weighed(texture2d<float> image, sampler uv, float2 at)
{
    float2 size(image.get_width(), image.get_height());
    float2 place = at * size - 0.5f;
    if (any(fwidth(place) > 1)) {
        return image.sample(uv, at);
    }
    float2 corner = floor(place);
    float2 far = place - corner;
    float2 near = 1 - far;
    float2 between = (corner + 1) / size;
    // Gathered in the order of left and right below, then right and left above.
    float4 share = image.gather(uv, between, int2(0), component::w) *
                   float4(near.x * far.y, far.x * far.y,
                          far.x * near.y, near.x * near.y);
    float alpha = share.x + share.y + share.z + share.w;
    if (alpha <= 0) {
        return 0;
    }
    return float4(dot(image.gather(uv, between, int2(0), component::x), share),
                  dot(image.gather(uv, between, int2(0), component::y), share),
                  dot(image.gather(uv, between, int2(0), component::z), share),
                  alpha * alpha) / alpha;
}

// How much light passes a dense depth image near a place. The game's image has
// one hard step there. This goes from dark to light over about three of its
// texels, with the middle where the step was.
static float soft_light(depth2d<float> depths, sampler compare, float3 at)
{
    float2 texel = 1 / float2(depths.get_width(), depths.get_height());
    // No caster is so far out, and most of the ground is.
    if (any(abs(at.xy - 0.5f) > 0.5f + 3 * texel)) {
        return 1;
    }
    float light = 0;
    for (int y = -2; y <= 2; ++y) {
        for (int x = -2; x <= 2; ++x) {
            light += float((3 - abs(x)) * (3 - abs(y))) *
                     depths.sample_compare(compare, at.xy + float2(x, y) * texel,
                                           saturate(at.z));
        }
    }
    return light / 81;
}

// How much lighter or darker the grain makes a texture of twice its own size.
// It follows the texture's own contrast, so that smooth cloth stays smooth, and
// is gone where a texel is as small as a pixel.
static float grained(texture2d<float> image, sampler uv, float2 at,
                     texture2d<float> grain)
{
    float2 texel = 2 / float2(image.get_width(), image.get_height());
    float2 dx = dfdx(at) / texel, dy = dfdy(at) / texel;
    float size = max(length_squared(dx), length_squared(dy));
    if (size > 0.36f) {
        return 1;
    }
    // Not across the border of the image, where a sky that does not repeat has
    // an edge that nobody is to see.
    float2 low = floor(at) + 0.5f * texel;
    float2 high = low + 1 - texel;
    float2 a = 0.75f * texel, b(a.x, -a.y);
    float4 near;
    constexpr float3 weights(0.299f, 0.587f, 0.114f);
    near.x = dot(image.sample(uv, clamp(at + a, low, high), level(1)).rgb, weights);
    near.y = dot(image.sample(uv, clamp(at - a, low, high), level(1)).rgb, weights);
    near.z = dot(image.sample(uv, clamp(at + b, low, high), level(1)).rgb, weights);
    near.w = dot(image.sample(uv, clamp(at - b, low, high), level(1)).rgb, weights);
    float mean = dot(near, 0.25f);
    float contrast = length(near - mean) * 0.5f / max(mean, 0.05f);
    // Eight pixels of the grain for each texel.
    constexpr sampler wrap(address::repeat, filter::linear,
                           mip_filter::linear, max_anisotropy(4));
    float2 place = at / texel * 8 / float(grain.get_width());
    float value = grain.sample(wrap, place).r * 2 - 1;
    // A hard edge is painted there on purpose. Grain would only fray it.
    float strength = 2.6f * contrast * smoothstep(0.25f, 0.05f, contrast);
    return 1 + value * strength * smoothstep(0.36f, 0.12f, size);
}

static float4 shade(Varying in, array<texture2d<float>, 4> images,
                    array<sampler, 4> uv, texture2d<float> grain,
                    depth2d<float> depths, sampler compare,
                    constant RasterUniforms &data)
{
    if (data.screen > 1) {
        in.uv = clamp(in.uv, float2(data.area[0], data.area[1]),
                      float2(data.area[2], data.area[3]));
    }
    float4 color = in.color;
    if (data.screen_filter) {
        return screen_filter(in, images, uv, data);
    }
    if (data.receiver) {
        // The combiners of shadow_resources_create in src/shadow/buffer.cpp.
        // A point behind the light has nothing to be divided by. Its place is
        // then without end, and so outside the image.
        float4 at = in.extra_uv;
        float light = 1;
        if (at.w > 0) {
            light = data.receiver > 1
                ? soft_light(depths, compare, at.xyz / at.w)
                : depths.sample_compare(compare, at.xy / at.w,
                                        saturate(at.z / at.w));
        }
        float3 level(data.level[0], data.level[1], data.level[2]);
        float3 shaded(data.shaded[0], data.shaded[1], data.shaded[2]);
        float3 lit(data.lit[0], data.lit[1], data.lit[2]);
        if (data.receiver > 1) {
            return float4(mix(saturate(level), saturate(level + lit), light), 0);
        }
        return float4(
            saturate(level + (light >= 0.5f ? lit : light * shaded)), 0);
    }
    if (data.projected) {
        float4 uvq = data.projector * float4(in.world, 1.0f);
        in.uv = project(uvq);
    }
    if (data.bump) {
        // MATERIAL_HOOK_BUMP uses the signed slopes of the second stage
        // to offset the third lookup, with luminance scaling by four
        float4 base = images[0].sample(uv[0], in.uv, bias(data.lod_bias[0]));
        if (!is_null_texture(grain)) {
            base.rgb *= grained(images[0], uv[0], in.uv, grain);
        }
        float3 bump = images[1].sample(uv[1], in.mask_uv, bias(data.lod_bias[1])).rgb;
        float2 bent = in.extra_uv.xy + slopes(bump.rg) * 0.5f;
        float3 reflection = images[2].sample(uv[2], bent, bias(data.lod_bias[2])).rgb;
        color *= bump_color(base, reflection, bump.b);
    } else if (!data.stage_count) {
        color *= images[0].sample(uv[0], in.uv);
        if (!is_null_texture(grain)) {
            color.rgb *= grained(images[0], uv[0], in.uv, grain);
        }
    } else {
        float4 factor = float4(data.factor[0], data.factor[1],
                               data.factor[2], data.factor[3]);
        float2 coords[] = {in.uv, in.mask_uv, in.extra_uv.xy, in.extra_uv.zw};
        if (data.divided) {
            coords[0] = in.extra_uv.xy / in.extra_uv.w;
        }
        if (data.bend) {
            float2 slope = slopes(images[3].sample(uv[3], coords[3],
                                                   bias(data.lod_bias[3])).rg);
            coords[0] += bent(slope, data.numbers);
            if (data.bend == 2) {
                // The combiners of reflector_pair_mirror_and_screen_acquire in
                // src/render/reflector.cpp.
                coords[1] += bent(slope, data.seen);
                coords[2] += bent(slope, data.share);
                float4 screen = images[0].sample(uv[0], coords[0], bias(data.lod_bias[0]));
                float3 seen = images[1].sample(uv[1], coords[1], bias(data.lod_bias[1])).rgb;
                float share = images[2].sample(uv[2], coords[2], bias(data.lod_bias[2])).a;
                screen.rgb *= 1 - share;
                screen = fog(screen, in, data);
                screen.rgb = saturate(screen.rgb + share * seen);
                return screen;
            }
        }
        for (uint i = 0; i < data.stage_count; ++i) {
            float4 texel = data.cut_out >> i & 1
                ? weighed(images[i], uv[i], coords[i])
                : images[i].sample(uv[i], coords[i], bias(data.lod_bias[i]));
            if (i == 0 && !is_null_texture(grain)) {
                texel.rgb *= grained(images[0], uv[0], coords[0], grain);
            }
            color = stage(data.operations[2*i], data.operations[2*i+1],
                          color, texel, in.color, factor);
        }
    }
    // The final combiner cuts this sum before the fog, with CLAMP_SUM.
    color.rgb = saturate(color.rgb + in.specular.rgb);
    return fog(color, in, data);
}

// In a dense picture, a draw without an alpha test has a function without a
// discard. Only then does the chip leave out what a later draw hides.
fragment float4 ngb_fragment(Varying in [[stage_in]],
                             array<texture2d<float>, 4> images [[texture(0)]],
                             array<sampler, 4> uv [[sampler(0)]],
                             depth2d<float> depths [[texture(4)]],
                             texture2d<float> grain [[texture(5)]],
                             sampler compare [[sampler(4)]],
                             constant RasterUniforms &data [[buffer(0)]])
{
    return shade(in, images, uv, grain, depths, compare, data);
}

fragment float4 ngb_tested(Varying in [[stage_in]],
                             array<texture2d<float>, 4> images [[texture(0)]],
                             array<sampler, 4> uv [[sampler(0)]],
                             depth2d<float> depths [[texture(4)]],
                             texture2d<float> grain [[texture(5)]],
                             sampler compare [[sampler(4)]],
                             constant RasterUniforms &data [[buffer(0)]])
{
    float4 lit = shade(in, images, uv, grain, depths, compare, data);
    if (data.alpha_cutoff >= 0.0f && lit.a <= data.alpha_cutoff) {
        discard_fragment();
    }
    return lit;
}

struct Screen {
    float4 position [[position]];
    float2 uv;
};

vertex Screen ngb_present_vertex(uint index [[vertex_id]])
{
    float2 uv = float2((index << 1u) & 2u, index & 2u);
    return {float4(uv.x * 2 - 1, 1 - uv.y * 2, 0, 1), uv};
}

// What an image shows in one pixel of a picture with so many. That is the
// average of an area, and each texel counts by how much of it lies inside.
// Where the image has fewer pixels, this is the linear filter. Between the
// centers of four texels one linear sample has the share of each.
static float4 covered(texture2d<float> image, float2 pixel, float2 size)
{
    constexpr sampler uv(address::clamp_to_edge, filter::linear);
    float2 texels(image.get_width(), image.get_height());
    float2 middle = pixel * texels / size;
    float2 reach = max(texels / size, 1.0f) / 2;
    float2 low = middle - reach;
    float2 high = middle + reach;
    float4 sum = 0;
    for (float y = floor(low.y); y < high.y; y += 2) {
        float2 down = saturate(min(high.y, y + float2(1, 2)) -
                               max(low.y, y + float2(0, 1)));
        for (float x = floor(low.x); x < high.x; x += 2) {
            float2 across = saturate(min(high.x, x + float2(1, 2)) -
                                     max(low.x, x + float2(0, 1)));
            float2 share(across.x + across.y, down.x + down.y);
            float2 at = float2(x, y) + 0.5f + float2(across.y, down.y) / share;
            sum += share.x * share.y * image.sample(uv, at / texels, level(0));
        }
    }
    return sum / (4 * reach.x * reach.y);
}

fragment float4 ngb_average(Screen in [[stage_in]],
                            texture2d<float> image [[texture(0)]],
                            constant float2 &size [[buffer(0)]])
{
    return covered(image, in.position.xy, size);
}

// Directional edge resolve in display space. Search for the two ends
// along the edge, then integrate a fraction of a pixel across it. The
// separate alpha channel can carry game state and must remain exact.
static half luma(half3 rgb)
{
    return dot(rgb, half3(0.299h, 0.587h, 0.114h));
}

fragment half4 ngb_antialias(Screen in [[stage_in]],
                            texture2d<half> image [[texture(0)]])
{
    constexpr sampler linear(address::clamp_to_edge, filter::linear);
    float2 dp = 1.f / float2(image.get_width(), image.get_height());
    float2 uv = in.position.xy * dp;
    float2 dx(dp.x, 0), dy(0, dp.y);
    half4 color = image.read(uint2(in.position.xy));
    half m = luma(color.rgb);
    half n = luma(image.sample(linear, uv - dy, level(0)).rgb);
    half s = luma(image.sample(linear, uv + dy, level(0)).rgb);
    half w = luma(image.sample(linear, uv - dx, level(0)).rgb);
    half e = luma(image.sample(linear, uv + dx, level(0)).rgb);
    half high = max(m, max(max(n, s), max(w, e)));
    half low = min(m, min(min(n, s), min(w, e)));
    half contrast = high - low;
    if (contrast < max(0.035h, 0.10h * high)) {
        return color;
    }
    half nw = luma(image.sample(linear, uv - dy - dx, level(0)).rgb);
    half ne = luma(image.sample(linear, uv - dy + dx, level(0)).rgb);
    half sw = luma(image.sample(linear, uv + dy - dx, level(0)).rgb);
    half se = luma(image.sample(linear, uv + dy + dx, level(0)).rgb);
    half h = 2 * abs(n + s - 2 * m) + abs(nw + sw - 2 * w) + abs(ne + se - 2 * e);
    half v = 2 * abs(w + e - 2 * m) + abs(nw + ne - 2 * n) + abs(sw + se - 2 * s);
    bool horizontal = h >= v;
    half a = horizontal ? n : w;
    half b = horizontal ? s : e;
    bool negative = abs(a - m) > abs(b - m);
    half neighbor = negative ? a : b;
    float2 normal = (horizontal ? dy : dx) * (negative ? -1.f : 1.f);
    float2 axis = horizontal ? dx : dy;
    float2 mid = uv + 0.5f * normal;
    half threshold = max(0.01h, abs(neighbor - m) * 0.25h);
    half target = 0.5h * (m + neighbor);
    float step[] = {1, 2, 3.5f, 6, 10};
    float2 distance = 14;
    half2 delta = 0;
    for (uint i = 0; i < 5; ++i) {
        float2 offset = step[i] * axis;
        if (distance.x == 14) {
            delta.x = luma(image.sample(linear, mid - offset, level(0)).rgb) - target;
            if (abs(delta.x) >= threshold) distance.x = step[i];
        }
        if (distance.y == 14) {
            delta.y = luma(image.sample(linear, mid + offset, level(0)).rgb) - target;
            if (abs(delta.y) >= threshold) distance.y = step[i];
        }
        if (all(distance < 14)) break;
    }
    half end = distance.x < distance.y ? delta.x : delta.y;
    float edge = (end * (m - target) < 0)
        ? 0.5f - min(distance.x, distance.y) / (distance.x + distance.y) : 0;
    half avg = (2 * (w + e + n + s) + nw + ne + sw + se) / 12;
    half detail = smoothstep(0.25h, 1.h, abs(avg - m) / contrast);
    float amount = max(edge, float(detail * detail) * 0.55f);
    half3 rgb = image.sample(linear, uv + amount * normal, level(0)).rgb;
    return half4(rgb, color.a);
}

static float4 ramped(float3 color, constant uchar *ramp)
{
    uint3 value = uint3(round(saturate(color) * 255));
    return float4(ramp[value.x], ramp[value.y], ramp[value.z], 255) / 255.0f;
}

fragment float4 ngb_present_fragment(Screen in [[stage_in]],
                                     texture2d<float> image [[texture(0)]],
                                     constant uchar *ramp [[buffer(0)]])
{
    constexpr sampler uv(address::clamp_to_edge, filter::linear);
    return ramped(image.sample(uv, in.uv).rgb, ramp);
}

// The same for a sharp picture, which can be larger than the window.
fragment float4 ngb_present_fitted(Screen in [[stage_in]],
                                   texture2d<float> image [[texture(0)]],
                                   constant uchar *ramp [[buffer(0)]],
                                   constant float4 &area [[buffer(1)]])
{
    return ramped(covered(image, in.position.xy - area.xy, area.zw).rgb, ramp);
}
#endif
