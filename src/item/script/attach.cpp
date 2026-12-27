// attach to the nearest target in contact
#include <algorithm>
#include <math.h>
#include "character/blow.h"
#include "character/info.h"
#include "character/query.h"
#include "character/state.h"
#include "collision/mesh.h"
#include "contact/contact.h"
#include "item/aim.h"
#include "item/current.h"
#include "item/info.h"
#include "item/rule.h"
#include "item/script/contact.h"
#include "item/script/hang.h"
#include "item/script/script.h"
#include "item/state.h"
#include "item/table.h"
#include "item/unit.h"
#include "math/vector.h"
#include "object/command.h"
#include "object/object.h"
#include "object/state.h"
#include "system/compiler.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// choose a part on the other unit and aim at it. try the strike's part,
// then the nearest active part with a shape, then part 0
void item_aim_at_part(int other, const Vector *point, Vector *out);

// these moves belong to different item tables. the number in each name
// refers to the character's answer
enum AttachmentMove {
    PART_ATTACH_ANSWER_1 = 0x1d,
    PART_ATTACH_ANSWER_2 = 0x1e,
    PART_ATTACH_ANSWER_7 = 0x20,
    ARROW_ATTACH_ANSWER_1 = 0xd,
    ARROW_ATTACH_ANSWER_2 = 0xe,
    ARROW_ATTACH_ANSWER_7 = 0xf,
    SINGLE_ATTACH_MOVE = 0xa
};

// these shuriken moves share a response when a character rejects the hit
#define SYURI_REACTS_TO_NOT_STRUCK(move)                                       \
    ((move) == 0x15 || (move) == 0x18 || (move) == 0xf || (move) == 0x10)
#define SYURI_NOT_STRUCK_MOVE 0x1c

static inline int object_overrides_arrow_move(int index)
{
    Unit *unit = &units[index];
    int answer = 0;
    if (unit->family == UNIT_OBJECT && object_states[unit->record].rules) {
        object_rules_answer(RULE_ARROW_ATTACH_OVERRIDE, &answer,
                            object_states[unit->record].rules, unit);
    }
    return answer;
}

// characters with an attachment answer compete in a separate search
#define ANSWERED_SEARCH ITEM_TARGET_KINDS
#define SEARCHES (ITEM_TARGET_KINDS + 1)
// back up by a fraction of the last step. if stationary, try the step before
#define DRAW_BACK 0.02F
#define DRAW_BACK_ARW10 30.0F // multiplier for ITEM_ARW10

