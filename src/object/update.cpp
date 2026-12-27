// the first move request wins. later transitions still run and can change the
// object or its attachments before the move starts

#ifdef NGB_ARM64
#include <stdio.h>
#include <stdlib.h>
#endif
#include <stddef.h>
#include "character/file.h"
#include "character/move.h"
#include "character/query.h"
#include "collision/query.h"
#include "contact/contact.h"
#include "game/play.h"
#include "item/carried.h"
#include "item/state.h"
#include "item/table.h"
#include "item/unit.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "object/command.h"
#include "object/drive.h"
#include "object/feature.h"
#include "object/hit_zones.h"
#include "object/object.h"
#include "object/state.h"
#include "sound/play.h"
#include "system/compiler.h"
#include "system/task.h"
#include "unit/kinds.h"
#ifdef NGB_ARM64
#include "unit/none.h"
#endif
#include "unit/unit.h"

#define OBJECT_MOVE_GONE 0

void objects_step(void);
void objects_queue(void);
void object_transitions_run(int index);
void transition_after_steps(int index, const ObjectCommand *command);
void transition_on_touch(int index, const ObjectCommand *command);
void transition_on_touch_hung(int index, const ObjectCommand *command);
void transition_on_height(int index, const ObjectCommand *command);
void transition_unsupported(int index, const ObjectCommand *command);
void transition_supported(int index, const ObjectCommand *command);
void transition_on_motion_ended(int index, const ObjectCommand *command);
void transition_end_motion(int index, const ObjectCommand *command);
void transition_attach(int index, const ObjectCommand *command);
void transition_hang_on_object(int index, const ObjectCommand *command);
void items_hung_finish_arw(unsigned char carrier);
void items_hung_finish_part_attach(unsigned char carrier);
void transition_on_hit(int index, const ObjectCommand *command);
void transition_count_after_motion(int index, const ObjectCommand *command);
void transition_count(int index, const ObjectCommand *command);
void transition_on_character_move(int index, const ObjectCommand *command);
void transition_hit_zones(int index);
void transition_on_downward_strike(int index, const ObjectCommand *command);
void transition_unhung(int index, const ObjectCommand *command);

static inline bool hit_mode_is(unsigned short mode, unsigned short expected)
{
    return mode == expected;
}

CarrierKey carrier_keys[UNITS];

void objects_task(void)
{
    objects_reset();
    for (;;) {
        task_leave(1);
        if (!world_paused || !world_paused_before) {
            objects_step();
            placed_meshes_collect_objects();
        }
        objects_queue();
    }
}

void objects_step(void)
{
    for (unsigned int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family != UNIT_OBJECT) {
            continue;
        }
        object_transitions_run(i);
        ObjectState *state = &object_states[unit->record];
        if (state->move_requested) {
            state->move_requested = 0;
            unit->move = state->next_move;
            state->next_move = 0;
        }
#ifdef NGB_ARM64
        // UNIT_NONE has no entry in units. an empty key also uses
        // UNIT_NO_FAMILY
        if (unit->carrier != UNIT_NONE && unit->carrier >= UNITS) {
            fprintf(stderr,
                    "objects_step: unit %u kind %u move %d carrier %u\n", i,
                    unit->kind, unit->move, unit->carrier);
            abort();
        }
        unsigned char carrier_family = unit->carrier == UNIT_NONE
                                           ? UNIT_NO_FAMILY
                                           : units[unit->carrier].family;
#else
        // @hack spelling: read Unit.family at a byte offset from the carrier's
        // address held by reference
        const unsigned int &carrier_address =
            (unsigned int)units + (unsigned int)unit->carrier * sizeof(Unit);
#endif
        CarrierKey *key = &carrier_keys[i];
#ifdef NGB_ARM64
        if (key->family && key->family != carrier_family) {
#else
        // @bug memory: zero means UNIT_CHARACTER, so character carriers bypass
        // this check. an empty key has family UNIT_NO_FAMILY, which lets the
        // comparison read past units at UNIT_NONE
        if (key->family &&
            key->family != *(const unsigned char *)(carrier_address +
                                                    offsetof(Unit, family))) {
#endif
            unit->carrier = UNIT_NONE;
            key->family = UNIT_NO_FAMILY;
            key->kind = CARRIER_KEY_NO_KIND;
            key->number = CARRIER_KEY_NO_NUMBER;
        }
        if (unit->move == OBJECT_MOVE_GONE) {
            object_release(unit);
            continue;
        }
        object_move_enter(i);
        object_place_on_carrier(i);
        object_drive_run(i);
        object_commands_step(i);
        object_features_step(i);
        object_state_step(i);
    }
}

