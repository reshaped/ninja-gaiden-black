#include <math.h>
#include "character/actions.h"
#include "camera/aim.h"
#include "camera/fade.h"
#include "camera/rig.h"
#include "camera/subject.h"
#include "camera/view.h"
#include "character/info.h"
#include "character/move.h"
#include "character/move_rules.h"
#include "character/query.h"
#include "character/state.h"
#include "character/touch.h"
#include "collision/probe.h"
#include "effect/request.h"
#include "game/mode.h"
#include "game/pad_control.h"
#include "game/pads.h"
#include "game/world.h"
#include "input/pad.h"
#include "map/camera_area.h"
#include "map/map.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "scene/scene.h"
#include "system/compiler.h"
#include "unit/kinds.h"
#include "unit/unit.h"

static inline int pad_action_enabled(int pad, int action)
{
    if (pad >= 0 && pad < PAD_PORTS) {
        PadActions *actions = &pad_actions[pad];
        switch (action) {
        case PAD_ACTION_NINPO:
            return actions->enabled_high[PAD_KEY_NINPO - PAD_KEYS_LOW];
        case PAD_ACTION_WIND_RUN:
            return actions->enabled[PAD_KEY_WIND_RUN];
        case PAD_ACTION_JUMP:
            return actions->enabled[PAD_KEY_JUMP];
        case PAD_ACTION_PROJECTILE:
            return actions->enabled_high[PAD_KEY_PROJECTILE - PAD_KEYS_LOW];
        case PAD_ACTION_ATTACK:
            return actions->enabled_high[PAD_KEY_ATTACK - PAD_KEYS_LOW];
        case PAD_ACTION_SPECIAL_ATTACK:
            return actions->enabled[PAD_KEY_SPECIAL_ATTACK];
        case PAD_ACTION_GUARD:
            return actions->enabled[PAD_KEY_GUARD];
        case PAD_ACTION_CAMERA:
            return actions->camera_action_enabled;
        }
    }
    return 0;
}

int pad_control_action(unsigned short index, Unit *unit);
int pad_control_foe(Unit *unit);
int pad_action_pressed(int pad);

unsigned char pad_control_toggle;

struct PadControl pad_control;

void pad_control_reset(void)
{
    pad_control.action = PAD_CONTROL_NONE;
    pad_control.action_before = PAD_CONTROL_NONE;
    pad_control.action_last = PAD_CONTROL_NONE;
    pad_control.from_stick = 1;
    pad_control.pad = -1;
    pad_control.unit = 0;
    pad_control.foe = 0;
    pad_control.action_steps = 0;
    pad_control.view_hold = 0;
    pad_control.view_hold_angle = 0;
    pad_control.view = &camera_matrices.view;
}

#define VIEW_HOLD_STEPS 30
// minimum stick rotation to resume using the current camera
#define VIEW_HOLD_TURN (ANGLE_TURN / 8)

