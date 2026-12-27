#include <metal_stdlib>
using namespace metal;

static float grey(float3 color)
{
    return dot(color, float3(0.299f, 0.587f, 0.114f));
}

// Twice the size. Each new texel is a weighted sum of the sixteen around it.
// The weights reach further along an edge than across it, so that a slanted
// line gets no steps. The shape and the reach of the weights are those of edge-
// adaptive spatial upsampling in AMD's FidelityFX Super Resolution 1, which has
// the MIT license.
kernel void ngb_enlarge(texture2d<float> source [[texture(0)]],
                        texture2d<float, access::write> target [[texture(1)]],
                        sampler around [[sampler(0)]],
                        uint2 at [[thread_position_in_grid]])
{
    float2 size(source.get_width(), source.get_height());
    float2 place = (float2(at) + 0.5f) * 0.5f;
    float2 base = floor(place - 0.5f) + 0.5f;
    float2 between = place - base;
    float4 color[4][4];
    float level[4][4];
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            float2 uv = (base + float2(x - 1, y - 1)) / size;
            color[y][x] = source.sample(around, uv, metal::level(0));
            level[y][x] = grey(color[y][x].rgb) + 0.5f * color[y][x].a;
        }
    }
    // The squares and the product of the slopes at the four nearest texels.
    // Their larger eigenvector points across the edge.
    float3 slopes = 0;
    float2 near[] = {1 - between, between};
    for (int y = 1; y < 3; ++y) {
        for (int x = 1; x < 3; ++x) {
            float u = level[y][x + 1] - level[y][x - 1];
            float v = level[y + 1][x] - level[y - 1][x];
            slopes += near[x - 1].x * near[y - 1].y * float3(u * u, u * v, v * v);
        }
    }
    float difference = slopes.x - slopes.z;
    float length = sqrt(difference * difference + 4 * slopes.y * slopes.y);
    float share = length / (slopes.x + slopes.z + 1e-4f);
    float2 across(1, 0);
    if (length > 1e-6f) {
        across = normalize(difference > 0
                               ? float2(length + difference, 2 * slopes.y)
                               : float2(2 * slopes.y, length - difference));
    }
    float2 along(-across.y, across.x);
    // The diagonal of the grid is longer than its sides.
    float diagonal = 1 / max(abs(across.x), abs(across.y));
    float2 reach(mix(1.0f, diagonal, share), 1 - 0.5f * share);
    float4 sum = 0;
    float total = 0;
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            float2 offset = float2(x - 1, y - 1) - between;
            float2 far = float2(dot(offset, across), dot(offset, along)) * reach;
            // Zero at a distance of one and of two, like a Lanczos window.
            float square = min(dot(far, far), 4.0f);
            float fall = 1 - square / 4;
            float weight = (1 - square) * fall * fall * fall;
            sum += weight * color[y][x];
            total += weight;
        }
    }
    // No bright or dark rim beside an edge.
    float4 low = min(min(color[1][1], color[1][2]),
                     min(color[2][1], color[2][2]));
    float4 high = max(max(color[1][1], color[1][2]),
                      max(color[2][1], color[2][2]));
    target.write(clamp(sum / total, low, high), at);
}