void objects_queue(void)
{
    for (unsigned int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_OBJECT &&
            units[i].move != OBJECT_MOVE_GONE) {
            object_draw_prepare(i);
            object_features_queue(i);
        }
    }
}

void object_transitions_run(int index)
{
    for (ObjectCommand *command =
             object_states[units[index].record].transitions;
         command->op != TRANSITIONS_END; command++) {
        switch (command->op) {
        case TRANSITION_AFTER_STEPS:
            transition_after_steps(index, command);
            break;
        case TRANSITION_ON_TOUCH:
            transition_on_touch(index, command);
            break;
        case TRANSITION_ON_HEIGHT:
            transition_on_height(index, command);
            break;
        case TRANSITION_UNSUPPORTED:
            transition_unsupported(index, command);
            break;
        case TRANSITION_SUPPORTED:
            transition_supported(index, command);
            break;
        case TRANSITION_ON_MOTION_ENDED:
            transition_on_motion_ended(index, command);
            break;
        case TRANSITION_END_MOTION:
            transition_end_motion(index, command);
            break;
        case TRANSITION_ATTACH:
            transition_attach(index, command);
            break;
        case TRANSITION_HANG_ON_OBJECT:
            transition_hang_on_object(index, command);
            break;
        case TRANSITION_ON_TOUCH_HUNG:
            transition_on_touch_hung(index, command);
            break;
        case TRANSITION_ON_HIT:
            transition_on_hit(index, command);
            break;
        case TRANSITION_COUNT_AFTER_MOTION:
            transition_count_after_motion(index, command);
            break;
        case TRANSITION_COUNT:
            transition_count(index, command);
            break;
        case TRANSITION_ON_CHARACTER_MOVE:
            transition_on_character_move(index, command);
            break;
        case TRANSITION_HIT_ZONES:
            transition_hit_zones(index);
            break;
        case TRANSITION_ON_DOWNWARD_STRIKE:
            transition_on_downward_strike(index, command);
            break;
        case TRANSITION_UNHUNG:
            transition_unhung(index, command);
            break;
        }
    }
}

void transition_after_steps(int index, const ObjectCommand *command)
{
    unsigned char move = command->words[1];
    if (command->words[0] <= object_states[units[index].record].move_steps) {
        object_move_request(index, move);
    }
}

void transition_on_touch(int index, const ObjectCommand *command)
{
    ObjectState *state = &object_states[units[index].record];
    UnitContacts *now = &units[index].contacts[0];
    UnitContacts *before_last = &units[index].contacts[2];
    unsigned char family = command->words[0];
    unsigned short kind = command->words[1];
    unsigned char move = command->words[2];
    for (int i = 0; i < CONTACT_PAIRS; i++) {
        if (now->pairs[i].used &&
            (now->pairs[i].other != before_last->pairs[i].other ||
             !before_last->pairs[i].used) &&
            family == units[now->pairs[i].other].family &&
            kind == units[now->pairs[i].other].kind) {
            state->trigger = now->pairs[i].other;
            object_move_request(index, move);
            return;
        }
    }
}

