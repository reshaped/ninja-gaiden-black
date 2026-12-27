// What the tests of Flash Step read of the player and press for him.
#pragma once
#include "flash_step/way.h"
#include <vector>
#include <xinput.h>

struct CharacterInfo;
struct CharacterState;

namespace flash_test
{
constexpr int jump = 0, throws = 1, attack = 2, strong = 3; // A, B, X and Y
constexpr int guard = 6; // the left trigger
constexpr int step_button = 8; // Flash Step's own
// Tilt the stick, if at all.
struct Tilt {
    short x = 0, y = 0;
};
XINPUT_GAMEPAD sample_of(Tilt tilt, int button = -1);
// One of 16 ways around him.
Tilt around(int way);
XINPUT_GAMEPAD press(int button);
const CharacterState &state();
const CharacterInfo &info();
unsigned health();
// Whether he and all that hangs from him are drawn and heard, or none is.
bool all_shown(bool shown);
// Whether something hit him on this step.
bool struck();
// Whether another unit stands in him, so that the game pushes the two apart.
bool crowded();
// Whether the stage or an object pushed him on this step.
bool touching();
void check_whole();
// Measure the searches of this run from here on.
void watch_costs();
// The most probes that one of them has taken.
int probes_so_far();
// What they cost at most. None may have been cut short. Ask at the end, so that
// each step of the run counts.
void check_costs();
// Go on to an age of the step that is under way, with the pad held like this.
// It must still be under way then, and must get there.
void wait_until(int age, const XINPUT_GAMEPAD &pad = {});
// Go on until he can leave again.
void wait_until_over();
// A step to a floor that he cannot walk to.
struct Leap {
    ngb::flash::Place from, to;
    ngb::flash::Way facing;
};
// Look for such steps from here on, and from each place that one leads to.
// Synthetic. This puts him on those places, and nobody else moves any more.
std::vector<Leap> find_leaps();
// Synthetic. Stand him at such a place and let the game settle him. Return
// whether he can leave from there.
bool stand_at(const ngb::flash::Place &at, ngb::flash::Way facing);
} // namespace flash_test
