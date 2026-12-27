using ngb::frame::Combine;

// RGB and alpha see the same input from the prior stage
static float4 combine(Combine op, float4 current, float4 texture,
                      float4 diffuse, float4 factor)
{
    switch (op) {
    case Combine::texture: return texture;
    case Combine::modulate: return texture * current;
    case Combine::blend_texture_alpha: return mix(current, texture, texture.a);
    case Combine::factor: return factor;
    case Combine::diffuse: return diffuse;
    case Combine::modulate_diffuse: return diffuse * current;
    case Combine::multiply_add: return current + texture * diffuse;
    case Combine::modulate_factor: return current * factor;
    case Combine::blend_factor_alpha: return mix(current, texture, factor.a);
    case Combine::modulate_factor_2x: return 2.0f * current * factor;
    case Combine::texture_factor: return texture * factor;
    case Combine::texture_diffuse: return texture * diffuse;
    case Combine::modulate_2x: return 2.0f * texture * current;
    case Combine::modulate_4x: return 4.0f * texture * current;
    case Combine::texture_factor_2x: return 2.0f * texture * factor;
    case Combine::current_2x: return 2.0f * current;
    case Combine::current_4x: return 4.0f * current;
    default: return current;
    }
}

static float4 stage(Combine rgb, Combine alpha, float4 current, float4 texel,
                    float4 diffuse, float4 factor)
{
    float3 color = combine(rgb, current, texel, diffuse, factor).rgb;
    float opacity = combine(alpha, current, texel, diffuse, factor).a;
    return saturate(float4(color, opacity));
}

static float2 project(float4 uvq)
{
    return uvq.xy / (uvq.w == 0 ? 1.0f : uvq.w);
}

static float2 slopes(float2 bump)
{
    return max((bump * 255 - 128) / 127, -1.0f);
}

static float4 bump_color(float4 base, float3 reflection, float luminance)
{
    return float4(saturate(base.rgb + reflection * saturate(luminance * 4)), base.a);
}
