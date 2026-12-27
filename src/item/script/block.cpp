// command lengths come from the opcode table
#include <stdlib.h>
#include "character/info.h"
#include "character/query.h"
#include "collision/mesh.h"
#include "contact/contact.h"
#include "game/world.h"
#include "item/carried.h"
#include "item/current.h"
#include "item/rule.h"
#include "item/script/contact.h"
#include "item/script/flow.h"
#include "item/script/script.h"
#include "item/state.h"
#include "item/table.h"
#include "map/volume.h"
#include "math/vector.h"
#include "save/saved_game.h"
#include "unit/kinds.h"
#ifdef NGB_ARM64
#include "unit/none.h"
#endif
#include "unit/unit.h"

struct ItemCommandLength {
    unsigned short code;
    unsigned short length; // in bytes
};

// indexed by the command code also stored in each entry
ItemCommandLength item_command_lengths[ITEM_COMMANDS] = {
#include "item/script/block/item_command_lengths.inc"
};

void item_command_skip_block(unsigned short **at)
{
    unsigned short *script = *at;
    unsigned short mode = script[ITEM_COMMAND_VALUE];
    script += 2;
    switch (mode) {
    case ITEM_BLOCK_SKIP:
        for (;;) {
            unsigned short code = *script;
            if (item_command_lengths[code].code == ITEM_COMMAND_SKIP_BLOCK) {
                if (script[ITEM_COMMAND_VALUE] == ITEM_BLOCK_END) {
                    break;
                }
                script += 2;
            }
            // @bug memory: code >= ITEM_COMMANDS reads past the length table.
            // if the entry matches neither code nor ITEM_COMMAND_SKIP_BLOCK,
            // the loop never advances
            else if (code == item_command_lengths[code].code) {
                script = (unsigned short *)((char *)script +
                                            item_command_lengths[code].length);
            }
        }
        script += 2;
        break;
    }
    *at = script;
}

// maximum step length that ITEM_TEST_TOUCHING_STILL treats as stationary
#define STILL_DISTANCE 0.02F

#define BOW_TESTED_MOVE 0x10

