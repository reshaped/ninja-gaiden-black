#include <string.h>
#include "effect/kinds.h"
#include "character/file.h"
#include "character/info.h"
#include "character/move.h"
#include "character/strike.h"
#include "character/vitals.h"
#ifdef NGB_ARM64
#include "contact/mark.h"
#endif
#include "effect/effect.h"
#include "effect/request.h"
#ifdef NGB_ARM64
#include "effect/trail.h"
#endif
#include "effect/unit.h"
#include "game/data_file.h"
#include "game/difficulty.h"
#include "game/mode.h"
#include "game/world.h"
#include "item/category.h"
#include "item/current.h"
#include "item/file.h"
#include "item/hand.h"
#include "item/info.h"
#include "item/inventory.h"
#include "item/level.h"
#include "item/placement.h"
#include "item/rule.h"
#include "item/script/script.h"
#include "item/state.h"
#include "item/table.h"
#include "item/unit.h"
#include "item/use.h"
#include "map/room.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "save/saved_game.h"
#include "stage/stage.h"
#include "system/compiler.h"
#include "system/task.h"
#include "unit/create.h"
#include "unit/kinds.h"
#ifdef NGB_ARM64
#include "unit/none.h"
#endif
#include "unit/place.h"
#include "unit/remove.h"
#include "unit/unit.h"

void item_units_run(void);
void item_unit_take_back(void);
bool item_unit_take_ready_carrier(void);
void item_unit_update_motion(void);
void item_unit_step_phase(void);
bool item_conditions_hold(const ItemCondition *condition);
void item_unit_effect_request(unsigned char id, unsigned char target,
                              unsigned char on);
void item_unit_step_script(void);
void item_unit_end_step(void);
void item_state_reset(ItemState *state);
void item_state_reset_parts(ItemState *state);
unsigned char item_unit_free_number(unsigned short item);

static inline unsigned short *item_owner_moves_inline(int id)
{
    int *section = item_file_offsets(id);
    unsigned short *moves = 0;
    if (section && section[ITEM_FILE_OWNER_MOVES]) {
        moves = (unsigned short *)((char *)section +
                                   section[ITEM_FILE_OWNER_MOVES]);
    }
    return moves;
}

static inline const ItemCondition *
item_effect_conditions(const ItemCategoryEffect *effect)
{
    const ItemCondition *conditions = 0;
    // @hack redundant: item_unit_run_effects always supplies an effect with a
    // nonzero offset
    if (effect) {
        int offset = effect->conditions_offset;
        if (offset) {
            conditions =
                (const ItemCondition *)((char *)ITEM_CATEGORY_FILE + offset);
        }
    }
    return conditions;
}

// return the item entry. a missing file clears *parameters. a file without
// a parameter table leaves it unchanged
static inline Item *item_and_parameters(int id, ItemFile *file,
                                        ItemParameters **parameters)
{
    // @hack redundant: item_unit_make always supplies parameters
    if (parameters) {
        if (!file) {
            *parameters = 0;
        } else if (file->offsets[ITEM_FILE_PARAMETERS]) {
            *parameters =
                (ItemParameters *)((char *)file +
                                   file->offsets[ITEM_FILE_PARAMETERS]);
        }
    }
    return item_for_one_exit(id);
}

struct ItemState item_states[ITEM_RECORDS];

struct CharacterHand character_hands[CHARACTERS];

// a nonzero value would prevent consumption. never written
unsigned char item_spend_disabled;

float player_item_timers[PLAYER_ITEM_TIMERS];

PendingSpend inventory_pending;

int item_count;

float player_drain_fraction;

ItemFile *item_file_last;

void item_units_task(void)
{
    item_units_reset();
    for (;;) {
        task_leave(1);
        item_units_run();
        units_place_held(UNIT_PLACE_ITEMS);
    }
}

