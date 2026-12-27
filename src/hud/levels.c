// the HUD and combo levels and their fade timers are C common symbols. the
// linker places them after the rest of the zero-filled data

#include "hud/hud.h"

float hud_level;

float combo_level;

struct FadeTimer hud_level_timer;

struct FadeTimer combo_level_timer;
