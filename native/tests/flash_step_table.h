// A whole table of Flash Step's calls for a test. One that the test has not put
// in stops it.
#pragma once
#include "flash_step_hooks.h"
#include <cassert>

constexpr ngb::FlashStepHooks unexpected_calls = {
    [] { assert(!"turn"); },
    [] { assert(!"guard"); },
    [](const Vector &, float) { assert(!"near_point"); },
    [](const float (&)[9]) { assert(!"in_box"); },
    [](unsigned char) { assert(!"in_volume"); },
    [](unsigned char) { assert(!"in_room"); },
    [](const float (&)[7]) { assert(!"on_line"); },
    [](int) {
        assert(!"stands_for");
        return 0;
    },
    [](Vector *, int) { assert(!"lead"); },
    [] { assert(!"draw"); },
    [](const QuadVertex *) { assert(!"meter"); }};