// defer items until their carriers have run
void item_units_run(void)
{
    unsigned char run[UNITS];
    for (int i = 0; i < UNITS; i++) {
        run[i] = units[i].family != UNIT_ITEM;
    }
    int waiting;
    // item_unit_select can change the current index mid-script. the rest of
    // the step and the loop continue from the selected item
    do {
        waiting = 0;
        for (item_current_index = 0; item_current_index < UNITS;
             item_current_index++) {
            if (units[item_current_index].family != UNIT_ITEM ||
                run[item_current_index]) {
                continue;
            }
            Unit *unit = &units[item_current_index];
            item_unit_make_current(unit);
            if (unit->carrier != UNIT_NONE &&
                units[unit->carrier].family == UNIT_ITEM &&
                !run[unit->carrier]) {
                waiting = 1;
                continue;
            }
            run[item_current_index] = 1;
            unit->place_hook = 0;
            item_unit_check_carrier(item_current_index);
            item_unit_update_motion();
            item_unit_step_phase();
            // an active motion already counted this step in
            // item_unit_step_phase. the else branch counts it twice
            if (item_current_unit->motion_state != UNIT_MOTION_PLAYING &&
                item_current_state->phase == ITEM_PHASE_RUNNING) {
                item_unit_take_back();
                item_unit_take_request();
                if (item_current_unit->move != ITEM_MOVE_GONE) {
                    if (item_current_unit->move_before !=
                        item_current_unit->move) {
                        item_unit_enter_move(item_current_index, 0);
                    }
                    if (item_current_unit->carrier != UNIT_NONE) {
                        item_unit_rehang(item_current_index, 0);
                        item_unit_place_on_carrier(
                            &units[item_current_unit->carrier],
                            item_current_unit, item_current_state);
                    }
                    item_unit_step_script();
                    if (item_current_state->move_requested &&
                        item_current_state->next_move == ITEM_MOVE_GONE) {
                        item_unit_take_request();
                    } else {
                        item_unit_run_effects();
                        item_unit_end_step();
                    }
                }
                if (item_current_unit->move == ITEM_MOVE_GONE) {
                    item_unit_run_effects();
                    item_unit_remove(item_current_unit);
                }
            } else {
                item_state_take_character_move(item_current_state,
                                               item_current_unit->carrier);
                item_current_state->steps++;
                item_current_state->move_steps++;
            }
        }
    } while (waiting);
}

void item_unit_select(int index)
{
    item_current_index = index;
    item_unit_make_current(&units[index]);
    item_unit_take_request();
}

void item_unit_take_request(void)
{
    ItemState *state = item_current_state;
    if (!state->move_requested) {
        return;
    }
    Unit *unit = item_current_unit;
    state->move_requested = 0;
    unit->move = state->next_move;
    state->next_move = 0;
    if (item_parameters(unit->kind)) {
        int id = unit->kind;
        Item *item = item_for_one_exit(id);
        if (item->flags & ITEM_DAMAGE_BY_MOVE) {
            item_current_info->damage = item_move_words(id)[unit->move].first;
        }
    }
}

void item_unit_enter_new_move(void)
{
    if (item_current_unit->move_before != item_current_unit->move) {
        item_unit_enter_move(item_current_index, 0);
    }
}

void item_unit_enter_move(unsigned char index, unsigned char take_nodes)
{
    Unit *unit = &units[index];
    ItemInfo *info = &item_infos[unit->record];
    ItemState *state = &item_states[unit->record];
    unsigned short move = unit->move;
    ItemMove entry;
    if (!item_move_get(&entry, state->category, move)) {
        // @hack redundant: item_move_get fails only for ITEM_MOVE_GONE, so this
        // writes the current move back
        if (unit->carrier != 0 ||
            unit->kind != character_infos[units[0].record].slot_items[0]) {
            unit->move = ITEM_MOVE_GONE;
        }
        return;
    }
    if (unit->carrier == UNIT_NONE) {
        unsigned short *owner_moves = item_owner_moves(unit->kind);
        if (owner_moves) {
            int from_listed = 0;
            int to_unlisted = 1;
            for (; *owner_moves; owner_moves++) {
                if (unit->move_before == *owner_moves) {
                    from_listed = 1;
                }
                if (move == *owner_moves) {
                    to_unlisted = 0;
                }
            }
            if (from_listed && to_unlisted) {
                unit->carrier = state->owner;
                state->owner_carries = 1;
            }
        }
        if (entry.hangs == ITEM_HANGS_TAKING_OWNER) {
            unit->carrier = state->owner;
            state->owner_carries = 1;
        }
    }
    state->move_steps = 0;
    // @hack link: clearing the used parts with a loop instead of memset keeps
    // difficulty_hit_scale inline at its first two uses below
    for (int i = 0; i < UNIT_PARTS; i++) {
        unit->part_used[i] = 0;
    }
    if (unit->model) {
        int count = model_file_info(unit->model->file)->mesh_count;
        unit->part_count = model_file_info(unit->model->file)->part_count;
        int i;
        for (i = 0; count > i; i++) {
            int kind = model_mesh(unit->model, i)->kind;
            if (kind != MESH_KIND_PLACED_PART && kind != MESH_KIND_PART) {
                break;
            }
            if (take_nodes) {
                unit->part_nodes[i] = model_node_first(unit->model, i);
            }
            if (!entry.in_place || kind == MESH_KIND_PLACED_PART) {
                unit->part_used[i] = 1;
                unit->part_entries[i] = i;
            }
        }
        info->part_count = i;
        state->part_count = i;
    }
    if (!state->part_count) {
        state->part_count = 1;
    }
    if (unit->carrier != UNIT_NONE) {
        unsigned short carrier = unit->carrier;
        float strike_scale = 1.0F;
        Strike *strike = unit_strike(carrier, 0, 0, STATE_NOW);
        if (strike) {
            strike_scale = strike->scale;
        }
        float difficulty_scale = 1.0F;
        if (carrier != 0) {
            UnitHit *hit = unit_hit(carrier, STATE_NOW);
            if (!hit || !hit->unscaled) {
                difficulty_scale = difficulty_hit_scale();
            }
        }
        info->damage_scale = difficulty_scale * strike_scale;
    }
    // @bug logic: owner is a unit index, always below the kind ID CHAR_E_RYU.
    // every non-player owner gets the difficulty multiplier
    else if (state->owner != 0 && state->owner != CHAR_E_RYU) {
        info->damage_scale = difficulty_hit_scale();
    } else {
        info->damage_scale = 1.0F;
    }
    if (unit->carrier != UNIT_NONE) {
        if (units[unit->carrier].family == UNIT_CHARACTER &&
            info->side != SIDE_NEUTRAL &&
            info->side != character_infos[units[unit->carrier].record].side) {
            if (game_mode_running != MODE_MISSION_PLAY &&
                !saved_game.difficulty && unit->kind == ITEM_EX_SYU2) {
                info->damage_scale = difficulty_hit_scale();
            } else {
                info->damage_scale = 1.0F;
            }
        }
    }
    if (unit->carrier != UNIT_NONE) {
        if (units[unit->carrier].family == UNIT_CHARACTER) {
            if (units[unit->carrier].kind == CHAR_RYU ||
                units[unit->carrier].kind == CHAR_E_RYU) {
                unsigned short item = unit->kind;
                info->damage_scale *= item_level_damage_scale(item);
                info->damage_scale *= player_items_scale_for(item);
            }
        }
        if (units[unit->carrier].family == UNIT_CHARACTER) {
            info->damage_scale *=
                item_share_scale(&units[unit->carrier], unit->kind);
        }
    }
    unit->move_subclass = entry.move_subclass;
    if (!entry.in_place) {
        if (unit->carrier != UNIT_NONE && entry.hangs) {
            state->owner_carries = 0;
            item_unit_rehang(index, 0);
            state->owner_carries = 1;
        } else if (state->owner_carries) {
            state->owner_carries = 0;
            unit->carrier = UNIT_NONE;
            unit->carrier_part = 0;
            matrix_copy_inline(&state->pose, &matrix_base);
            matrix_copy_inline(&state->carrier_matrix, &matrix_base);
        }
    }
    if (entry.returns) {
        state->return_move = unit->move;
    }
    state->script = 0;
    state->push_rule = ITEM_PUSHED_IF_LISTED;
}

