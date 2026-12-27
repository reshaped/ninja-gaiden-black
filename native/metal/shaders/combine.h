// what a stage makes of its inputs. frame.h and the shaders share this list
#ifndef NGB_METAL_SHADERS_COMBINE_H
#define NGB_METAL_SHADERS_COMBINE_H

namespace ngb
{
namespace frame
{

// the finite set of fixed-function combinations used by the model importer
enum class Combine {
    current,
    texture,
    modulate,
    blend_texture_alpha,
    factor,
    diffuse,
    modulate_diffuse,
    multiply_add,
    modulate_factor,
    blend_factor_alpha,
    modulate_factor_2x,
    texture_factor,
    texture_diffuse,
    modulate_2x,
    modulate_4x,
    texture_factor_2x,
    current_2x,
    current_4x
};

} // namespace frame
} // namespace ngb
#endif
