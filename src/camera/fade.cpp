#include "camera/fade.h"
#include "camera/view.h"
#include "character/info.h"
#include "character/move.h"
#include "contact/mark.h"
#include "item/table.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "scene/scene.h"
#include "unit/fade.h"
#include "unit/lookup.h"
#include "unit/part.h"
#include "unit/unit.h"
#include "camera/fade/values.inc"

struct CameraFadeSettings {
    float out_radius; // a unit within this of the sight fades out
    float back_radius; // one with no part within this fades back
    float reach; // how far the sight runs from the camera
    unsigned short out_steps; // the length of a fade out, in steps
    unsigned short back_steps; // and of a fade back
};

CameraFadeSettings camera_fade_settings = {
#include "camera/fade/camera_fade_settings.inc"
};

// nothing points it elsewhere
CameraFadeSettings *camera_fade_settings_current = &camera_fade_settings;

// zero disables fade-out. never changed
int camera_fade_on = CAMERA_FADE_ON_INITIAL;

char unit_camera_fade_flags[UNITS];

int unit_camera_fade_exempt(Unit *unit);
void unit_camera_fade(Unit *unit, const Vector *to);

void units_camera_fade(void)
{
    Vector to;
    vector_subtract(&to, &camera.target, &camera.position);
    vector_set_length(&to, &to, camera_fade_settings_current->reach);
    vector_add(&to, &camera.position, &to);
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit_part_count(unit) && !unit_camera_fade_exempt(unit)) {
            unit_camera_fade(unit, &to);
        }
    }
}

// the moves in which a bow and an arrow don't fade on their own account
#define BOW_EXEMPT_MOVE 0x10
#define ARW_EXEMPT_MOVE 0x12

int unit_camera_fade_exempt(Unit *unit)
{
    if (unit_drop_fade_mode(unit - units) == FADE_MODE_EXEMPT) {
        return 1;
    }
    switch (unit->family) {
    case UNIT_CHARACTER:
        break;
    case UNIT_OBJECT:
        break;
    case UNIT_ITEM: {
        char category = item_category(unit->kind);
        if ((category == ITEM_CATEGORY_BOW && unit->move == BOW_EXEMPT_MOVE) ||
            (category == ITEM_CATEGORY_ARW && unit->move == ARW_EXEMPT_MOVE)) {
            return 1;
        }
        break;
    }
    default:
        return 1;
    }
    return 0;
}

#define PLAYER_NEAR_SQUARED 1.0F

// whether the player is on a hold target near the camera
//
// @hack redundant: hit tested again, which each caller has tested
int player_is_near_camera(unsigned char hit)
{
    Unit *player = &units[0];
    if (!hit && player->move_class == MOVE_CLASS_HOLD_TARGET &&
        vector_distance_squared(&player->points[0], &camera.position) <
            PLAYER_NEAR_SQUARED) {
        return 1;
    }
    return 0;
}

// the character that unit hangs from and hands its fade to, or null
Unit *unit_fade_holder(Unit *unit)
{
    unsigned char index = unit - units;
    if (unit->carrier != UNIT_NONE) {
        Unit *holder = &units[unit->carrier];
        if (holder->family == UNIT_CHARACTER &&
            unit_carry_kind(unit->carrier, index) == UNIT_CARRY_HUNG &&
            unit_drop_fade_mode(index) != FADE_MODE_APART) {
            return holder;
        }
    }
    return 0;
}

