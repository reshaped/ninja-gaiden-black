#include "character/actions.h"
#include "character/blow.h"
#include "character/decision_block.h"
#include "character/file.h"
#include "character/hold.h"
#include "character/keyed_record.h"
#include "character/links.h"
#include "character/move.h"
#include "character/query.h"
#include "character/reaction.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "character/strike.h"
#include "character/strike_effects.h"
#include "collision/column_rest.h"
#include "collision/probe.h"
#include "contact/settle.h"
#include "item/use.h"
#include "map/map.h"
#include "map/play.h"
#include "map/room.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "unit/kinds.h"
#include "unit/unit.h"

int unit_strike_before_listed(unsigned short index);

// rumble class for MOVE_NONE, REACTION_STAY and REACTION_PARRY_IN_PLACE
#define RUMBLE_CLASS_NO_MOVE 6

int unit_move_rumble(Unit *unit, int move)
{
    int rumble = RUMBLE_NONE;
    int move_class = RUMBLE_CLASS_NO_MOVE;
    if (move != MOVE_NONE && move != REACTION_STAY &&
        move != REACTION_PARRY_IN_PLACE) {
        move_class = unit_move_next_class(unit, move);
        if (move_class == MOVE_CLASS_GROUND) {
            Move *move_record = unit_move(unit, move);
            if (move_record && move_record->action == ACTION_HIT_REST_RUMBLE) {
                move_class = MOVE_CLASS_KEPT_ON_REST;
            }
        }
    }
    KeyedRecord *record =
        unit_keyed_record(unit, KEYED_RUMBLE, move_class, 0, 0, 0);
    if (record) {
        rumble = record->word;
    }
    return rumble;
}

int unit_has_keyed_through_hold(unsigned short owner, Unit *unit, int move)
{
    int found = 0;
    Unit *owner_unit = character_in_range(owner);
    if (!owner_unit) {
        return 0;
    }
    if (unit_keyed_record(unit, KEYED_THROUGH_HOLD, move, 0, owner_unit->move,
                          owner_unit->kind)) {
        found = 1;
    }
    return found;
}

int unit_move_next_class(Unit *unit, int move)
{
    unsigned char move_class;
    int next_class = MOVE_CLASS_GROUND;
    if (unit_move_class_find(unit, unit_move_next(unit, move), &move_class,
                             0)) {
        next_class = move_class;
    }
    return next_class;
}

int unit_carrier_strike_before_listed(unsigned short index)
{
    int listed = 0;
    if (index >= UNITS) {
        return 0;
    }
    Unit *unit = &units[index];
    // @hack redundant: carrier >= UNITS also excludes UNIT_NONE
    if (unit->carrier == UNIT_NONE || unit->carrier >= UNITS) {
        return 0;
    }
    if (unit_strike_before_listed(unit->carrier)) {
        listed = 1;
    }
    return listed;
}

int unit_strike_before_listed(unsigned short index)
{
    int listed = 0;
    Strike *strike = unit_strike(index, 0, 0, STATE_BEFORE);
    if (strike) {
        int kind = strike->strike_kind;
        if (STRIKE_TRIGGERS_OBJECT(kind)) {
            listed = 1;
        }
    }
    return listed;
}

int unit_in_hold(unsigned short index)
{
    int in_hold = 0;
    Unit *unit = character_in_range(index);
    if (!unit) {
        return 0;
    }
    if (character_states[unit->record].hold.state) {
        in_hold = 1;
    }
    return in_hold;
}

int unit_key_item_allows(Unit *unit, int use)
{
    // @hack spelling: divide the unsigned byte offset by sizeof(Unit) and test
    // for a nonzero result instead of writing unit != units
    int allows = 0;
    if (unit < &units[0] || unit >= &units[UNITS] ||
        (unsigned int)((char *)unit - (char *)units) / sizeof(Unit) != 0 ||
        inventory_has_use(use)) {
        allows = 1;
    }
    return allows;
}

unsigned short unit_class_first_move(Unit *unit, int move_class)
{
    // @hack type: declare move as int instead of the unsigned short the
    // record uses
    int move = MOVE_NONE;
    MoveClass *record = (MoveClass *)unit_section(unit, UNIT_MOVE_CLASSES);
    if (!record) {
        return MOVE_NONE;
    }
    for (; record->number != MOVE_CLASS_END; record++) {
        if (move_class == record->number &&
            record->subclass == MOVE_SUBCLASS_DEFAULT) {
            move = record->first;
            break;
        }
    }
    return move;
}

