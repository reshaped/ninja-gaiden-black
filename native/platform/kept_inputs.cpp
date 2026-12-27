#include "kept_inputs.h"
#include "push_commands.h"
#include <d3d8.h>
#include "d3d8/device.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"

#include <cstring>
#include <optional>

namespace ngb
{
namespace
{
// One input that arrives as this many floats. It has no value until a draw
// brings one, or while the last came in a way that is not translated.
template <unsigned floats> struct Kept {
    unsigned format = D3DVSDT_NONE;
    std::optional<std::array<float, floats>> value;

    void take(unsigned which, const unsigned char *vertex, unsigned stride)
    {
        const auto &shader = *D3D__pDevice->vertex_shader;
        const bool program = shader.flags & VERTEX_SHADER_PROGRAM;
        const unsigned from =
            vertex_input_maps[(program ? VERTEX_INPUTS : 0) + which];
        if (from >= VERTEX_INPUTS) {
            value.reset();
            return;
        }
        const auto &input = shader.inputs[from];
        if (input.format == D3DVSDT_NONE) {
            return;
        }
        format = input.format;
        value.reset();
        // The caller has the vertex of the first stream alone. One that is
        // shorter than its inputs goes on into bytes that are not its own.
        if (format == VERTEX_FORMAT_FLOATS(floats) && !input.stream &&
            input.offset + sizeof *value <= stride) {
            std::memcpy(&value.emplace(), vertex + input.offset, sizeof *value);
        }
    }

    const std::array<float, floats> &get(const char *lack) const
    {
        if (!value) {
            unsupported(lack, format);
        }
        return *value;
    }
};

Kept<3> normal;
std::array<Kept<2>, D3DTSS_MAXSTAGES> coordinates;
} // namespace

void keep_inputs(const unsigned char *vertex, unsigned stride)
{
    normal.take(VERTEX_INPUT_NORMAL, vertex, stride);
    for (unsigned stage = 0; stage < coordinates.size(); ++stage) {
        coordinates[stage].take(VERTEX_INPUT_TEXCOORD0 + stage, vertex, stride);
    }
}

void keep_inputs(const volatile unsigned *at, const volatile unsigned *end)
{
    const unsigned cleared = cleared_coordinates(at, end);
    for (unsigned stage = 0; stage < coordinates.size(); ++stage) {
        if (cleared >> stage & 1) {
            coordinates[stage].value = {0, 0};
        }
    }
}

NoNormal::NoNormal() : Unsupported("vertices before the first normal", 0)
{
}

std::array<float, 3> kept_normal()
{
    if (normal.format == D3DVSDT_NONE) {
        throw NoNormal();
    }
    return normal.get("vertices without normals");
}

std::array<float, 2> kept_coordinates(unsigned stage)
{
    return coordinates[stage].get("vertices without coordinates");
}
} // namespace ngb