void transition_on_touch_hung(int index, const ObjectCommand *command)
{
    ObjectState *state = &object_states[units[index].record];
    UnitContacts *now = &units[index].contacts[0];
    UnitContacts *before_last = &units[index].contacts[2];
    unsigned char family = command->words[0];
    unsigned short kind = command->words[0] >> 16;
    unsigned char carrier_family = command->words[1];
    unsigned short carrier_kind = command->words[1] >> 16;
    unsigned char move = command->words[2];
    char mode = command->words[2] >> 8;
    if (mode) {
        if (index == units[0].carrier && ryu_skips_area_triggers(&units[0])) {
            return;
        }
        if (mode == TRANSITION_TOUCH_SKIP_HANGING_PLAYER &&
            index == units[0].carrier &&
            (units[0].move_class == MOVE_CLASS_GROUND ||
             units[0].move_class == MOVE_CLASS_ALOFT) &&
            (units[0].move_subclass == MOVE_SUBCLASS_DEFAULT ||
             units[0].move_subclass == MOVE_SUBCLASS_STRIKE)) {
            return;
        }
    }
    bool found = false;
    int i;
    for (i = 0; i < CONTACT_PAIRS; i++) {
        // @bug memory: a byte can't equal 0xffff. an unattached unit still
        // indexes units[UNIT_NONE]
        if (now->pairs[i].used &&
            (now->pairs[i].other != before_last->pairs[i].other ||
             !before_last->pairs[i].used) &&
            family == units[now->pairs[i].other].family &&
            kind == units[now->pairs[i].other].kind &&
#ifdef NGB_ARM64
            units[now->pairs[i].other].carrier != UNIT_NONE &&
#else
            units[now->pairs[i].other].carrier != 0xffff &&
#endif
            carrier_family ==
                units[units[now->pairs[i].other].carrier].family &&
            carrier_kind == units[units[now->pairs[i].other].carrier].kind) {
            found = true;
            break;
        }
    }
    if (!found) {
        return;
    }
    state->trigger = now->pairs[i].other;
    if (mode) {
        items_hung_finish_arw(index);
        items_hung_finish_part_attach(index);
    }
    object_move_request(index, move);
}

void transition_on_height(int index, const ObjectCommand *command)
{
    unsigned char move = command->words[2];
    float offset = FIXED_FLOAT(command->words[0]);
    ObjectState *state = &object_states[units[index].record];
    if ((unsigned char)command->words[1]) {
        if (!(units[index].position[1] >= state->home.y + offset)) {
            return;
        }
    } else if (!(state->home.y + offset >= units[index].position[1])) {
        return;
    }
    object_move_request(index, move);
}

void transition_unsupported(int index, const ObjectCommand *command)
{
    UnitContacts *now = &units[index].contacts[0];
    for (int i = 0; i < CONTACT_PAIRS; i++) {
        if (units[now->pairs[i].other].family != UNIT_ITEM &&
            now->pairs[i].used && now->pairs[i].direction.y > 0.0F) {
            return;
        }
    }
    for (int i = 0; i < CONTACT_POINTS; i++) {
        // @bug logic: the point test uses pairs[i].direction instead of the
        // point's normal. from the ninth point on it reads beyond the pair
        // array
        if (now->points[i].used && now->pairs[i].direction.y > 0.0F) {
            return;
        }
    }
    object_move_request(index, command->words[0]);
}

void transition_supported(int index, const ObjectCommand *command)
{
    UnitContacts *now = &units[index].contacts[0];
    for (int i = 0; i < CONTACT_PAIRS; i++) {
        if (units[now->pairs[i].other].family != UNIT_ITEM &&
            now->pairs[i].used && now->pairs[i].direction.y > 0.0F) {
            goto request;
        }
    }
    for (int i = 0; i < CONTACT_POINTS; i++) {
        if (now->points[i].used && now->points[i].normal.y > 0.0F) {
            goto request;
        }
    }
    return;
request:
    object_move_request(index, command->words[0]);
}

void transition_on_motion_ended(int index, const ObjectCommand *command)
{
    if (units[index].motion_state == UNIT_MOTION_ENDED) {
        object_move_request(index, command->words[0]);
    }
}

void transition_end_motion(int index, const ObjectCommand *command)
{
    units[index].motion_state = UNIT_MOTION_ENDED;
    object_move_request(index, command->words[0]);
}