Unit *unit_hang_unit(Unit *unit)
{
    Unit *hung_from = 0;
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    if (state->hang.hung) {
        hung_from = state->hang.unit;
    }
    return hung_from;
}

// probe both ways along the unit's local y axis
#define STEP_GROUND_REACH 0.35F

void unit_step_to_ground(Unit *unit)
{
    // @hack spelling: set x, z and y in that order instead of x, y and z
    Vector step;
    step.x = unit->matrices[UNIT_OWN_MATRICES]._41;
    step.z = unit->matrices[UNIT_OWN_MATRICES]._43;
    step.y = 0.0F;
    floats3_add(unit->root_offset, unit->root_offset, &step.x);
    matrix_stack_push();
    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_transform_point_from_to(&matrix_current, &step.x, unit->position);
    matrix_pop(1);
    if (probe_segment_centred(&step, (const Vector *)&unit->matrices[0]._21,
                              &unit->positions[0], 0, 0, 0, STEP_GROUND_REACH,
                              unit)) {
        vector_copy3(&unit->positions[0], &step);
    }
}

int unit_of_kind_move_listed(Unit *unit, int kind, unsigned short move,
                             int list)
{
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS ||
        kind != unit->kind) {
        return 0;
    }
    return unit_move_listed(unit, move, list);
}

int ryu_skips_nearest_look(Unit *unit)
{
    unsigned short move = unit->move;
    if (unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS ||
        unit->kind != CHAR_RYU) {
        return 0;
    }
    return unit_move_listed(unit, move, RYU_SKIP_NEAREST_LOOK_MOVES);
}

int unit_drop_to_rest(int index)
{
    int dropped = 0;
    if (map_state != MAP_STATE_RUNNING) {
        return 0;
    }
    Unit *unit = character_in_range_signed(index);
    if (!unit) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    if (unit->move_class == MOVE_CLASS_ALOFT && state->class_steps > 0 &&
        state->velocity.y < -DROP_SPEED) {
        if (rooms_find_containing(ROOM_OUT_OF_REACH, unit->position) == -1) {
            mark_trail_clear(index);
            state->move_restart = 1;
            vector_copy3(&unit->positions[0], &state->decision.standing_point);
            vector_copy3(&unit->positions[1], &unit->positions[0]);
            vector_copy3(&unit->positions[2], &unit->positions[0]);
            vector_set(&state->velocity, 0.0F, 0.0F, 0.0F, 0.0F);
            vector_copy3(&state->decision.snapshot.unit_point,
                         &unit->positions[0]);
            unit_move_start(index, 0);
            dropped = unit_column_rest(unit, 0, 0, 0, 0) ? DROP_RESTED
                                                         : DROP_UNRESTED;
        }
    }
    return dropped;
}

int unit_enabled(Unit *unit)
{
    int enabled = 0;
    if ((unit != &units[0] || player_control) &&
        character_states[unit->record].enabled) {
        enabled = 1;
    }
    return enabled;
}

int unit_blow_just_taken(Unit *unit)
{
    int taken = 0;
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    if (state->blow.taken && state->blow_steps <= 1) {
        taken = 1;
    }
    return taken;
}

int unit_rest_face_get(unsigned short *face, Unit *unit)
{
    int found = 0;
    if (unit && unit->family == UNIT_CHARACTER && unit->record < CHARACTERS) {
        CharacterState *state = &character_states[unit->record];
        if (state->surroundings.found) {
            if (face) {
                *face = state->surroundings.rest_face;
            }
            found = 1;
        } else {
            // @hack spelling: check carrier < UNITS before calling
            // character_at(carrier) instead of using
            // character_in_range(carrier)
            unsigned char carrier = unit->carrier;
            if (carrier < UNITS) {
                Unit *carrier_unit = character_at(carrier);
                if (carrier_unit) {
                    state = &character_states[carrier_unit->record];
                    if (state->surroundings.found) {
                        if (face) {
                            *face = state->surroundings.rest_face;
                        }
                        found = 1;
                    }
                }
            }
        }
        return found;
    }
    return 0;
}
