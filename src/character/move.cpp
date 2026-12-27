#include "character/actions.h"
#include "character/decision_block.h"
#include "character/file.h"
#include "character/hold.h"
#include "character/info.h"
#include "character/keyed_record.h"
#include "character/links.h"
#include "character/move.h"
#include "character/rule.h"
#include "character/state.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/routine.h"
#include "unit/unit.h"

int unit_move_class_set(Unit *unit, unsigned short move);
void unit_kotei_action_raise(Unit *unit);
int unit_move_class_due(Unit *unit);
int unit_move_action_due(Unit *unit);

// read the step from the active rule of this kind. return 0 without writing if
// no rule applies
static inline int unit_rule_steps(unsigned short *steps, Unit *unit, int kind)
{
    UnitRule *rule = unit_rule(unit, UNIT_RULE_KEY(kind, UNIT_RULE_NOW));
    if (!rule) {
        return 0;
    }
    *steps = rule->word_a;
    return 1;
}

void unit_move_start(unsigned short index, unsigned short move)
{
    Unit *unit = character_in_range(index);
    if (!unit) {
        return;
    }
    unit_move_set(unit, move);
    unit_motion_start(unit, MOTION_REQUEST_START);
    unit_move_update(unit);
}

void unit_move_start_next(unsigned short index)
{
    Unit *unit = character_in_range(index);
    if (!unit) {
        return;
    }
    unit_move_set(unit, unit_move_next(unit, unit->move));
    unit_motion_start(unit, MOTION_REQUEST_BLEND);
    unit_move_update(unit);
}

void unit_move_set(Unit *unit, unsigned short move)
{
    if (!unit_move_class_set(unit, move)) {
        return;
    }
    CharacterState *state = &character_states[unit->record];
    unsigned char action = unit_move_action(unit, move);
    if (state->action != action) {
        state->action_steps = 0;
    }
    unit->move = move;
    state->action = action;
    state->action_next = action;
}

int unit_move_class_set(Unit *unit, unsigned short move)
{
    int result = 0;
    unsigned char number;
    unsigned char subclass;
    if (unit_move_class_find(unit, move, &number, &subclass)) {
        if (unit->move_class != number) {
            character_states[unit->record].class_steps = 0;
        }
        unit->move_class = number;
        unit->move_subclass = subclass;
        result = 1;
    }
    return result;
}

int unit_move_class_find(Unit *unit, unsigned short move, unsigned char *number,
                         unsigned char *subclass)
{
    int found = 0;
    MoveClass *best = 0;
    MoveClass *record = (MoveClass *)unit_section(unit, UNIT_MOVE_CLASSES);
    if (!record) {
        return 0;
    }
    for (; record->number != MOVE_CLASS_END; record++) {
        if (record->first <= move && (!best || best->first < record->first)) {
            best = record;
        }
    }
    if (record->first <= move) {
        return 0;
    }
    if (best) {
        if (number) {
            *number = best->number;
        }
        if (subclass) {
            *subclass = best->subclass;
        }
        found = 1;
    }
    return found;
}

void unit_move_clear(unsigned short index, unsigned char move_class)
{
    Unit *unit = character_in_range(index);
    if (!unit) {
        return;
    }
    CharacterState *state = &character_states[unit->record];
    unit->move = MOVE_NONE;
    unit->move_class = move_class;
    unit->move_subclass = MOVE_SUBCLASS_NO_MOVE;
    state->action = ACTION_NONE;
    state->action_next = ACTION_NONE;
}

#define MOTION_NO_MOVE 1

void unit_motion_start(Unit *unit, unsigned char request)
{
    CharacterState *state = &character_states[unit->record];
    unsigned short move = unit->move;
    Move *record = unit_move(unit, move);
    unsigned short motion;
    if (!record) {
        motion = MOTION_NO_MOVE;
    } else {
        motion = record->motion;
    }
    unit->motion = motion;
    UnitRule *rule =
        unit_rule(unit, UNIT_RULE_KEY(RULE_KIND_MOTION_RATE, UNIT_RULE_NOW));
    float rate = rule ? rule->float_a : 1.0F;
    unit->motion_request = request;
    unit->motion_rate = rate;
    state->move_steps = 0;
    state->chain_open_steps = 0;
    state->chain_closed_steps = 0;
    chain_counts_reset(&state->chain);
    for (int i = RECENT_MOVES - 1; i > 0; i--) {
        state->decision.recent_moves[i] = state->decision.recent_moves[i - 1];
    }
    state->decision.recent_moves[0].move = unit->move;
    state->decision.recent_moves[0].steps = 0;
}

// part selection and delay in steps for TRAIT_STRUCK_SPRAY after a fatal blow
#define STRUCK_SPRAY_SELECTION 1
#define STRUCK_SPRAY_STEPS 2

