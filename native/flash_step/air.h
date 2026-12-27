#pragma once
#include "body.h"

namespace ngb::flash
{
// only touching the ground restores the step
void air_stands();
// track the height of the jump before an attack or throw interrupts it
void air_jumps();
Refusal air_allows();
void air_left();
// an interception can preserve height up to the top of the jump
float air_height(float his);
} // namespace ngb::flash