void pad_control_step(void)
{
    unsigned char selected = camera_system.subject.unit;
    // @hack spelling: widen the byte index to int
    int index = selected;
    pad_control.action_last = pad_control.action;
    sequence_started = 0;
    pad_control.view = &camera_matrices.view;
    Unit *unit = 0;
    if (units[index].family != UNIT_NO_FAMILY) {
        pad_control.unit = index;
        if (selected < UNITS) {
            unit = character_at(index);
        }
    }
    if (!unit) {
        pad_control.action = PAD_CONTROL_NONE;
        return;
    }
    CharacterState *state = &character_states[unit->record];
    pad_control.pad = state->pad;
    if (kept_view_matrix.kept && state->enabled_steps > 0 &&
        pad_control.pad >= 0 && pad_control.pad < PAD_PORTS &&
        play_pads[pad_control.pad].stick_length >= PAD_STICK_TILTED) {
        pad_control.view_hold = VIEW_HOLD_STEPS;
        pad_control.view_hold_angle = play_pads[pad_control.pad].stick_angle;
    }
    if (pad_control.view_hold) {
        if (pad_control.pad >= 0 && pad_control.pad < PAD_PORTS &&
            play_pads[pad_control.pad].stick_length < PAD_STICK_TILTED) {
            pad_control.view_hold = 0;
        } else {
            int turn;
            if (pad_control.pad >= 0 && pad_control.pad < PAD_PORTS) {
                turn = (short)(play_pads[pad_control.pad].stick_angle -
                               pad_control.view_hold_angle);
                // @hack spelling: conditional negation in place of abs
                if (turn <= 0) {
                    turn = -turn;
                }
            } else {
                turn = VIEW_HOLD_TURN;
            }
            if (turn >= VIEW_HOLD_TURN) {
                pad_control.view_hold = 0;
            } else {
                pad_control.view = &kept_view_matrix.matrix;
                pad_control.view_hold--;
            }
        }
    }
    if (unit->start_move == MOVE_NONE &&
        unit->move_subclass != MOVE_SUBCLASS_STRUCK && !scene_is_playing() &&
        camera_rig_is_looking(camera_system.current)) {
        // row three of the inverse view matrix is the camera's forward axis
        __declspec(align(16)) Matrix inverse;
        matrix_inverse_rigid(&inverse, pad_control.view);
        // @hack redundant: scaling by 1 just copies the row
        Vector heading;
        vector_scale(&heading, (Vector *)&inverse._31, 1.0F);
        matrix_yaw_toward(&unit->matrices[0], &heading.x);
    }
    pad_control.action = pad_control_action(index, unit);
    int action = pad_control.action;
    if (action == PAD_CONTROL_FOE) {
        pad_control.foe = pad_control_foe(unit);
    } else {
        pad_control.foe = 0;
    }
    int last = pad_control.action_last;
    int pad = pad_control.pad;
    if (pad >= 0 && pad < PAD_PORTS &&
        (action == PAD_CONTROL_STICK || action == PAD_CONTROL_STICK_ALT ||
         action == PAD_CONTROL_KEEP_ORBIT || last == PAD_CONTROL_STICK ||
         last == PAD_CONTROL_STICK_ALT || last == PAD_CONTROL_KEEP_ORBIT)) {
        PlayPad *play_pad = &play_pads[pad];
        play_pad->stick_length = 0;
        play_pad->stick_angle = 0;
    }
    // @hack spelling: increment here instead of calling count_step
    if (pad_control.action_steps < 0xffff) {
        pad_control.action_steps++;
    }
    if (last != action) {
        pad_control.action_before = last;
        pad_control.action_steps = 0;
        if (last == PAD_CONTROL_STICK || last == PAD_CONTROL_STICK_ALT ||
            last == PAD_CONTROL_KEEP_ORBIT) {
            pad_control.from_stick = 1;
        } else {
            pad_control.from_stick = 0;
        }
    }
}