void transition_attach(int index, const ObjectCommand *command)
{
    switch (command->words[0]) {
    case TRANSITION_ATTACH_ALL:
        object_attach_doors_and_mirror(index);
        // fall through
    case TRANSITION_ATTACH_SWITCH:
        object_attach_switch(index);
    }
    object_move_request(index, command->words[1]);
}

void transition_hang_on_object(int index, const ObjectCommand *command)
{
    // @hack spelling: candidate advances with i, starting before the carrier
    // test
    Unit *candidate = units;
    if (units[index].carrier != UNIT_NONE) {
        return;
    }
    for (unsigned int i = 0; i < UNITS; i++, candidate++) {
        if (index != i && candidate->family == UNIT_OBJECT &&
            command->words[0] == candidate->kind) {
            if (command->words[1] >= candidate->part_count) {
                return;
            }
            ObjectPlacement hang;
            // @hack redundant: object_attach ignores kind
            hang.kind = 1;
            hang.unit = index;
            hang.carrier = i;
            hang.part = command->words[1];
            matrix_stack_push();
            Unit *carrier = &units[hang.carrier];
            Unit *unit = &units[hang.unit];
            matrix_base_get(&hang.matrix);
            // @bug logic: the offset is relative to the carrier, but
            // object_place_on_carrier applies it relative to the part. a
            // displaced or rotated part can move the object on attachment
            matrix_load_inverse(&carrier->matrices[0]);
            {
                __declspec(align(16)) Matrix inverse;
                matrix_current_get(&inverse);
                matrix_load(&unit->matrices[0]);
                // @bug logic: reversed multiplication order rotates the object
                // on attachment unless the two rotations commute
                matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                         inverse.m);
            }
            matrix_copy_rotation(hang.matrix.m, matrix_current.m);
            matrix_load_at(&carrier->matrices[0], carrier->position);
            {
                __declspec(align(16)) Matrix placed;
                matrix_current_get(&placed);
                matrix_load_inverse(&placed);
            }
            matrix_current_transform_point(&hang.position.x, unit->position);
            matrix_pop(1);
            object_attach(&hang);
            return;
        }
    }
}

// @hack type: the int index narrows to a byte on entry
int item_unit_first_owner_is_player(int index)
{
    return item_states[units[(unsigned char)index].record].first_owner == 0;
}

int item_strike_allowed(unsigned short kind)
{
    int result = 1;
    if (kind == ITEM_ARW02 &&
        character_item_slot(ITEM_BOW02, &units[0]) != -1) {
        result = 0;
    }
    return result;
}

void items_hung_finish_arw(unsigned char carrier)
{
    Unit *unit = units;
    for (int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_ITEM &&
            item_category(unit->kind) == ITEM_CATEGORY_ARW &&
            unit->carrier == carrier) {
            item_unit_finish(unit);
        }
    }
}

void items_hung_finish_part_attach(unsigned char carrier)
{
    Unit *unit = units;
    for (int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_ITEM &&
            item_category(unit->kind) == ITEM_CATEGORY_PART_ATTACH &&
            unit->carrier == carrier) {
            item_unit_finish(unit);
        }
    }
}

#define OBJECT_ARW03_HIT_MOVE 2