void item_unit_take_back(void)
{
    if (item_unit_take_ready_carrier() == true) {
        ItemState *state = item_current_state;
        item_unit_request(item_current_index, state->return_move);
        if (state->effect_word == 1) {
            unit_item_effect_start(item_current_index, state->effect, 0,
                                   state->effect_value);
            item_current_state->effect_word = 0;
        }
        unit_item_effects_end(&units[item_current_index]);
    }
}

// an item can return after its first step, when the receiving unit starts a
// motion. in a listed owner move the owner becomes its carrier. otherwise the
// carrier must be a character on the same side unless any_side is set
bool item_unit_take_ready_carrier(void)
{
    Unit *unit = item_current_unit;
    unsigned short *move = item_owner_moves_inline(unit->kind);
    if (move) {
        const unsigned short first = *move;
        unsigned short value = first ? first : 0;
        while (value) {
            if (unit->move == value) {
                if (!item_states[unit->record].steps) {
                    return false;
                }
                const unsigned char &owner = item_current_state->owner;
                if (units[owner].motion_mark != MOTION_MARK_STARTED) {
                    // @hack redundant: unnecessary compiler barrier
                    _ReadWriteBarrier();
                    return false;
                }
                unit->carrier = owner;
                return true;
            }
            value = *++move;
        }
    }
    unsigned char carrier = unit->carrier;
    if (carrier != UNIT_NONE && units[carrier].family == UNIT_CHARACTER &&
        item_states[unit->record].steps &&
        (item_current_info->side ==
             character_infos[units[carrier].record].side ||
         item_current_state->any_side) &&
        units[carrier].motion_mark == MOTION_MARK_STARTED) {
        return true;
    }
    return false;
}

#define ARW11_SETTLE_MOVE 1