void item_command_if(ItemIfCommand **at)
{
    ItemIfCommand *command = *at;
    unsigned short kind = command->kind;
    unsigned short mode = command->mode;
    unsigned short first = command->first;
    unsigned short second = command->second;
    unsigned short third = command->third;
    unsigned short *script = (unsigned short *)(command + 1);
    int failed = 1;
    // @hack redundant: unanswered and scan_pending clear only where
    // ITEM_TEST_TARGET_CHARACTER clears failed, so failed alone can
    // replace both
    int unanswered = failed;
    int scan_pending = 1;
    switch (kind) {
    case ITEM_TEST_ALWAYS:
        failed = 0;
        break;
    case ITEM_TEST_CARRIER: {
        unsigned char carrier = item_current_unit->carrier;
        if (carrier == UNIT_NONE) {
            break;
        }
        if (mode == ITEM_IF_TRUE) {
            if (first == units[carrier].family &&
                second == units[carrier].kind) {
                failed = 0;
            }
        } else if (first != units[carrier].family ||
                   second != units[carrier].kind) {
            failed = 0;
        }
        break;
    }
    case ITEM_TEST_CARRIER_CATEGORY: {
        unsigned char carrier = item_current_unit->carrier;
        if (carrier == UNIT_NONE) {
            break;
        }
        if (mode == ITEM_IF_TRUE) {
            if (units[carrier].family == UNIT_ITEM &&
                first == item_category(units[carrier].kind)) {
                failed = 0;
            }
        }
        // @bug logic: ITEM_IF_FALSE tests the category with ==, where != would
        // negate ITEM_IF_TRUE's test. it passes for an item unit of the
        // category, and fails for one of any other
        else if (units[carrier].family != UNIT_ITEM ||
                 first == item_category(units[carrier].kind)) {
            failed = 0;
        }
        break;
    }
    case ITEM_TEST_MOVE:
        if (mode == ITEM_IF_TRUE) {
            if (first == item_current_unit->move) {
                failed = 0;
            }
        } else if (first != item_current_unit->move) {
            failed = 0;
        }
        break;
    case ITEM_TEST_SERIAL:
        if (mode == ITEM_SERIAL_IS) {
            if (first == (unsigned char)item_current_state->serial) {
                failed = 0;
            }
        } else if (mode == ITEM_SERIAL_IS_NOT) {
            if (first != (unsigned char)item_current_state->serial) {
                failed = 0;
            }
        } else if (mode == ITEM_SERIAL_ODD) {
            if (item_current_state->serial & 1) {
                failed = 0;
            }
        } else if (!(item_current_state->serial & 1)) {
            failed = 0;
        }
        break;
    case ITEM_TEST_STEER_AIMED:
        if (mode == ITEM_IF_TRUE) {
            if (!(item_current_state->steer_ahead & 1)) {
                failed = 0;
            }
        } else if (item_current_state->steer_ahead & 1) {
            failed = 0;
        }
        break;
    case ITEM_TEST_TOUCHING:
    case ITEM_TEST_TOUCHING_STILL: {
        Unit *current = item_current_unit;
        int found = 0;
        for (int i = 0; i < CONTACT_POINTS; i++) {
            Unit *unit = item_current_unit;
            if (unit->contacts[0].points[i].used == 1 &&
                item_may_meet_surface(
                    unit->kind, SURFACE_MESH_KIND_OF(
                                    unit->contacts[0].points[i].surface)) &&
                unit->contacts[0].points[i].other == CONTACT_STAGE) {
                found = 1;
                break;
            }
        }
        if (!found) {
            for (int i = 0; i < CONTACT_POINTS; i++) {
                Unit *unit = item_current_unit;
                if (unit->contacts[0].points[i].used == 1 &&
                    item_may_meet_surface(
                        unit->kind, SURFACE_MESH_KIND_OF(
                                        unit->contacts[0].points[i].surface)) &&
                    unit->contacts[0].points[i].other != CONTACT_STAGE) {
                    found = 1;
                    break;
                }
            }
        }
        if (kind == ITEM_TEST_TOUCHING) {
            if (found) {
                if (mode == ITEM_IF_TRUE) {
                    failed = 0;
                }
            } else if (mode == ITEM_IF_FALSE) {
                failed = 0;
            }
        } else if (found &&
                   vector_distance(&current->positions[1],
                                   &current->positions[2]) <= STILL_DISTANCE) {
            failed = 0;
        }
        break;
    }
    case ITEM_TEST_NEAREST_CHARACTER:
    case ITEM_TEST_TARGET_CHARACTER: {
        unsigned short wanted[ITEM_TARGET_KINDS];
        int nearest;
        wanted[ITEM_TARGET_CHARACTER] = second;
        wanted[ITEM_TARGET_UNIT_POINT] = wanted[ITEM_TARGET_STAGE_POINT] =
            first;
        wanted[ITEM_TARGET_ITEM] = third;
        if (item_target_nearest(wanted, &nearest) == ITEM_TARGET_CHARACTER) {
            if (mode == ITEM_IF_TRUE) {
                if (kind == ITEM_TEST_NEAREST_CHARACTER) {
                    failed = 0;
                } else {
                    ItemState *state = item_current_state;
                    if (!state->hit_count) {
                        int answer = item_target_answer(nearest);
                        if (ITEM_ANSWER_ALLOWS_ATTACH(answer)) {
                            scan_pending = unanswered = 0;
                            state->target_kind = ITEM_TARGET_CHARACTER;
                            state->target_index = nearest;
                        }
                        failed = unanswered;
                    }
                }
            }
        } else if (mode == ITEM_IF_FALSE) {
            failed = 0;
        }
        break;
    }
    case ITEM_TEST_HITS:
        if (first <= item_current_state->hit_count) {
            if (mode == ITEM_IF_TRUE) {
                failed = 0;
            }
        } else if (mode == ITEM_IF_FALSE) {
            failed = 0;
        }
        break;
    case ITEM_TEST_MOVE_SUBCLASS:
        if (item_current_unit->move_subclass != ITEM_SUBCLASS_NO_STRIKE) {
            if (mode == ITEM_IF_TRUE) {
                failed = 0;
            }
        } else if (mode == ITEM_IF_FALSE) {
            failed = 0;
        }
        break;
    case ITEM_TEST_CARRIER_IN_HOLD: {
        unsigned char carrier = item_current_unit->carrier;
        if (carrier != UNIT_NONE && units[carrier].family == UNIT_CHARACTER) {
            // @hack redundant: compares unit_in_hold's answer with 1, then
            // tests for a value unit_in_hold never gives. one test of the
            // answer covers both
            int in_hold = unit_in_hold(carrier);
            if (in_hold == 1) {
                if (mode == ITEM_IF_TRUE) {
                    failed = 0;
                }
                break;
            }
            if (in_hold != 0) {
                break;
            }
        }
        if (mode == ITEM_IF_FALSE) {
            failed = 0;
        }
        break;
    }
    case ITEM_TEST_RANDOM_STEP:
        if (first == 0) {
            first = 1;
        }
        if (item_current_state->move_steps % first == 0 && (rand() & 1)) {
            failed = 0;
        }
        break;
    case ITEM_TEST_OWNER_CARRIES:
        // @bug memory: a first owner of UNIT_NONE reads past the units. the
        // xbox finds record 0 there, the player's, until a sixteenth trail runs
#ifdef NGB_ARM64
        if (character_item_slot(
                first, &units[item_current_state->first_owner == UNIT_NONE
                                  ? 0
                                  : item_current_state->first_owner]) != -1) {
#else
        if (character_item_slot(
                first, &units[item_current_state->first_owner]) != -1) {
#endif
            if (mode == ITEM_IF_TRUE) {
                failed = 0;
            } else {
                // @hack redundant: failed set to 1, which it holds
                failed = 1;
            }
        } else if (mode == ITEM_IF_FALSE) {
            failed = 0;
        }
        break;
    case ITEM_TEST_RANDOM:
        if (mode == ITEM_IF_TRUE) {
            if (first == item_current_state->random) {
                failed = 0;
            }
        } else if (mode == ITEM_IF_FALSE) {
            if (first != item_current_state->random) {
                failed = 0;
            }
        }
        break;
    case ITEM_TEST_DIFFICULTY:
        if (mode == ITEM_IF_TRUE) {
            if (first == saved_game.difficulty) {
                failed = 0;
            }
        } else if (mode == ITEM_IF_FALSE) {
            if (first != saved_game.difficulty) {
                failed = 0;
            }
        }
        break;
    case ITEM_TEST_PLAYER_NEAR:
    case ITEM_TEST_BOUNCED_PLAYER_NEAR: {
        if (kind == ITEM_TEST_BOUNCED_PLAYER_NEAR &&
            !item_current_state->bounces) {
            break;
        }
        float distance = vector_distance(&units[0].positions[0],
                                         &item_current_unit->positions[0]);
        float reach = (short)second * 0.01F;
        if (mode == ITEM_IF_TRUE) {
            if (distance <= reach) {
                failed = 0;
            }
        } else if (mode == ITEM_IF_FALSE) {
            if (distance > reach) {
                failed = 0;
            }
        }
        break;
    }
    case ITEM_TEST_IN_VOLUME: {
        unsigned char kind_at = volume_kind(item_current_unit->position);
        if (mode == ITEM_IF_TRUE) {
            if (kind_at == VOLUME_WATER || kind_at == VOLUME_SPLASH) {
                failed = 0;
            }
        } else if (kind_at != VOLUME_WATER && kind_at != VOLUME_SPLASH) {
            failed = 0;
        }
        break;
    }
    case ITEM_TEST_STRUCK_BY_ITEM:
    case ITEM_TEST_STRUCK_BY_CATEGORY: {
        Unit *unit = item_current_unit;
        int found = 0;
        for (int i = 0; i < CONTACT_STRIKES; i++) {
            if (!unit->contacts[0].strikes[i].used) {
                continue;
            }
            unsigned char striker = unit->contacts[0].strikes[i].striker;
            unsigned short striker_kind = units[striker].kind;
            unsigned char category = item_category(striker_kind);
            if (units[striker].family != UNIT_ITEM) {
                continue;
            }
            // @hack redundant: the else branch retests kind for
            // ITEM_TEST_STRUCK_BY_CATEGORY, the only value it can have there. a
            // bare else covers it
            if (kind == ITEM_TEST_STRUCK_BY_ITEM) {
                if (first == striker_kind) {
                    found = 1;
                }
            } else if (kind == ITEM_TEST_STRUCK_BY_CATEGORY) {
                if (first == category) {
                    found = 1;
                }
            }
        }
        if (mode == ITEM_IF_TRUE) {
            if (found) {
                failed = 0;
            }
        } else if (mode == ITEM_IF_FALSE) {
            if (!found) {
                failed = 0;
            }
        }
        break;
    }
    case ITEM_TEST_MOVE_TWO_MODES:
        if (mode == ITEM_IF_TRUE) {
            if (first == item_current_unit->move) {
                failed = 0;
            }
        } else if (mode == ITEM_IF_FALSE) {
            if (first != item_current_unit->move) {
                failed = 0;
            }
        }
        break;
    case ITEM_TEST_DRY_AND_TARGET_NOT_HYUDO: {
        unsigned char kind_at = volume_kind(item_current_unit->position);
        // @bug logic: without a target_kind check, stage targets use a contact
        // point index to look up a unit
        if (units[item_current_state->target_index].family == UNIT_CHARACTER) {
            unsigned short target_unit_kind =
                units[item_current_state->target_index].kind;
            if (target_unit_kind == CHAR_HYUDO ||
                target_unit_kind == CHAR_HYU_R ||
                target_unit_kind == CHAR_HYU_L) {
                break;
            }
        }
        if (kind_at != VOLUME_WATER && kind_at != VOLUME_SPLASH) {
            failed = 0;
        }
        break;
    }
    case ITEM_TEST_OWNER_BOW_IN_MOVE_10: {
        unsigned char owner = item_current_state->first_owner;
        int tested = 0;
        if (owner < UNITS) {
            unsigned char record = units[owner].record;
            for (int i = 0; i < CHARACTER_SLOTS; i++) {
                if (item_category(character_infos[record].slot_items[i]) !=
                    ITEM_CATEGORY_BOW) {
                    continue;
                }
                int found = 0;
                for (int n = 0; n < UNITS; n++) {
                    Unit *each = &units[n];
                    if (each->family == UNIT_ITEM &&
                        item_category(each->kind) == ITEM_CATEGORY_BOW &&
                        each->number ==
                            character_infos[record].slot_numbers[i] &&
                        each->move == BOW_TESTED_MOVE) {
                        found = 1;
                    }
                }
                if (found) {
                    if (mode == ITEM_IF_TRUE) {
                        failed = 0;
                    } else {
                        // @hack redundant: failed set to 1, which it holds
                        failed = 1;
                    }
                } else if (mode == ITEM_IF_FALSE) {
                    failed = 0;
                }
                tested = 1;
                break;
            }
        }
        if (!tested && mode == ITEM_IF_FALSE) {
            failed = 0;
        }
        break;
    }
    case ITEM_TEST_PLAYER_PARRIES: {
        unsigned short wanted[ITEM_TARGET_KINDS];
        int nearest;
        wanted[ITEM_TARGET_CHARACTER] = wanted[ITEM_TARGET_UNIT_POINT] =
            wanted[ITEM_TARGET_STAGE_POINT] = 1;
        wanted[ITEM_TARGET_ITEM] = 0;
        int nearest_kind = item_target_nearest(wanted, &nearest);
        int player_parries = player_move_is_tallied_parry();
        // @bug memory: a carrier of UNIT_NONE reads past the units. a shot
        // that has left its carrier can be parried only because the xbox
        // finds 0 there, which is CHAR_RYU
#ifdef NGB_ARM64
        unsigned char carrier = item_current_unit->carrier;
        unsigned short carrier_kind =
            carrier == UNIT_NONE ? unit_none_kind() : units[carrier].kind;
#endif
        if (mode == ITEM_IF_TRUE) {
            if (nearest_kind == ITEM_TARGET_CHARACTER &&
#ifdef NGB_ARM64
                carrier_kind == CHAR_RYU &&
#else
                units[item_current_unit->carrier].kind == CHAR_RYU &&
#endif
                player_parries) {
                failed = 0;
            }
        } else if (nearest_kind != ITEM_TARGET_CHARACTER ||
#ifdef NGB_ARM64
                   carrier_kind != CHAR_RYU ||
#else
                   units[item_current_unit->carrier].kind != CHAR_RYU ||
#endif
                   !player_parries) {
            failed = 0;
        }
        break;
    }
    case ITEM_TEST_DIFFICULTY_AT_LEAST:
        if (mode == ITEM_IF_TRUE) {
            if (first <= saved_game.difficulty) {
                failed = 0;
            }
        } else if (mode == ITEM_IF_FALSE) {
            if (first > saved_game.difficulty) {
                failed = 0;
            }
        }
        break;
    }
    if (failed) {
        // @hack redundant: two __assume statements of what holds
        __assume(scan_pending);
        int scanning = scan_pending;
        __assume(failed);
        while (scanning) {
            unsigned short code = *script;
            if (item_command_lengths[code].code == ITEM_COMMAND_IF) {
                ItemIfCommand *next = (ItemIfCommand *)script;
                if (next->kind == ITEM_TEST_ALWAYS) {
                    scanning = next->kind;
                    script = (unsigned short *)(next + 1);
                } else {
                    script = (unsigned short *)(next + 1);
                }
            }
            // @bug memory: a code of ITEM_COMMANDS or more is looked up past
            // the table, and the skip may never end, as in
            // item_command_skip_block
            else if (code == item_command_lengths[code].code) {
                script = (unsigned short *)((char *)script +
                                            item_command_lengths[code].length);
            }
        }
    }
    *at = (ItemIfCommand *)script;
}