int item_command_attach_nearest(ItemAttachNearestCommand **at)
{
    ItemAttachNearestCommand *command = *at;
    if (!item_current_state->move_requested) {
        Unit *unit = item_current_unit;
        // keys[k] is k once search k holds a target, and -1 before
        int keys[SEARCHES];
        std::fill(keys, keys + SEARCHES, -1);
        float distances[SEARCHES];
        Vector points[SEARCHES];
        unsigned char answering = UNITS;
        unsigned char target = UNITS;
        unsigned char touched = UNITS;
        unsigned char item_unit = UNITS;
        // @hack redundant: the surfaces' first value, which nothing reads
        unsigned char unit_point_surface = ITEM_SURFACES;
        unsigned char stage_point_surface = ITEM_SURFACES;
        // @hack redundant: the distances' fill, which nothing reads
        std::fill(distances, distances + SEARCHES, ITEM_SEARCH_FAR);
        int stage_point = -1;
        int unit_point;
        int not_struck = 0;
        unsigned short answered_with;
        int i;
        float distance;
        Vector candidate;
        if (command->stage_point_move != ITEM_ATTACH_OFF) {
            for (i = 0; i < CONTACT_POINTS; i++) {
                if (unit->contacts[0].points[i].used == 1 &&
                    item_may_meet_surface(
                        unit->kind, SURFACE_MESH_KIND_OF(
                                        unit->contacts[0].points[i].surface)) &&
                    unit->contacts[0].points[i].other == CONTACT_STAGE) {
                    if (keys[ITEM_TARGET_STAGE_POINT] !=
                        ITEM_TARGET_STAGE_POINT) {
                        keys[ITEM_TARGET_STAGE_POINT] = ITEM_TARGET_STAGE_POINT;
                        points[ITEM_TARGET_STAGE_POINT] =
                            unit->contacts[0].points[i].point;
                        Vector between;
                        between.x = points[ITEM_TARGET_STAGE_POINT].x -
                                    unit->positions[2].x;
                        between.y = points[ITEM_TARGET_STAGE_POINT].y -
                                    unit->positions[2].y;
                        between.z = points[ITEM_TARGET_STAGE_POINT].z -
                                    unit->positions[2].z;
                        distances[ITEM_TARGET_STAGE_POINT] =
                            sqrt(vector_dot_inline(&between, &between));
                        stage_point_surface = SURFACE_MESH_KIND_OF(
                            unit->contacts[0].points[i].surface);
                        stage_point = i;
                    } else {
                        candidate = unit->contacts[0].points[i].point;
                        Vector between;
                        between.x = candidate.x - unit->positions[2].x;
                        between.y = candidate.y - unit->positions[2].y;
                        between.z = candidate.z - unit->positions[2].z;
                        distance = sqrt(vector_dot_inline(&between, &between));
                        if (distances[ITEM_TARGET_STAGE_POINT] > distance) {
                            distances[ITEM_TARGET_STAGE_POINT] = distance;
                            points[ITEM_TARGET_STAGE_POINT] = candidate;
                            stage_point = i;
                        }
                        // @bug logic: the last surface wins even when an
                        // earlier point was closer
                        stage_point_surface = SURFACE_MESH_KIND_OF(
                            unit->contacts[0].points[i].surface);
                    }
                }
            }
        }
        if (command->unit_point_move != ITEM_ATTACH_OFF) {
            unit_point = -1;
            for (i = 0; i < CONTACT_POINTS; i++) {
                if (unit->contacts[0].points[i].used == 1 &&
                    item_may_meet_surface(
                        unit->kind, SURFACE_MESH_KIND_OF(
                                        unit->contacts[0].points[i].surface)) &&
                    unit->contacts[0].points[i].other != CONTACT_STAGE) {
                    if (item_current_state->category == ITEM_CATEGORY_ARW &&
                        (object_hit_mode(unit->contacts[0].points[i].other) ==
                             TRANSITION_HIT_STRIKE ||
                         object_features_have_debris_without_clear(
                             unit->contacts[0].points[i].other))) {
                        continue;
                    }
                    if (keys[ITEM_TARGET_UNIT_POINT] !=
                        ITEM_TARGET_UNIT_POINT) {
                        keys[ITEM_TARGET_UNIT_POINT] = ITEM_TARGET_UNIT_POINT;
                        points[ITEM_TARGET_UNIT_POINT] =
                            unit->contacts[0].points[i].point;
                        Vector between;
                        between.x = points[ITEM_TARGET_UNIT_POINT].x -
                                    unit->positions[2].x;
                        between.y = points[ITEM_TARGET_UNIT_POINT].y -
                                    unit->positions[2].y;
                        between.z = points[ITEM_TARGET_UNIT_POINT].z -
                                    unit->positions[2].z;
                        distances[ITEM_TARGET_UNIT_POINT] =
                            sqrt(vector_dot_inline(&between, &between));
                        touched = unit->contacts[0].points[i].other;
                        unit_point_surface = SURFACE_MESH_KIND_OF(
                            unit->contacts[0].points[i].surface);
                        unit_point = i;
                    } else {
                        candidate = unit->contacts[0].points[i].point;
                        Vector between;
                        between.x = candidate.x - unit->positions[2].x;
                        between.y = candidate.y - unit->positions[2].y;
                        between.z = candidate.z - unit->positions[2].z;
                        distance = sqrt(vector_dot_inline(&between, &between));
                        if (distances[ITEM_TARGET_UNIT_POINT] > distance) {
                            distances[ITEM_TARGET_UNIT_POINT] = distance;
                            points[ITEM_TARGET_UNIT_POINT] = candidate;
                            touched = unit->contacts[0].points[i].other;
                        }
                        // @bug logic: every point overwrites the saved surface
                        // and index. target_surface and
                        // item_state_take_nearest_part use the last point even
                        // if the item attached to another unit
                        unit_point_surface = SURFACE_MESH_KIND_OF(
                            unit->contacts[0].points[i].surface);
                        unit_point = i;
                    }
                }
            }
        }
        if (command->character_move != ITEM_ATTACH_OFF) {
            for (i = 0; i < CONTACT_PAIRS; i++) {
                ContactPair *pair = &unit->contacts[0].pairs[i];
                if (pair->used != 1 ||
                    units[pair->other].family != UNIT_CHARACTER ||
                    item_current_info->side ==
                        character_infos[units[pair->other].record].side) {
                    continue;
                }
                if (command->characters == ITEM_ATTACH_SKIP_NOT_STRUCK) {
                    Unit *other = &units[pair->other];
                    if (character_states[other->record].blow.attacker !=
                            item_current_index &&
                        unit_item_answer(other, unit) ==
                            ITEM_ANSWER_NOT_STRUCK) {
                        continue;
                    }
                }
                int answer = item_target_answer(pair->other);
                if (answer == ITEM_ANSWER_NOT_STRUCK) {
                    if (command->characters != ITEM_ATTACH_ANSWERED_ONLY) {
                        not_struck = 1;
                    }
                } else if (answer == 4) {
                    // unreachable. item_target_answer never returns 4
                    not_struck = 1;
                    // @hack redundant: not_struck is already 1
                    if (command->characters != ITEM_ATTACH_ANSWERED_ONLY) {
                        not_struck = 1;
                    }
                } else if (ITEM_ANSWER_ALLOWS_ATTACH(answer)) {
                    if (item_nearest_offer(&points[ANSWERED_SEARCH],
                                           &distances[ANSWERED_SEARCH],
                                           &keys[ANSWERED_SEARCH], pair->other,
                                           ANSWERED_SEARCH)) {
                        answering = pair->other;
                        answered_with = answer;
                    }
                } else if (command->characters != ITEM_ATTACH_ANSWERED_ONLY) {
                    if (item_nearest_offer(&points[ITEM_TARGET_CHARACTER],
                                           &distances[ITEM_TARGET_CHARACTER],
                                           &keys[ITEM_TARGET_CHARACTER],
                                           pair->other,
                                           ITEM_TARGET_CHARACTER)) {
                        target = pair->other;
                    }
                }
            }
        }
        if (command->item_move != ITEM_ATTACH_OFF) {
            for (i = 0; i < CONTACT_PAIRS; i++) {
                ContactPair *pair = &unit->contacts[0].pairs[i];
                if (pair->used == 1 && units[pair->other].family == UNIT_ITEM &&
                    item_current_info->side !=
                        item_infos[units[pair->other].record].side &&
                    item_units_may_pair(item_current_index, pair->other) &&
                    item_nearest_offer(&points[ITEM_TARGET_ITEM],
                                       &distances[ITEM_TARGET_ITEM],
                                       &keys[ITEM_TARGET_ITEM], pair->other,
                                       ITEM_TARGET_ITEM)) {
                    item_unit = pair->other;
                }
            }
        }
        if (keys[ITEM_TARGET_CHARACTER] == ITEM_TARGET_CHARACTER &&
            keys[ITEM_TARGET_ITEM] == ITEM_TARGET_ITEM &&
            item_states[units[item_unit].record].category ==
                ITEM_CATEGORY_PAIRING &&
            target == units[item_unit].carrier) {
            keys[ITEM_TARGET_CHARACTER] = -1;
        }
        float least = ITEM_SEARCH_FAR;
        int nearest = -1;
        i = 0;
        do {
            if (i == keys[i] && least > distances[i]) {
                least = distances[i];
                nearest = i;
            }
            i++;
        } while (i < ITEM_TARGET_KINDS);
        unsigned short moves[ITEM_TARGET_KINDS];
        moves[ITEM_TARGET_STAGE_POINT] = command->stage_point_move;
        moves[ITEM_TARGET_CHARACTER] = command->character_move;
        moves[ITEM_TARGET_UNIT_POINT] = command->unit_point_move;
        moves[ITEM_TARGET_ITEM] = command->item_move;
        // @bug memory: without an ordinary target, nearest stays -1. this reads
        // moves[-1] and, if a character answered, distances[-1]
        unsigned short move = moves[nearest];
        if (nearest == ITEM_TARGET_UNIT_POINT) {
            target = touched;
        }
        if (nearest == ITEM_TARGET_UNIT_POINT &&
            item_current_state->category == ITEM_CATEGORY_ARW &&
            object_overrides_arrow_move(touched) == 1) {
            move = ARROW_ATTACH_ANSWER_7;
        } else if (nearest == ITEM_TARGET_ITEM) {
            target = item_unit;
        }
        if (answering != UNITS &&
            (distances[nearest] >= distances[ANSWERED_SEARCH] ||
             nearest == -1)) {
            points[ITEM_TARGET_CHARACTER] = unit->positions[0];
            target = answering;
            nearest = ITEM_TARGET_CHARACTER;
            if (item_current_state->category == ITEM_CATEGORY_PART_ATTACH) {
                if (answered_with == ITEM_ANSWER_ATTACH_1) {
                    move = PART_ATTACH_ANSWER_1;
                } else {
                    move = answered_with == ITEM_ANSWER_ATTACH_7
                               ? PART_ATTACH_ANSWER_7
                               : PART_ATTACH_ANSWER_2;
                }
            }
            // ARW03 uses the first move for both answers 1 and 7
            if (item_current_state->category == ITEM_CATEGORY_ARW) {
                if (answered_with == ITEM_ANSWER_ATTACH_1) {
                    move = ARROW_ATTACH_ANSWER_1;
                    // @hack redundant: repeat the same move for ARW03
                    if (unit->kind == ITEM_ARW03 ||
                        unit->kind == ITEM_E_ARW03) {
                        move = ARROW_ATTACH_ANSWER_1;
                    }
                } else if (answered_with == ITEM_ANSWER_ATTACH_7) {
                    move = ARROW_ATTACH_ANSWER_7;
                    if (unit->kind == ITEM_ARW03 ||
                        unit->kind == ITEM_E_ARW03) {
                        move = ARROW_ATTACH_ANSWER_1;
                    }
                } else {
                    move = ARROW_ATTACH_ANSWER_2;
                }
            }
            if (item_current_state->category == ITEM_CATEGORY_SINGLE_ATTACH) {
                move = SINGLE_ATTACH_MOVE;
            }
        }
        if (nearest != -1) {
            int hung = 0;
            if (nearest != ITEM_TARGET_STAGE_POINT && move != ITEM_MOVE_GONE) {
                Vector hang_point;
                unsigned char category = item_current_state->category;
                if ((category == ITEM_CATEGORY_ARW ||
                     category == ITEM_CATEGORY_PART_ATTACH) &&
                    nearest == ITEM_TARGET_CHARACTER) {
                    item_aim_at_part(target, &unit->positions[1], &hang_point);
                } else if (nearest == ITEM_TARGET_UNIT_POINT) {
                    float x = (unit->position[0] - unit->position_before[0]) *
                              DRAW_BACK;
                    float y = (unit->position[1] - unit->position_before[1]) *
                              DRAW_BACK;
                    float z = (unit->position[2] - unit->position_before[2]) *
                              DRAW_BACK;
                    if (0.0F == x && 0.0F == y && 0.0F == z) {
                        x = (unit->position_before[0] - unit->positions[2].x) *
                            DRAW_BACK;
                        y = (unit->position_before[1] - unit->positions[2].y) *
                            DRAW_BACK;
                        z = (unit->position_before[2] - unit->positions[2].z) *
                            DRAW_BACK;
                    }
                    if (unit->kind == ITEM_ARW10) {
                        x *= DRAW_BACK_ARW10;
                        y *= DRAW_BACK_ARW10;
                        z *= DRAW_BACK_ARW10;
                    }
                    points[ITEM_TARGET_UNIT_POINT].x -= x;
                    points[ITEM_TARGET_UNIT_POINT].y -= y;
                    points[ITEM_TARGET_UNIT_POINT].z -= z;
                    hang_point = points[ITEM_TARGET_UNIT_POINT];
                    if ((category == ITEM_CATEGORY_ARW &&
                         unit->kind != ITEM_ARW10) ||
                        item_current_state->category ==
                            ITEM_CATEGORY_PART_ATTACH) {
                        item_state_take_nearest_part(unit_point, &hang_point,
                                                     target);
                    }
                } else {
                    hang_point = unit->positions[1];
                }
                hung = item_unit_attach(target, item_current_index, move,
                                        &hang_point.x);
            }
            if (!hung) {
                float x, y, z;
                if (nearest == ITEM_TARGET_CHARACTER ||
                    nearest == ITEM_TARGET_ITEM) {
                    float half_x =
                        (unit->position[0] - unit->position_before[0]) * 0.5F;
                    float half_z =
                        (unit->position[2] - unit->position_before[2]) * 0.5F;
                    float half_y =
                        (unit->position[1] - unit->position_before[1]) * 0.5F;
                    x = half_x;
                    y = half_y;
                    z = half_z;
                    if (0.0F == x && 0.0F == y && 0.0F == z) {
                        // @bug logic: for a last step of no length, the point
                        // below becomes the sum of two positions
                        Vector position = unit->positions[0];
                        x = position.x;
                        z = position.z;
                        y = position.y;
                    }
                    Vector *point = &points[nearest];
                    point->x = unit->position_before[0] + x;
                    point->y = unit->position_before[1] + y;
                    point->z = unit->position_before[2] + z;
                }
                // @bug logic: failed attachment to a unit point already pulled
                // it back once. this applies the pull a second time
                x = (unit->position[0] - unit->position_before[0]) * DRAW_BACK;
                y = (unit->position[1] - unit->position_before[1]) * DRAW_BACK;
                z = (unit->position[2] - unit->position_before[2]) * DRAW_BACK;
                if (0.0F == x && 0.0F == y && 0.0F == z) {
                    x = (unit->position_before[0] - unit->positions[2].x) *
                        DRAW_BACK;
                    y = (unit->position_before[1] - unit->positions[2].y) *
                        DRAW_BACK;
                    z = (unit->position_before[2] - unit->positions[2].z) *
                        DRAW_BACK;
                }
                if (unit->kind == ITEM_ARW10) {
                    x *= DRAW_BACK_ARW10;
                    y *= DRAW_BACK_ARW10;
                    z *= DRAW_BACK_ARW10;
                }
                Vector *point = &points[nearest];
                point->x -= x;
                // @hack redundant: the coordinate updates are independent
                _ReadWriteBarrier();
                point->y -= y;
                point->z -= z;
                unit->positions[0] = *point;
            }
            ItemState *state = &item_states[units[item_current_index].record];
            if (!state->move_requested) {
                if (move != ITEM_MOVE_GONE ||
                    units[item_current_index].carrier != 0 ||
                    units[item_current_index].kind !=
                        character_infos[units[0].record].slot_items[0]) {
                    state->move_requested = 1;
                    state->next_move = move;
                }
            }
            item_current_state->target_kind = nearest;
            if (nearest == ITEM_TARGET_STAGE_POINT) {
                item_current_state->target_surface = stage_point_surface;
                item_current_state->target_index = stage_point;
            } else if (nearest == ITEM_TARGET_UNIT_POINT) {
                item_current_state->target_surface = unit_point_surface;
                item_current_state->target_index = target;
            } else {
                item_current_state->target_surface = ITEM_TARGET_SURFACE_UNIT;
                item_current_state->target_index = target;
            }
        } else {
            if ((unit->kind == ITEM_SYURI || unit->kind == ITEM_E_SYURI) &&
                not_struck) {
                unsigned short in_move = unit->move;
                if (SYURI_REACTS_TO_NOT_STRUCK(in_move)) {
                    ItemState *state =
                        &item_states[units[item_current_index].record];
                    if (!state->move_requested) {
                        state->move_requested = 1;
                        state->next_move = SYURI_NOT_STRUCK_MOVE;
                    }
                }
            }
        }
    }
    *at = command + 1;
    return 1;
}