// a return or move request ends the motion. in_place moves start immediately
// and keep it playing. flails and nunchaku also flip and offset their second
// part along local z
void item_unit_update_motion(void)
{
    Unit *unit = item_current_unit;
    ItemState *state = item_current_state;
    if (unit->motion_state == UNIT_MOTION_ENDED &&
        state->phase == ITEM_PHASE_PLACED && state->move_requested &&
        unit->kind == ITEM_ARW11 && state->next_move == ARW11_SETTLE_MOVE) {
        state->phase = ITEM_PHASE_SETTLING;
    }
    if (unit->motion_state == UNIT_MOTION_PLAYING) {
        if (state->move_requested) {
            unsigned char category = item_category(unit->kind);
            ItemMove *moves = item_category_moves_inline(category);
            if (moves[state->next_move].in_place) {
                item_unit_take_request();
                item_unit_enter_new_move();
            } else {
                unit->motion_state = UNIT_MOTION_ENDED;
                state->phase = ITEM_PHASE_SETTLING;
            }
        } else if (state->move_steps && item_unit_take_ready_carrier()) {
            unit->motion_state = UNIT_MOTION_ENDED;
            state->phase = ITEM_PHASE_SETTLING;
        }
    }
    unsigned short item = unit->kind;
    if (item == ITEM_NCHAK || item == ITEM_MCHAK || item == ITEM_FLAIL ||
        item == ITEM_E_NCHAK || item == ITEM_E_FLAIL || item == ITEM_E_FLAIL2) {
        matrix_push(&unit->matrices[UNIT_OWN_MATRICES + 1]);
        matrix_translate_xyz(0.0F, 0.0F, 0.05F);
        matrix_rotate_x_radians(HALF_TURN_RADIANS);
        matrix_copy_inline(&unit->matrices[UNIT_OWN_MATRICES + 1],
                           &matrix_current);
        unit->points[1].x = matrix_current._41;
        unit->points[1].y = matrix_current._42;
        unit->points[1].z = matrix_current._43;
        matrix_pop(1);
    }
}

// run the script while motion plays. on settling, default to the return move
// and use the first part's pose if the next move releases the item
void item_unit_step_phase(void)
{
    Unit *unit = item_current_unit;
    if (unit->motion_state == UNIT_MOTION_PLAYING) {
        item_unit_step_script();
        item_unit_run_effects();
        item_current_state->steps++;
        item_current_state->move_steps++;
        return;
    }
    ItemState *state = item_current_state;
    if (state->phase == ITEM_PHASE_PLACED) {
        state->phase = ITEM_PHASE_SETTLING;
        item_unit_step_script();
    } else if (state->phase == ITEM_PHASE_SETTLING) {
        state->phase = ITEM_PHASE_RUNNING;
        if (!state->move_requested) {
            state->move_requested = 1;
            state->next_move = state->return_move;
        }
        ItemMove entry;
        // @bug uninitialized: with no moves in the category, ITEM_MOVE_GONE
        // leaves entry unset before the read of entry.hangs
        item_move_get(&entry, state->category, state->next_move);
        if (!entry.hangs) {
            matrix_stack_push();
            float *position = unit->position;
            matrix_load_at(&unit->matrices[0], position);
            matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                           &matrix_current);
            matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
            position[0] = matrix_current._41;
            position[1] = matrix_current._42;
            position[2] = matrix_current._43;
            matrix_pop(1);
        }
        for (int i = 0; i < state->part_count; i++) {
            matrix_copy_inline(&unit->matrices[UNIT_OWN_MATRICES + i],
                               &matrix_base);
        }
    }
}

void item_unit_run_effects(void)
{
    ItemCategoryEffect *effect =
        item_category_effects(item_current_state->category);
    if (effect) {
        for (; effect->conditions_offset; effect++) {
            if (item_conditions_hold(item_effect_conditions(effect))) {
                item_unit_effect_request(effect->request, effect->target,
                                         effect->on);
            }
        }
    }
}

// all conditions must pass
bool item_conditions_hold(const ItemCondition *condition)
{
    bool result = true;
    for (; condition->kind; condition++) {
        switch (condition->kind) {
        case ITEM_IF_MOVE:
            result &= condition->value == item_current_unit->move;
            break;
        case ITEM_IF_MOVE_START:
            result &= condition->value == item_current_unit->move &&
                      item_current_state->move_steps == 0;
            break;
        case ITEM_IF_OWNER_KIND:
            // @bug memory: an owner of UNIT_NONE reads past the units
#ifdef NGB_ARM64
            if (item_current_state->owner == UNIT_NONE) {
                result &= condition->value == unit_none_kind();
                break;
            }
#endif
            result &= condition->value == units[item_current_state->owner].kind;
            break;
        case ITEM_IF_MOVE_STEP:
            result &= condition->value == item_current_state->move_steps;
            break;
        case ITEM_IF_MOVE_PERIOD:
            if (condition->value) {
                result &=
                    item_current_state->move_steps % condition->value == 0;
            }
            break;
        case ITEM_IF_KIND:
            result &= condition->value == item_current_unit->kind;
            break;
        default:
            return false;
        }
    }
    return result;
}