// return PAD_CONTROL_NONE when the move blocks camera control. pressing the
// camera button can reverse the aim search even if camera input is disabled
int pad_control_action(unsigned short index, Unit *unit)
{
    int control = PAD_CONTROL_NONE;
    int wanted = pad_control.action;
    if (map_state == MAP_STATE_STARTED) {
        return PAD_CONTROL_NONE;
    }
    CharacterState *state = &character_states[unit->record];
    // @hack redundant: unnecessary compiler barrier for the player
    if (unit == &units[0]) {
        _ReadWriteBarrier();
    }
    if (!unit_enabled(unit) || state->pad >= PAD_PORTS) {
        return PAD_CONTROL_NONE;
    }
    if (wanted == PAD_CONTROL_STICK || wanted == PAD_CONTROL_STICK_ALT ||
        wanted == PAD_CONTROL_KEEP_ORBIT) {
        if (play_pads[state->pad].pressed &
            pad_actions[state->pad].toggle_buttons) {
            wanted = PAD_CONTROL_NONE;
            pad_control_toggle = 1;
            effect_request(EFFECT_TOGGLE_FLASH, unit, 0, 1);
        } else if (camera_rig_mode == CAMERA_MODE_SCRIPT) {
            wanted = PAD_CONTROL_NONE;
        } else if (((pads[state->pad].sticks[PAD_LEFT_STICK_X] ||
                     pads[state->pad].sticks[PAD_LEFT_STICK_Y]) &&
                    !pads[state->pad].sticks_before[PAD_LEFT_STICK_X] &&
                    !pads[state->pad].sticks_before[PAD_LEFT_STICK_Y]) ||
                   pad_action_pressed(state->pad)) {
            wanted = PAD_CONTROL_NONE;
        }
    } else if (camera_rig_mode != CAMERA_MODE_SCRIPT &&
               state->kotei != KOTEI_PLACED) {
        if (!pad_control_toggle) {
            if (play_pads[state->pad].pressed &
                pad_actions[state->pad].toggle_buttons) {
                pad_control_toggle = 1;
                effect_request(EFFECT_TOGGLE_FLASH, unit, 0, 1);
            } else if ((pads[state->pad].sticks[PAD_RIGHT_STICK_X] ||
                        pads[state->pad].sticks[PAD_RIGHT_STICK_Y]) &&
                       !pads[state->pad].sticks_before[PAD_RIGHT_STICK_X] &&
                       !pads[state->pad].sticks_before[PAD_RIGHT_STICK_Y]) {
                wanted = PAD_CONTROL_STICK;
            }
        } else if (play_pads[state->pad].pressed &
                   pad_actions[state->pad].toggle_buttons) {
            pad_control_toggle = 0;
            effect_request(EFFECT_TOGGLE_OFF_FLASH, unit, 0, 1);
        }
    }
    unsigned char action = state->action;
    if (action == ACTION_PAD_MOVE_ZOOM || action == ACTION_PAD_MOVE) {
        control = PAD_CONTROL_MOVE;
    } else if ((wanted == PAD_CONTROL_STICK ||
                wanted == PAD_CONTROL_STICK_ALT ||
                wanted == PAD_CONTROL_KEEP_ORBIT) &&
               unit->move_subclass == MOVE_SUBCLASS_DEFAULT &&
               action != ACTION_NONE && action != ACTION_PLACED &&
               action != ACTION_GROUND_OPEN && action != ACTION_PARRY &&
               action != ACTION_ADVANCE_GUARD_INPUT) {
        switch (unit->move_class) {
        case MOVE_CLASS_GROUND:
            if (state->action_next != ACTION_TURN_TO_PUSH &&
                !ACTION_COLUMN_ALONG_HEADING_UP(action) &&
                action != ACTION_REVERSE_PROBE_63 &&
                action != ACTION_REVERSE_PROBE_64) {
                control = PAD_CONTROL_STICK;
            }
            break;
        case MOVE_CLASS_AFLOAT:
            control = PAD_CONTROL_STICK;
            break;
        case MOVE_CLASS_UNDERWATER:
            if (action == ACTION_IDLE || action == ACTION_AFLOAT_PULL ||
                action == ACTION_RISE_OR_SINK) {
                control = PAD_CONTROL_STICK;
            }
            break;
        }
    } else if (pad_actions[state->pad].camera_action_enabled &&
               (play_pads[state->pad].held &
                pad_actions[state->pad].camera_action_buttons) &&
               camera_pad_is_allowed()) {
        switch (unit->move_class) {
        case MOVE_CLASS_GROUND:
            if (!ACTION_COLUMN_ALONG_HEADING_UP(action) &&
                !unit_in_hold(index) && !ryu_skips_area_triggers(unit)) {
                control = PAD_CONTROL_RECENTRE;
            }
            break;
        case MOVE_CLASS_HOLD_TARGET:
        case MOVE_CLASS_AFLOAT:
        case MOVE_CLASS_UNDERWATER:
            control = PAD_CONTROL_RECENTRE;
            break;
        }
    } else if (play_pads[state->pad].held &
               pad_actions[state->pad].foe_buttons) {
        if (unit->move_class != MOVE_CLASS_GROUND) {
            if (unit->move_class > MOVE_CLASS_KEPT_ON_REST &&
                unit->move_class <= MOVE_CLASS_UNDERWATER) {
                control = PAD_CONTROL_FOE;
            }
        } else if (!ACTION_COLUMN_ALONG_HEADING_UP(action)) {
            control = PAD_CONTROL_FOE;
        }
    }
    if (pads[state->pad].pressed & action_buttons(PAD_ACTION_CAMERA)) {
        aim_target_reverse();
    }
    return control;
}