void unit_move_update(Unit *unit)
{
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return;
    }
    CharacterState *state = &character_states[unit->record];
    CharacterInfo *info = &character_infos[unit->record];
    if (unit_move_class_due(unit)) {
        unsigned char subclass = unit->move_subclass;
        unit_move_class_set(unit, unit_move_next(unit, unit->move));
        unit->move_subclass = subclass;
        if (state->hold.state != HOLD_NONE) {
            if (state->hold.kind != HOLD_AT_PLACE &&
                state->hold.kind != HOLD_PLACE_HOST) {
                CharacterState *partner =
                    &character_states[state->hold.unit->record];
                partner->hold.state = HOLD_NONE;
                partner->dealt = 0;
            }
            state->hold.state = HOLD_NONE;
        }
        if (state->hang.hung) {
            state->hang.hung = 0;
            state->hang.released = 1;
        }
    }
    if (unit_move_action_due(unit)) {
        state->action_next =
            unit_move_action(unit, unit_move_next(unit, unit->move));
    }
    unsigned char stance_rule;
    unsigned char position_mode;
    if (!unit_rule_stance_and_offset(&stance_rule, &position_mode, unit)) {
        stance_rule = STANCE_RULE_DEFAULT;
        position_mode = POSITION_NO_OFFSET;
    }
    state->blow_stance_rule = stance_rule;
    state->position_mode = position_mode;
    if (unit_has_trait(unit, TRAIT_STRUCK_SPRAY) &&
        unit->move_subclass == MOVE_SUBCLASS_STRUCK &&
        info->health_total == 0 && state->blow_steps == STRUCK_SPRAY_STEPS) {
        int lift;
        if (unit_struck_owner_word(&lift, unit)) {
            unit_routine_start(unit_index(unit), UNIT_ROUTINE_SELECTION_SPRAY,
                               STRUCK_SPRAY_SELECTION, lift, 0);
        }
    }
    int kotei = 0;
    if (unit_index_of_kind(CHAR_KOTEI) < UNITS) {
        kotei = KOTEI_PLACED;
    }
    if (unit_index_of_kind(CHAR_S_KOT) < UNITS) {
        kotei = KOTEI_S_KOT_PLACED;
    }
    state->kotei = kotei;
    unit_kotei_action_raise(unit);
}

void unit_kotei_action_raise(Unit *unit)
{
    CharacterState *state = &character_states[unit->record];
    if (state->kotei == KOTEI_PLACED && state->action == ACTION_IDLE) {
        state->action = ACTION_PLACED;
    }
}

// class and action_next can change on different steps
int unit_move_class_due(Unit *unit)
{
    int result = 0;
    if (unit->motion_request == 0 && (unit->move_due & UNIT_MOVE_DUE_CLASS)) {
        result = 1;
    } else {
        unsigned short steps;
        if (unit_rule_steps(&steps, unit, RULE_KIND_NEXT_CLASS_STEP) &&
            steps == character_states[unit->record].move_steps) {
            result = 1;
        }
    }
    return result;
}

int unit_move_action_due(Unit *unit)
{
    int result = 0;
    if (unit->motion_request == 0 && (unit->move_due & UNIT_MOVE_DUE_ACTION)) {
        result = 1;
    } else {
        unsigned short steps;
        if (unit_rule_steps(&steps, unit, RULE_KIND_NEXT_ACTION_STEP) &&
            steps == character_states[unit->record].move_steps) {
            result = 1;
        }
    }
    return result;
}

unsigned short unit_move_next(Unit *unit, unsigned short move)
{
    Move *record = unit_move(unit, move);
    if (!record) {
        return MOVE_NONE;
    }
    return record->next;
}

unsigned char unit_move_action(Unit *unit, unsigned short move)
{
    Move *record = unit_move(unit, move);
    if (!record) {
        return ACTION_NONE;
    }
    return record->action;
}

Move *unit_move(Unit *unit, unsigned short move)
{
    Move *moves = (Move *)unit_section(unit, UNIT_MOVES);
    if (!moves) {
        return 0;
    }
    MoveClass *end = (MoveClass *)unit_section(unit, UNIT_MOVE_CLASSES);
    if (!end) {
        return 0;
    }
    while (end->number != MOVE_CLASS_END) {
        end++;
    }
    if (end->first <= move) {
        return 0;
    }
    return &moves[move];
}

// @hack spelling: duplicate the body of unit_move_for_slot_inline
unsigned short unit_move_for_slot(Unit *unit, unsigned char slot)
{
    if (!slot) {
        return 0;
    }
    unsigned short *moves =
        (unsigned short *)unit_section(unit, UNIT_SLOT_MOVES);
    if (!moves) {
        return 0;
    }
    return moves[slot];
}