// move numbers are local to each item. for EFFECT_MARUB, move 2 selects a beam
// on ITEM_MA_TNDER and a ball on other items
#define SWAT_FLIGHT_MOVE 1
#define TNDER_BEAM_Y_MOVE 2
#define TNDER_BEAM_X_MOVE 8
#define MARUB_BALL_MOVE 2
#define MARUB_BURST_MOVE 4
#define ITEM_HIT_CARRIER_MOVE 8
#define SOHEI_MAGIC_BURST_MOVE 4

// ITEM_GB_MAG runs this script with argument zero in the upper half
#define GB_MAG_SCRIPT 0x8020

// run the effect on the item, its carrier or its owner. the current item
// supplies the parameters in all three cases. EFFECT_DEFLECT requires a
// character as the target
//
// @bug memory: UNIT_NONE indexes past units for a missing carrier or owner
void item_unit_effect_request(unsigned char id, unsigned char target,
                              unsigned char on)
{
    Unit *current = item_current_unit;
    ItemState *state = item_current_state;
    Unit *unit;
    void *value;
    void *unset;
    int number;
    short pair[2];
    switch (target) {
    case ITEM_EFFECT_ON_UNIT:
        unit = current;
        break;
    case ITEM_EFFECT_ON_CARRIER:
        unit = &units[current->carrier];
        break;
    case ITEM_EFFECT_ON_OWNER:
        unit = &units[state->owner];
        break;
    default:
        unit = current;
        break;
    }
    switch (id) {
    case EFFECT_ITEM_ARCS:
        number = 900; // the effect reads no data
        value = &number;
        break;
    case EFFECT_VELOCITY_ALIGNED:
        value = &units[state->owner];
        break;
    case EFFECT_YOKU_BEAM:
        value = &state->next_point;
        break;
    case EFFECT_MARUB:
        if (current->kind == ITEM_MA_TNDER) {
            if (current->move == TNDER_BEAM_Y_MOVE) {
                number = EFFECT_MARUB_BEAM_Y;
                value = &number;
            } else if (current->move == TNDER_BEAM_X_MOVE) {
                number = EFFECT_MARUB_BEAM_X;
                value = &number;
            } else {
                value = 0;
            }
        } else {
            if (current->move == MARUB_BALL_MOVE) {
                number = EFFECT_MARUB_BALL;
                value = &number;
            } else if (current->move == MARUB_BURST_MOVE) {
                number = EFFECT_MARUB_BALL_BURST;
                value = &number;
            } else {
                value = 0;
            }
        }
        break;
    case EFFECT_FIRE_NINPO:
    case EFFECT_KAEN_VARIANT:
        number = 3;
        if (current->kind == ITEM_KAEN_1 || current->kind == ITEM_E_KAEN_1) {
            number = 1;
        } else if (current->kind == ITEM_KAEN_2 ||
                   current->kind == ITEM_E_KAEN_2) {
            number = 2;
        }
        value = &number;
        break;
    case EFFECT_HYOGA:
        number = 3;
        if (current->kind == ITEM_HYOGA_1) {
            number = 1;
        } else if (current->kind == ITEM_HYOGA_2) {
            number = 2;
        }
        value = &number;
        break;
    case EFFECT_SPARK:
        number = 3;
        if (current->kind == ITEM_SPARK_1) {
            number = 1;
        } else if (current->kind == ITEM_SPARK_2) {
            number = 2;
        }
        value = &number;
        break;
    case EFFECT_ITEM_HIT:
        if (current->move == ITEM_HIT_CARRIER_MOVE) {
            value = &units[current->carrier];
        } else {
            value = 0;
        }
        break;
    case EFFECT_SOHEI_MAGIC:
        pair[1] = 1;
        pair[0] = EFFECT_SOHEI_MAGIC_BURST;
        if (current->move != SOHEI_MAGIC_BURST_MOVE) {
            pair[0] = EFFECT_SOHEI_MAGIC_FADING;
        }
        value = pair;
        break;
    case EFFECT_SWAT:
        number = current->move != SWAT_FLIGHT_MOVE ? EFFECT_SWAT_FLASH
                                                   : EFFECT_SWAT_FLIGHT;
        value = &number;
        break;
    case EFFECT_ARMY:
    case EFFECT_SUMAU:
        number = 0; // EFFECT_ARMY_GRENADE or EFFECT_SUMAU_FIRE
        value = &number;
        break;
    case EFFECT_DEFLECT:
        if (state->target_kind != ITEM_TARGET_CHARACTER ||
            units[state->target_index].family != UNIT_CHARACTER) {
            return;
        }
        value = &units[state->target_index];
        break;
    case EFFECT_ACTOR_START:
        if (current->kind != ITEM_GB_MAG) {
            value = 0;
            break;
        }
        number = GB_MAG_SCRIPT;
    case EFFECT_SYURI_TRAIL:
        // effect 0x1e reads no data, so its number is left unset
        value = &number;
        break;
    case EFFECT_WHITE_FLASH:
        // @bug uninitialized: copy an unset pointer. the flash ignores it
        value = unset;
        break;
    default:
        value = 0;
        break;
    }
    effect_request(id, unit, value, on);
}

