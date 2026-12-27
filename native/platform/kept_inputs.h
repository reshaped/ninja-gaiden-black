#pragma once
#include "source_frame.h"
#include <array>

namespace ngb
{
// The chip keeps the last value it read of each input of a vertex, and gives it
// to vertices that lack the input. The SDK sends colors for those that have
// none, but no normal and no coordinates. So every draw brings the vertex it
// names last here, whether or not a picture shows the draw. The bytes of that
// vertex end where the next one would start.
void keep_inputs(const unsigned char *vertex, unsigned stride);
// The SDK also sets some inputs by a command of its own. Every command it
// queues has to come here in its place between the draws.
void keep_inputs(const volatile unsigned *at, const volatile unsigned *end);

// No draw has brought a normal since the program started. Nobody knows what the
// chip holds then, so a draw that needs one is left out of the picture.
struct NoNormal : Unsupported {
    NoNormal();
};
// The last normal, in the space of the model that brought it.
std::array<float, 3> kept_normal();
// The last coordinates that the chip read for a texture stage.
std::array<float, 2> kept_coordinates(unsigned stage);
} // namespace ngb
