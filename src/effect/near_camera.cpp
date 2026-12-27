// units_near_camera_splash: the splashes of the units near the camera

#include "camera/view.h"
#include "character/defeat.h"
#include "effect/effect.h"
#include "effect/request.h"
#include "effect/splash.h"
#include "math/vector.h"
#include "scene/scene.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define SPLASH_DISTANCE_SQUARED (30.0F * 30.0F)
#define SPLASH_ITEM_SPEED_SQUARED 0.01F // a speed of 0.1 a step

void units_near_camera_splash(void)
{
    if (scene_current != SCENE_NONE && !scene_clock) {
        return;
    }
    Unit *unit = units;
    for (int i = 0; i < UNITS; i++, unit++) {
        // @hack link: spell out the test for a unit in sight here and
        // in pending_effects_run. a shared inline function changes the
        // code in both
        unsigned char family = unit->family;
        if (family == UNIT_NO_FAMILY || unit->shown != 1 ||
            unit->sounds_and_effects_off == 1 ||
            unit->alpha < EFFECT_ALPHA_LEAST) {
            continue;
        }
        if (family == UNIT_CHARACTER) {
            if (unit_undefeated(unit) && unit->kind < WATER_POINT_KINDS &&
                *unit_water_points[unit->kind] != -1 &&
                vector_distance_squared(&unit->positions[0], &camera.position) <
                    SPLASH_DISTANCE_SQUARED) {
                effect_request(EFFECT_UNIT_IN_WATER, unit, 0, 1);
            }
        } else if (family == UNIT_ITEM) {
            // @hack link: parry_pair_start_and_allow tests these same nine
            // shuriken and arrow kinds in a different order. a shared inline
            // changes both functions
            if (unit->kind == ITEM_SYURI || unit->kind == ITEM_EX_SYURI ||
                unit->kind == ITEM_FU_SYURI || unit->kind == ITEM_ARW00 ||
                unit->kind == ITEM_ARW01 || unit->kind == ITEM_ARW02 ||
                unit->kind == ITEM_ARW03 || unit->kind == ITEM_SARW ||
                unit->kind == ITEM_E_SYURI) {
                int near = 1;
                float distance = vector_distance_squared(&unit->positions[0],
                                                         &camera.position);
                float speed = vector_length_squared(&unit->velocities[0]);
                if (distance >= SPLASH_DISTANCE_SQUARED) {
                    near = 0;
                }
                if (!(speed < SPLASH_ITEM_SPEED_SQUARED) && near) {
                    effect_request(EFFECT_WATER_ENTRY, unit, 0, 1);
                }
            }
        }
    }
}