// measure displacement during the script. velocity starts at zero
void item_unit_step_script(void)
{
    Vector before;
    before.x = item_current_unit->position[0];
    before.y = item_current_unit->position[1];
    before.z = item_current_unit->position[2];
    if (item_file_script(item_current_unit->file, item_current_unit->move)) {
        item_script_run();
    }
    // if the script selects another item, before still belongs to the
    // original item
    if (item_current_state->steps) {
        item_current_unit->velocity[0] =
            item_current_unit->position[0] - before.x;
        item_current_unit->velocity[1] =
            item_current_unit->position[1] - before.y;
        item_current_unit->velocity[2] =
            item_current_unit->position[2] - before.z;
    } else {
        item_current_unit->velocity[0] = 0.0F;
        item_current_unit->velocity[1] = 0.0F;
        item_current_unit->velocity[2] = 0.0F;
        item_current_unit->velocity_w = 1.0F;
    }
}

// save the pose and contact points. charge only on a move change. a
// player-owned stocked item never costs points, even at zero stock
//
// @bug memory: charging points with owner UNIT_NONE indexes past units
void item_unit_end_step(void)
{
    item_state_pose_keep(item_current_unit, item_current_state);
    // @hack redundant: matrix_load_at replaces the base matrix
    matrix_load_base();
    matrix_load_at(&item_current_unit->matrices[0],
                   item_current_unit->position);
    Unit *unit = item_current_unit;
    for (int i = 0; item_current_state->part_count > i; i++) {
        matrix_stack_push();
        matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES + i],
                       &matrix_current);
        Vector *point = &unit->points[i];
        point->x = matrix_current._41;
        point->y = matrix_current._42;
        point->z = matrix_current._43;
        matrix_stack_pop();
    }
    if (!item_spend_disabled) {
        Unit *current = item_current_unit;
        ItemState *state = item_current_state;
        unsigned short move = current->move;
        if (current->move_before != move &&
            item_category_moves_inline(state->category)[move].spends) {
            unsigned short item = current->kind;
            if (item_uses_stock(item) && state->owner == 0) {
                if (inventory_count(item)) {
                    inventory_add(item, -1);
                }
            } else if (item_cost(item)) {
                unit_item_spend(item, &units[state->owner]);
            }
        }
    }
    item_state_take_character_move(item_current_state,
                                   item_current_unit->carrier);
    item_current_state->steps++;
    item_current_state->move_steps++;
}

void item_units_reset(void)
{
    item_current_index = UNITS;
    item_current_record = ITEM_RECORDS;
    item_current_unit = 0;
    item_current_info = 0;
    item_current_state = 0;
    for (int i = 0; i < CHARACTERS; i++) {
        character_hand_empty(&character_hands[i]);
    }
    for (int i = 0; i < ITEM_RECORDS; i++) {
        item_state_reset(&item_states[i]);
    }
    memset(player_item_timers, 0, sizeof(player_item_timers));
    inventory_pending.item = ITEM_NONE;
    inventory_pending.amount = 0;
    player_drain_fraction = 0.0F;
    int added = 0;
    DataFile *data = DATA_FILE;
    if (data && data->family_rows_added[ROWS_ADDED_ITEMS]) {
        added =
            *(int *)((char *)data + data->family_rows_added[ROWS_ADDED_ITEMS]);
    }
    item_count = added + ITEM_KINDS;
}

void item_state_reset(ItemState *state)
{
    state->in_use = 0;
    state->category = 0;
    state->owner = UNITS;
    state->steps = 0;
    state->move_steps = 0;
    state->owner_carries = 0;
    state->next_move = 0;
    state->return_move = 0;
    state->move_requested = 0;
    matrix_copy_inline(&state->carrier_matrix, &matrix_base);
    matrix_copy_inline(&state->pose, &matrix_base);
    item_state_reset_parts(state);
    state->any_side = 0;
    state->effect_word = 0;
    state->effect = 0;
    state->effect_value = 0;
    state->phase = ITEM_PHASE_RUNNING;
    state->hang_kept = 0;
    state->script = 0;
    state->hit_count = 0;
    state->bounces = 0;
    state->hang_position[0] = 0.0F;
    state->hang_position[1] = 0.0F;
    state->hang_position[2] = 0.0F;
    state->hang_degrees[0] = 0.0F;
    state->hang_degrees[1] = 0.0F;
    state->hang_degrees[2] = 0.0F;
    for (int i = 0; i < ITEM_HITS; i++) {
        state->hits[i] = UNITS;
    }
    state->push_rule = ITEM_PUSHED_IF_LISTED;
    state->character_move = MOVE_NONE;
}

