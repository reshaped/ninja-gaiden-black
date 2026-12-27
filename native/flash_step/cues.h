#pragma once
#include <cstdint>
#include <vector>

namespace ngb::flash
{
// the snap and whistle, 48 kHz mono
std::vector<int16_t> make_cue(int hidden_steps);
double cue_gain(int steps_since_last);
} // namespace ngb::flash
