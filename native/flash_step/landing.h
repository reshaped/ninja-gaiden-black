#pragma once
#include "way.h"
#include <vector>

// Asks the live world where Flash Step can land. It changes nothing in it.
namespace ngb::flash
{
// An opponent by who he is. Another one may take his place in the arrays.
struct Foe {
    int unit;
    unsigned short record, kind;
    unsigned char number;
};
// Whom to appear behind, the best one first, along the aim if there is one.
// They can stand on a ledge or a floor below that is as near as the player
// could jump. Only landing_find knows whether a way leads to one.
std::vector<Foe> foes_choose(const std::optional<Way> &aim);
bool foe_is_same(const Foe &foe);

// Where he faces, on the level.
Way facing();
// What one search took. An area test is one of a point against an event's
// place, a way out or water.
struct SearchCost {
    int probes = 0, area_tests = 0, push_lists = 0;
    double milliseconds = 0;
    bool refused = false; // It ended early, for want of questions.
};
// try the opponents in order, then search along ahead
// only an airborne opponent can keep him in the air
// an in-place result cancels an airborne departure
std::optional<Landing> landing_find(const std::vector<Foe> &foes, Way ahead,
                                    Fallback fallback,
                                    SearchCost *cost = nullptr);
// Where he is, or a little lower as air_height allows. He turns to the foe, or
// else to the nearest opponent, or else to `ahead`.
Landing landing_stay(const std::optional<Foe> &foe, Way ahead);
// How high his feet are if the game keeps him this high off the ground.
float feet_under(float height);
float landing_feet(const Landing &landing);
} // namespace ngb::flash