void item_state_reset_parts(ItemState *state)
{
    state->part_count = 0;
    for (int i = 0; i < UNIT_PARTS; i++) {
        ItemPartPose *part = &state->parts[i];
        part->position.x = 0.0F;
        part->position.y = 0.0F;
        part->position.z = 0.0F;
        part->position.w = 1.0F;
        matrix_copy_inline(&part->matrix, &matrix_base);
    }
}

void item_unit_remove(Unit *unit)
{
    unit_effects_and_routines_end(unit);
    item_state_reset(&item_states[unit->record]);
    item_info_clear(&item_infos[unit->record]);
    unit_ties_release(unit);
    Model *model = unit->model;
    if (model) {
        model_release(model);
        unit->model = 0;
    }
    model = unit->second_model;
    if (model) {
        model_release(model);
        unit->second_model = 0;
    }
    unit_reset(unit);
}

// damage overrides by difficulty. saved games stop at difficulty 4
#define CV_MAG_DAMAGE_2 292
#define CV_MAG_DAMAGE_3_4 267
#define CV_MAG_DAMAGE_PAST_4 250
#define SPARK_DAMAGE_2_UP 334

#ifdef NGB_ARM64
// the low byte of matrix_base's address on the xbox (config/symbols.txt)
#define MATRIX_BASE_LOW_BYTE 0x40

unsigned char unit_none_record(void)
{
    // the xbox has the low byte of this pointer there. trails only ever store
    // matrix_base in it
    return trails[15].samples[11].draws[2].matrix ? MATRIX_BASE_LOW_BYTE : 0;
}

// the count units[UNIT_NONE] selects on the xbox. hand 64 lies in
// mark_list_ages there, and its count is the low byte of a run
static unsigned char unit_none_hand_brought(void)
{
    unsigned char record = unit_none_record();
    return record < CHARACTERS ? character_hands[record].brought
                               : (unsigned char)(size_t)mark_list_ages[26]->run;
}
#endif