void transition_on_hit(int index, const ObjectCommand *command)
{
    ObjectState *state = &object_states[units[index].record];
    UnitContacts *now = &units[index].contacts[0];
    UnitContacts *before_last = &units[index].contacts[2];
    unsigned char accepted = 0;
    int player_hangs_listed = 0;
    if (index == units[0].carrier && ryu_skips_area_triggers(&units[0])) {
        player_hangs_listed = 1;
    }
    unsigned short mode = command->words[0];
    unsigned char move = command->words[1];
    int i = 0;
    do {
        ContactStrike *slot = &now->strikes[i];
        unsigned char striker = slot->striker;
        if (!slot->used) {
            continue;
        }
        if (slot->striker == before_last->strikes[i].striker &&
            before_last->strikes[i].used) {
            continue;
        }
        if (player_hangs_listed) {
            continue;
        }
        if (units[striker].family == UNIT_ITEM) {
            if (units[striker].carrier != UNIT_NONE && units[striker].carrier) {
                continue;
            }
            unsigned short kind = units[striker].kind;
            unsigned char category = item_category(kind);
            if (hit_mode_is(mode, TRANSITION_HIT_STRIKE)) {
                if (category == ITEM_CATEGORY_DOWNWARD_02 ||
                    category == ITEM_CATEGORY_LIGHT_ZONE_HIT ||
                    category == ITEM_CATEGORY_ARW ||
                    category == ITEM_CATEGORY_SINGLE_ATTACH ||
                    category == ITEM_CATEGORY_DOWNWARD_15 ||
                    category == ITEM_CATEGORY_ROD_GROUP_EXTRA ||
                    category == ITEM_CATEGORY_NO_PAUSE_17 ||
                    (category == ITEM_CATEGORY_NO_PAUSE_18 &&
                     units[striker].move == OBJECT_CATEGORY_18_HIT_MOVE) ||
                    (category == ITEM_CATEGORY_PLAYER_STRIKE &&
                     item_unit_first_owner_is_player(striker))) {
                    state->trigger = striker;
                    accepted = 1;
                    items_hung_finish_part_attach(index);
                    if (category == ITEM_CATEGORY_ARW) {
                        item_request_on_hit(striker);
                    }
                    break;
                }
                if (kind == ITEM_EX_SYURI &&
                    units[striker].move == OBJECT_EX_SYURI_HIT_MOVE) {
                    state->trigger = striker;
                    accepted = 1;
                    items_hung_finish_part_attach(index);
                    break;
                }
                if (unit_carrier_strike_before_listed(striker)) {
                    state->trigger = striker;
                    accepted = 1;
                    items_hung_finish_part_attach(index);
                    break;
                }
            } else if (hit_mode_is(mode, TRANSITION_HIT_ROD_GROUP)) {
                if ((category == ITEM_CATEGORY_DOWNWARD_15 &&
                     kind != ITEM_BOKUX) ||
                    kind == ITEM_ROD3) {
                    state->trigger = striker;
                    accepted = 1;
                    items_hung_finish_arw(index);
                    items_hung_finish_part_attach(index);
                    break;
                }
            } else if (hit_mode_is(mode, TRANSITION_HIT_ROD_GROUP_EXTENDED)) {
                if ((category == ITEM_CATEGORY_DOWNWARD_15 &&
                     kind != ITEM_BOKUX) ||
                    category == ITEM_CATEGORY_ROD_GROUP_EXTRA ||
                    units[striker].kind == ITEM_ROD3) {
                    state->trigger = striker;
                    accepted = 1;
                    items_hung_finish_arw(index);
                    items_hung_finish_part_attach(index);
                    break;
                }
            } else if (hit_mode_is(mode, TRANSITION_HIT_STRIKE_CLEAR_ARROWS)) {
                if (category == ITEM_CATEGORY_DOWNWARD_02 ||
                    category == ITEM_CATEGORY_LIGHT_ZONE_HIT ||
                    (category == ITEM_CATEGORY_ARW &&
                     item_strike_allowed(kind)) ||
                    category == ITEM_CATEGORY_SINGLE_ATTACH ||
                    category == ITEM_CATEGORY_DOWNWARD_15 ||
                    category == ITEM_CATEGORY_ROD_GROUP_EXTRA ||
                    category == ITEM_CATEGORY_NO_PAUSE_17 ||
                    (category == ITEM_CATEGORY_NO_PAUSE_18 &&
                     units[striker].move == OBJECT_CATEGORY_18_HIT_MOVE) ||
                    (category == ITEM_CATEGORY_PLAYER_STRIKE &&
                     item_unit_first_owner_is_player(striker))) {
                    state->trigger = striker;
                    accepted = 1;
                    items_hung_finish_arw(index);
                    items_hung_finish_part_attach(index);
                    if (category == ITEM_CATEGORY_ARW) {
                        item_request_on_hit(striker);
                    }
                    break;
                }
                if (kind == ITEM_EX_SYURI &&
                    units[striker].move == OBJECT_EX_SYURI_HIT_MOVE) {
                    state->trigger = striker;
                    accepted = 1;
                    items_hung_finish_arw(index);
                    items_hung_finish_part_attach(index);
                    break;
                }
                if (unit_carrier_strike_before_listed(striker)) {
                    state->trigger = striker;
                    accepted = 1;
                    items_hung_finish_arw(index);
                    items_hung_finish_part_attach(index);
                    break;
                }
            } else if (hit_mode_is(mode, TRANSITION_HIT_ROD_GROUP_OR_SHOT)) {
                if ((category == ITEM_CATEGORY_DOWNWARD_15 &&
                     kind != ITEM_BOKUX) ||
                    kind == ITEM_ROD3) {
                    state->trigger = striker;
                    accepted = 1;
                    items_hung_finish_arw(index);
                    items_hung_finish_part_attach(index);
                    break;
                }
                if (kind == ITEM_EX_SYURI &&
                    units[striker].move == OBJECT_EX_SYURI_HIT_MOVE) {
                    state->trigger = striker;
                    accepted = 1;
                    items_hung_finish_arw(index);
                    items_hung_finish_part_attach(index);
                    break;
                }
                if (category == ITEM_CATEGORY_ARW && kind == ITEM_ARW03 &&
                    units[striker].move == OBJECT_ARW03_HIT_MOVE) {
                    state->trigger = striker;
                    accepted = 1;
                    items_hung_finish_arw(index);
                    items_hung_finish_part_attach(index);
                    break;
                }
            } else if (hit_mode_is(mode, TRANSITION_HIT_ARROW_FIRST_STRIKE)) {
                if (category == ITEM_CATEGORY_ARW &&
                    !item_unit_strike_index(striker)) {
                    state->trigger = striker;
                    accepted = 1;
                    break;
                }
            } else if (hit_mode_is(mode, TRANSITION_HIT_HAMMER)) {
                if (kind == ITEM_HAMMER) {
                    state->trigger = striker;
                    accepted = 1;
                    items_hung_finish_arw(index);
                    items_hung_finish_part_attach(index);
                    break;
                }
            }
        }
        if (units[striker].family == UNIT_CHARACTER &&
            (hit_mode_is(mode, TRANSITION_HIT_STRIKE) ||
             hit_mode_is(mode, TRANSITION_HIT_STRIKE_CLEAR_ARROWS))) {
            UnitHit *hit = unit_hit(striker, STATE_NOW);
            if (hit && hit->unscaled) {
                state->trigger = striker;
                accepted = 1;
                if (hit_mode_is(mode, TRANSITION_HIT_STRIKE_CLEAR_ARROWS)) {
                    items_hung_finish_arw(index);
                }
                items_hung_finish_part_attach(index);
                break;
            }
        }
    } while (++i < CONTACT_STRIKES);
    for (i = 0; i < CONTACT_PAIRS; i++) {
        ContactPair *pair = &now->pairs[i];
        unsigned char toucher = pair->other;
        if (pair->used &&
            (pair->other != before_last->pairs[i].other ||
             !before_last->pairs[i].used) &&
            !player_hangs_listed && units[toucher].family == UNIT_CHARACTER &&
            hit_mode_is(mode, TRANSITION_HIT_PLAYER_TOUCH) && toucher == 0) {
            accepted = 1;
            break;
        }
    }
    if (accepted) {
        object_move_request(index, move);
    }
}

