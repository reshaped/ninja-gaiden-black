#include "air.h"
#include "unit/unit.h"
#include <algorithm>
#include <optional>

namespace ngb::flash
{
namespace
{
thread_local bool spent;
// an attack can lift him above the top of his own jump
thread_local std::optional<float> ceiling;
} // namespace

void air_stands()
{
    spent = false;
    ceiling.reset();
}

void air_jumps()
{
    const float his = units[0].positions[0].y;
    ceiling = ceiling ? (std::max)(*ceiling, his) : his;
}

Refusal air_allows()
{
    return spent ? Refusal::spent : Refusal::none;
}

void air_left()
{
    spent = true;
    if (!ceiling) {
        ceiling = units[0].positions[0].y;
    }
}

float air_height(float his)
{
    return ceiling ? (std::min)(his, *ceiling) : his;
}
} // namespace ngb::flash