unsigned char item_unit_make(ItemPlacement *placement)
{
    unsigned char slot;
    // evict the largest step counts first. playing motions can count twice
    unsigned int steps[ITEM_RECORDS];
    unsigned char indices[ITEM_RECORDS];
    if (placement->carrier == 0) {
        int out = 0;
        if (placement->item == character_infos[units[0].record].slot_items[0]) {
            for (int i = 0; i < UNITS; i++) {
                if (units[i].family == UNIT_ITEM &&
                    placement->item == units[i].kind && units[i].carrier == 0) {
                    out = 1;
                }
            }
            if (out) {
                return UNITS;
            }
        }
    }
    // @bug memory: an item with no entry is read through null
    Item *item = item_for_one_exit(placement->item);
    if (item->count_kind == 1 || item->count_kind == 3) {
        for (int i = 0; i < ITEM_RECORDS; i++) {
            steps[i] = 0;
        }
        // @hack redundant: the loop fills each index the sort needs
        memset(indices, 0x20, sizeof(indices));
        char count = 0;
        for (unsigned char i = 0; i < UNITS; i++) {
            if (units[i].family == UNIT_ITEM &&
                item_for_one_exit(units[i].kind)->count_kind) {
                indices[count] = i;
                steps[count] = item_states[units[i].record].steps;
                count++;
                if (count >= ITEM_RECORDS) {
                    break;
                }
            }
        }
        if (count >= ITEM_COUNTED_UNITS) {
            // @bug memory: the sort starts at steps[count]. with every record
            // in use, swapping that element writes past both arrays. removal
            // can then read a unit index out of bounds
            for (slot = 0; count > slot; slot++) {
                unsigned int most = steps[slot];
                for (char j = count; slot < j; j--) {
                    if (most < steps[j]) {
                        unsigned char index = indices[j];
                        most = steps[j];
                        indices[j] = indices[slot];
                        steps[j] = steps[slot];
                        indices[slot] = index;
                        steps[slot] = most;
                    }
                }
            }
            char excess = count - (ITEM_COUNTED_UNITS - 1);
            for (unsigned char n = 0; excess > n; n++) {
                item_unit_remove(&units[indices[n]]);
            }
        }
    }
    for (slot = 0; slot < UNITS; slot++) {
        if (units[slot].family == UNIT_NO_FAMILY) {
            break;
        }
    }
    unsigned char record;
    for (record = 0; record < ITEM_RECORDS; record++) {
        if (!item_infos[record].in_use) {
            break;
        }
    }
    if (slot >= UNITS || record >= ITEM_RECORDS) {
        for (int i = 0; i < ITEM_RECORDS; i++) {
            steps[i] = 0;
        }
        memset(indices, UNITS, sizeof(indices));
        char count = 0;
        for (unsigned char i = 0; i < UNITS; i++) {
            if (units[i].family == UNIT_ITEM &&
                item_for_one_exit(units[i].kind)->count_kind) {
                indices[count] = i;
                steps[count] = item_states[units[i].record].steps;
                count++;
                if (count >= ITEM_RECORDS) {
                    break;
                }
            }
        }
        if (!count) {
            return UNITS;
        }
        count--;
        unsigned int oldest = steps[count];
        unsigned char index = indices[count];
        for (char n = 0; n < count; n++) {
            if (oldest < steps[n]) {
                index = indices[n];
                oldest = steps[n];
            }
        }
        record = units[index].record;
        item_unit_remove(&units[index]);
        slot = index;
    }
    if (slot >= UNITS || record >= ITEM_RECORDS) {
        return UNITS;
    }
    Unit *unit = &units[slot];
    ItemInfo *info = &item_infos[record];
    ItemState *state = &item_states[record];
    unit_reset(unit);
    unsigned char number = placement->unit;
    if (number == UNIT_NUMBER_FREE) {
        number = item_unit_free_number(placement->item);
    }
    unit->number = number;
    unit->fresh = 1;
    unit->family = UNIT_ITEM;
    unit->kind = placement->item;
    unit->move = placement->move;
    unit->record = record;
    unit->position[0] = placement->position_floats[0];
    unit->position[1] = placement->position_floats[1];
    unit->position[2] = placement->position_floats[2];
    matrix_copy(&unit->matrices[0], &placement->matrix);
    unit->velocity[0] = 0.0F;
    unit->velocity[1] = 0.0F;
    unit->velocity[2] = 0.0F;
    unit->velocity_w = 1.0F;
    unit->move_subclass = ITEM_SUBCLASS_NO_STRIKE;
    unit->carrier = placement->carrier;
    if (placement->stage != STAGE_ID_NONE && placement->room != ROOM_NONE) {
        unit->stage = placement->stage;
        unit->room = placement->room;
    }
    item_info_clear(info);
    info->in_use = 1;
    info->side = placement->side;
    info->info_byte = placement->info_byte;
    ItemFile *file = item_file(placement->item);
    ItemParameters *parameters = 0;
    Item *placed = item_and_parameters(placement->item, file, &parameters);
    if (parameters) {
        if (placed->flags & ITEM_DAMAGE_BY_MOVE) {
            ItemWordPair *words = item_move_words(placement->item);
            if (words) {
                info->damage = words[placement->move].first;
            }
        } else {
            info->damage = parameters->damage;
            unsigned char difficulty = saved_game.difficulty;
            if (placement->item == ITEM_CV_MAG && difficulty != 0 &&
                difficulty != 1) {
                if (difficulty == 2) {
                    info->damage = CV_MAG_DAMAGE_2;
                } else if (difficulty == 3 || difficulty == 4) {
                    info->damage = CV_MAG_DAMAGE_3_4;
                } else {
                    info->damage = CV_MAG_DAMAGE_PAST_4;
                }
            }
            if ((placement->item == ITEM_SPARK_00 ||
                 placement->item == ITEM_SPARK_01) &&
                difficulty != 0 && difficulty != 1) {
                info->damage = SPARK_DAMAGE_2_UP;
            }
        }
    }
    item_state_reset(state);
    state->in_use = 1;
    state->category = item_category(unit->kind);
    state->owner = placement->owner;
    state->first_owner = state->owner;
    state->owner_carries = state->owner != UNIT_NONE;
    unit_bind(&units[slot]);
    item_unit_enter_move(slot, 1);
    item_state_take_character_move(state, state->owner);
    int *children = unit_setup(slot);
    if (children) {
        unit_children_make(slot, unit, children);
    }
    // @bug memory: an absent owner reads units[UNIT_NONE] to select a hand
#ifdef NGB_ARM64
    state->serial =
        (state->owner == UNIT_NONE
             ? unit_none_hand_brought()
             : character_hands[units[state->owner].record].brought) -
        1;
#else
    state->serial = character_hands[units[state->owner].record].brought - 1;
#endif
    return slot;
}

// the byte range starting at UNIT_FREE_NUMBER_FIRST exceeds the unit count
#define FREE_NUMBERS (0x100 - UNIT_FREE_NUMBER_FIRST)
unsigned char item_unit_free_number(unsigned short item)
{
    unsigned char used[FREE_NUMBERS];
    memset(used, 0, sizeof(used));
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (item == unit->kind && unit->family == UNIT_ITEM &&
            unit->number >= UNIT_FREE_NUMBER_FIRST) {
            used[unit->number - UNIT_FREE_NUMBER_FIRST] = 1;
        }
    }
    int n;
    for (n = 0; n < FREE_NUMBERS; n++) {
        if (!used[n]) {
            break;
        }
    }
    return n + UNIT_FREE_NUMBER_FIRST;
}