// fraction of the distance from item_aim_at_part's point toward the part
#define AIM_SHARE 0.8F

void item_aim_at_part(int other, const Vector *point, Vector *out)
{
    Unit *unit = &units[other];
    ContactStrike *slot = 0;
    for (int i = 0; i < CONTACT_STRIKES; i++) {
        if (unit->contacts[0].strikes[i].used &&
            item_current_index == unit->contacts[0].strikes[i].striker) {
            slot = &unit->contacts[0].strikes[i];
            break;
        }
    }
    // @bug logic: slot->striker_part belongs to the current item. slot->part
    // identifies the part on the other unit
    if (slot && slot->striker_part < UNIT_PARTS &&
        unit->part_used[slot->striker_part]) {
        item_current_state->hang_part = slot->striker_part;
        floats3_copy(&out->x, &slot->point.x);
    } else {
        float distances[UNIT_PARTS];
        int order[UNIT_PARTS];
        for (int i = 0; i < UNIT_PARTS; i++) {
            distances[i] = ITEM_PART_FAR;
            order[i] = i;
        }
        for (int i = 0; i < UNIT_PARTS; i++) {
            PartReach *reach = unit_part_shape(unit, i);
            if (unit->part_used[i] && reach) {
                distances[i] = vector_distance_inline(&unit->points[i], point);
            }
        }
        // exchange sort. the code reads only the nearest result, which is part
        // 0 if no part was measured
        for (int i = 0; i < UNIT_PARTS; i++) {
            int j = i + 1;
            if (j < UNIT_PARTS) {
                do {
                    if (distances[i] > distances[j]) {
                        float distance = distances[i];
                        int index = order[i];
                        distances[i] = distances[j];
                        order[i] = order[j];
                        distances[j] = distance;
                        order[j] = index;
                    }
                    j++;
                } while (j < UNIT_PARTS);
            }
        }
        int part = order[0];
        item_current_state->hang_part = part;
        out->x = (unit->points[part].x - point->x) * AIM_SHARE + point->x;
        out->y = (unit->points[part].y - point->y) * AIM_SHARE + point->y;
        out->z = (unit->points[part].z - point->z) * AIM_SHARE + point->z;
    }
    out->w = 1.0F;
    unit_part_aim_point(out, unit, item_current_state->hang_part);
}