#define COUNT_FIRST_SOUND (SOUND_BANK_OBJECT | SOBJ_ZP_HATCH003 << 8 | 2)
#define COUNT_AGAIN_SOUND (SOUND_BANK_OBJECT | SOBJ_ZP_HATCH003 << 8 | 3)

void transition_count_after_motion(int index, const ObjectCommand *command)
{
    unsigned char motion_state = units[index].motion_state;
    if (object_states[units[index].record].move_steps == 1) {
        if (object_counters[units[index].number] == 0) {
            sound_start(COUNT_FIRST_SOUND, index, 0,
                        &units[index].positions[0]);
        } else {
            sound_start(COUNT_AGAIN_SOUND, index, 0,
                        &units[index].positions[0]);
        }
    }
    if (motion_state == UNIT_MOTION_ENDED) {
        if (++object_counters[units[index].number] >=
            object_counter_limits[units[index].number]) {
            object_move_request(index, command->words[1]);
        } else {
            object_move_request(index, object_counters[units[index].number] +
                                           command->words[0]);
        }
    }
}

void transition_count(int index, const ObjectCommand *command)
{
    // @hack spelling: both branches write motion_state through unit
    Unit *unit = &units[index];
    if (++object_counters[units[index].number] >=
        object_counter_limits[units[index].number]) {
        unit->motion_state = UNIT_MOTION_ENDED;
        object_move_request(index, command->words[1]);
    } else {
        unit->motion_state = UNIT_MOTION_ENDED;
        object_move_request(index, object_counters[units[index].number] +
                                       command->words[0]);
    }
}