#define FOE_REACH 15.0F

// prefer the unit in contact, then the previous target, then the nearest foe in
// reach. if that foe is hidden, return 0 without testing farther targets
int pad_control_foe(Unit *unit)
{
    CharacterInfo *info = &character_infos[unit->record];
    CharacterState *state = &character_states[unit->record];
    int foe = 0;
    if (state->touch.state) {
        foe = state->touch.unit;
    } else if (pad_control.foe && pad_control.foe < UNITS &&
               units[pad_control.foe].family == UNIT_CHARACTER) {
        foe = pad_control.foe;
    }
    if (!foe) {
        int found = 0;
        int nearest = 0;
        float nearest_distance = 0.0F;
        Vector from;
        // @hack spelling: keep the displacement vector outside the loop and
        // reuse it for every candidate
        Vector to;
        unit_class_point(&from.x, unit, 0, 1);
        for (int i = 0; i < UNITS; i++) {
            if (units[i].family != UNIT_CHARACTER) {
                continue;
            }
            CharacterInfo *other = &character_infos[units[i].record];
            if (other->side == SIDE_NEUTRAL) {
                continue;
            }
            if (info->side == other->side) {
                continue;
            }
            if (!other->health_total) {
                continue;
            }
            vector_subtract(&to, &units[i].positions[0], &from);
            float distance = vector_length(&to);
            if (distance >= FOE_REACH) {
                continue;
            }
            if (!found || nearest_distance > distance) {
                nearest = i;
                nearest_distance = distance;
                found = 1;
            }
        }
        if (found) {
            unit_class_point(&to.x, &units[nearest], 0, 1);
            if (!probe_segment(unit, &from.x, &to.x, 0, 0, 0, 0)) {
                foe = nearest;
            }
        }
    }
    return foe;
}

// move slot for leaving ACTION_PAD_MOVE_ZOOM or ACTION_PAD_MOVE
#define PAD_MOVE_DROP_SLOT 0x43

void player_pad_control_drop(void)
{
    Unit *unit = character_at(0);
    if (!unit) {
        return;
    }
    CharacterState *state = &character_states[unit->record];
    if (!sequence_started && !menu_done) {
        if (unit->kind != CHAR_RYU) {
            return;
        }
        if (state->action != ACTION_PAD_MOVE_ZOOM &&
            state->action != ACTION_PAD_MOVE) {
            return;
        }
        if (unit_enabled(unit)) {
            return;
        }
    }
    pad_control.action = PAD_CONTROL_NONE;
    if (unit->kind != CHAR_RYU) {
        return;
    }
    if (state->action == ACTION_PAD_MOVE_ZOOM ||
        state->action == ACTION_PAD_MOVE) {
        unit_move_start(0, unit_move_for_slot(unit, PAD_MOVE_DROP_SLOT));
    }
    unit_camera_fade_flags[0] |= CAMERA_FADE_DROP;
}

int pad_action_pressed(int pad)
{
    int result = 0;
    for (int key = 1; key < PAD_KEYS_LOW; key++) {
        if (pad_actions[pad].enabled[key] &&
            (play_pads[pad].pressed & pad_actions[pad].buttons[key])) {
            result = 1;
            break;
        }
    }
    if (!result) {
        for (int key = 0; key < PAD_KEYS_HIGH; key++) {
            if (pad_actions[pad].enabled_high[key] &&
                (play_pads[pad].pressed & pad_actions[pad].buttons_high[key])) {
                result = 1;
                break;
            }
        }
    }
    return result;
}

int player_camera_action_enabled(void)
{
    if (character_at(0)) {
        return pad_action_enabled(character_states[units[0].record].pad,
                                  PAD_ACTION_CAMERA);
    }
    return 0;
}