// update this unit's fade along the sight line from camera.position to the
// supplied endpoint
void unit_camera_fade(Unit *unit, const Vector *to)
{
    int index = unit - units;
    char *flags = &unit_camera_fade_flags[index];
    Unit *holder = unit_fade_holder(unit);
    char *holder_flags = holder ? &unit_camera_fade_flags[unit->carrier] : 0;
    char holding = *flags & CAMERA_FADE_HOLDER;
    char holder_fades = holder ? *holder_flags & CAMERA_FADE_HOLDER : 0;
    char holder_out = holder_fades ? *holder_flags & CAMERA_FADE_OUT : 0;
    if (unit->carrier != UNIT_NONE) {
        if (unit->family != UNIT_CHARACTER) {
            return;
        }
        if (!holder_fades &&
            (unit_camera_fade_flags[unit->carrier] & CAMERA_FADE_OUT)) {
            return;
        }
    }
    if (!holding && (*flags & CAMERA_FADE_RUNNING)) {
        if (*flags & CAMERA_FADE_DROP) {
            unit_fade_stop_carried(unit, UNIT_FADE_CAMERA);
            *flags &= ~(CAMERA_FADE_OUT | CAMERA_FADE_DROP);
        }
        if (!unit_fade_steps_left(unit, UNIT_FADE_CAMERA)) {
            *flags &= ~(CAMERA_FADE_RUNNING | CAMERA_FADE_HOLDER);
        }
    }
    // the holder and unit share a fade countdown
    if (holder_fades && (*holder_flags & CAMERA_FADE_RUNNING) &&
        !unit_fade_steps_left(unit, UNIT_FADE_CAMERA)) {
        *holder_flags &= ~(CAMERA_FADE_RUNNING | CAMERA_FADE_HOLDER);
    }
    if (holding) {
        return;
    }
    if (*flags & CAMERA_FADE_NEVER) {
        return;
    }
    // unit_push_marks_hit_by_segment can change the current matrix
    matrix_stack_push();
    if (!(*flags & CAMERA_FADE_OUT) && !holder_out && !scene_is_playing() &&
        camera_fade_on) {
        unsigned char hit = unit_push_marks_hit_by_segment(
            index, unit, &camera.position, to,
            camera_fade_settings_current->out_radius);
        if (hit || player_is_near_camera(hit)) {
            // @hack redundant: this looks up the holder again, and its flags
            // below, though holder and holder_flags already have them
            if (unit_fade_holder(unit)) {
                flags = &unit_camera_fade_flags[unit->carrier];
                unit = &units[unit->carrier];
                *flags |= CAMERA_FADE_HOLDER;
            }
            *flags |= CAMERA_FADE_OUT;
            unit_fade_start(unit, UNIT_FADE_HOLD, 0.0F, UNIT_FADE_CAMERA,
                            camera_fade_settings_current->out_steps);
            *flags = (*flags & ~CAMERA_FADE_DROP) | CAMERA_FADE_RUNNING;
        }
    } else if (!holder || holder_out) {
        unsigned char hit = unit_push_marks_hit_by_segment(
            index, unit, &camera.position, to,
            camera_fade_settings_current->back_radius);
        if (!hit && !player_is_near_camera(hit)) {
            // @hack redundant: holder_fades already implies the carrier test.
            // the holder and its flags also get a second lookup, though holder
            // and holder_flags have both
            if (unit->carrier != UNIT_NONE && holder_fades) {
                flags = &unit_camera_fade_flags[unit->carrier];
                unit = &units[unit->carrier];
            }
            *flags &= ~CAMERA_FADE_OUT;
            if (!scene_is_playing() && !(*flags & CAMERA_FADE_DROP)) {
                unit_fade_start(unit, UNIT_FADE_ONCE, 1.0F, UNIT_FADE_CAMERA,
                                camera_fade_settings_current->back_steps);
                *flags |= CAMERA_FADE_RUNNING;
            } else {
                unit_fade_stop_carried(unit, UNIT_FADE_CAMERA);
            }
            *flags &= ~CAMERA_FADE_DROP;
        }
    }
    matrix_pop(1);
}

int unit_is_camera_faded(Unit *unit)
{
    char *flags = &unit_camera_fade_flags[unit - units];
    Unit *holder = unit_fade_holder(unit);
    char *holder_flags = holder ? &unit_camera_fade_flags[unit->carrier] : 0;
    char holding = *flags & CAMERA_FADE_HOLDER;
    char holder_fades = holder ? *holder_flags & CAMERA_FADE_HOLDER : 0;
    char holder_out = holder_fades ? *holder_flags & CAMERA_FADE_OUT : 0;
    if (unit->carrier != UNIT_NONE) {
        if (unit->family != UNIT_CHARACTER) {
            return unit_is_camera_faded(&units[unit->carrier]);
        }
        if (!holder_fades &&
            (unit_camera_fade_flags[unit->carrier] & CAMERA_FADE_OUT)) {
            return unit_is_camera_faded(&units[unit->carrier]);
        }
    }
    if (!holding && (*flags & CAMERA_FADE_RUNNING) &&
        unit_fade_steps_left(unit, UNIT_FADE_CAMERA)) {
        return 1;
    }
    if (holder_fades && (*holder_flags & CAMERA_FADE_RUNNING) &&
        unit_fade_steps_left(unit, UNIT_FADE_CAMERA)) {
        return 1;
    }
    if ((*flags & CAMERA_FADE_OUT) || holder_out) {
        return 1;
    }
    return 0;
}