void transition_on_character_move(int index, const ObjectCommand *command)
{
    unsigned short kind = command->words[0];
    unsigned char slot = command->words[1];
    unsigned char move = command->words[2];
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_CHARACTER && kind == unit->kind &&
            unit_move_for_slot(unit, slot) == unit->move) {
            object_move_request(index, move);
            return;
        }
    }
}

void transition_hit_zones(int index)
{
    unsigned char move = hit_zones_step(index);
    if (move != units[index].move) {
        object_move_request(index, move);
    }
}

#define STRIKE_STEEPLY_DOWN (-0.95F)
#define STRIKE_ANY_ITEM_MOTION 0x6bb

void transition_on_downward_strike(int index, const ObjectCommand *command)
{
    UnitContacts *now = &units[index].contacts[0];
    UnitContacts *before_last = &units[index].contacts[2];
    unsigned char move = command->words[0];
    int found = 0;
    for (int i = 0; i < CONTACT_STRIKES; i++) {
        unsigned char striker = now->strikes[i].striker;
        if (now->strikes[i].used &&
            (now->strikes[i].striker != before_last->strikes[i].striker ||
             !before_last->strikes[i].used) &&
            units[striker].family == UNIT_ITEM) {
            unsigned char carrier = units[striker].carrier;
            if (carrier == UNIT_NONE ||
                (units[carrier].family == UNIT_CHARACTER &&
                 (units[carrier].kind == CHAR_RYU ||
                  units[carrier].kind == CHAR_E_RYU))) {
                unsigned char category = item_category(units[striker].kind);
                // @bug memory: unattached items read motion and velocity past
                // units at UNIT_NONE
#ifdef NGB_ARM64
                bool none = carrier == UNIT_NONE;
                unsigned short motion =
                    none ? UNIT_NONE_MOTION : units[carrier].motion;
                const Vector *velocity = none ? unit_none_last_velocity()
                                              : &units[carrier].velocities[2];
#endif
                if (category == ITEM_CATEGORY_DOWNWARD_02 ||
                    category == ITEM_CATEGORY_DOWNWARD_15 ||
                    category == ITEM_CATEGORY_LIGHT_ZONE_HIT ||
#ifdef NGB_ARM64
                    motion == STRIKE_ANY_ITEM_MOTION) {
                    Vector direction;
                    vector_normalize(&direction, velocity);
#else
                    units[carrier].motion == STRIKE_ANY_ITEM_MOTION) {
                    Vector direction;
                    vector_normalize(&direction, &units[carrier].velocities[2]);
#endif
                    if (direction.y < STRIKE_STEEPLY_DOWN) {
                        found = 1;
                        break;
                    }
                }
            }
        }
    }
    if (found) {
        object_move_request(index, move);
    }
}

void transition_unhung(int index, const ObjectCommand *command)
{
    unsigned char move = command->words[0];
    if (units[index].carrier == UNIT_NONE) {
        object_move_request(index, move);
    }
}
