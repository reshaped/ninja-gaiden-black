// What the tests print for the reasons of Flash Step.
#pragma once
#include "flash_step/body.h"

constexpr const char *refusal_name(ngb::flash::Refusal why)
{
    using enum ngb::flash::Refusal;
    // No default, so that the compiler asks for each new one.
    switch (why) {
    case none:
        return "none";
    case scene:
        return "scene";
    case map:
        return "map";
    case request:
        return "request";
    case control:
        return "control";
    case life:
        return "life";
    case held:
        return "held";
    case staggered:
        return "staggered";
    case casts:
        return "casts";
    case state:
        return "state";
    case support:
        return "support";
    case spent:
        return "spent";
    case way_back:
        return "way back";
    case solid:
        return "solid";
    case no_place:
        return "no place";
    }
    return "unknown";
}
