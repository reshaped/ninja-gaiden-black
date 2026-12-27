#include <algorithm>
#include <math.h>
#include "character/actions.h"
#include "character/info.h"
#include "character/move.h"
#include "collision/mesh.h"
#include "contact/contact.h"
#include "item/current.h"
#include "item/info.h"
#include "item/rule.h"
#include "item/script/script.h"
#include "item/state.h"
#include "item/table.h"
#include "math/vector.h"
#include "unit/unit.h"

int item_target_nearest(const unsigned short *wanted, int *out)
{
    unsigned char character = UNITS;
    unsigned char touched = UNITS;
    unsigned char item_unit = UNITS;
    int nearest = -1;
    // keys[k] is k once kind k has a target
    int keys[ITEM_TARGET_KINDS];
    std::fill(keys, keys + ITEM_TARGET_KINDS, -1);
    float distances[ITEM_TARGET_KINDS];
    // @hack redundant: a fill nothing reads
    std::fill(distances, distances + ITEM_TARGET_KINDS, ITEM_SEARCH_FAR);
    Vector points[ITEM_TARGET_KINDS];
    Unit *unit = item_current_unit;
    float distance;
    Vector candidate;
    if (wanted[ITEM_TARGET_STAGE_POINT]) {
        for (int i = 0; i < CONTACT_POINTS; i++) {
            if (unit->contacts[0].points[i].used == 1 &&
                item_may_meet_surface(
                    unit->kind, SURFACE_MESH_KIND_OF(
                                    unit->contacts[0].points[i].surface)) &&
                unit->contacts[0].points[i].other == CONTACT_STAGE) {
                if (keys[ITEM_TARGET_STAGE_POINT] != ITEM_TARGET_STAGE_POINT) {
                    keys[ITEM_TARGET_STAGE_POINT] = ITEM_TARGET_STAGE_POINT;
                    points[ITEM_TARGET_STAGE_POINT] =
                        unit->contacts[0].points[i].point;
                    Vector between;
                    vector_subtract(&between, &points[ITEM_TARGET_STAGE_POINT],
                                    &unit->positions[2]);
                    distances[ITEM_TARGET_STAGE_POINT] =
                        sqrt(vector_dot_inline(&between, &between));
                } else {
                    candidate = unit->contacts[0].points[i].point;
                    Vector between;
                    vector_subtract(&between, &candidate, &unit->positions[2]);
                    distance = sqrt(vector_dot_inline(&between, &between));
                    if (distance < distances[ITEM_TARGET_STAGE_POINT]) {
                        distances[ITEM_TARGET_STAGE_POINT] = distance;
                        points[ITEM_TARGET_STAGE_POINT] = candidate;
                    }
                }
            }
        }
    }
    if (wanted[ITEM_TARGET_UNIT_POINT]) {
        for (int i = 0; i < CONTACT_POINTS; i++) {
            if (unit->contacts[0].points[i].used == 1 &&
                item_may_meet_surface(
                    unit->kind, SURFACE_MESH_KIND_OF(
                                    unit->contacts[0].points[i].surface)) &&
                unit->contacts[0].points[i].other != CONTACT_STAGE) {
                if (keys[ITEM_TARGET_UNIT_POINT] != ITEM_TARGET_UNIT_POINT) {
                    keys[ITEM_TARGET_UNIT_POINT] = ITEM_TARGET_UNIT_POINT;
                    points[ITEM_TARGET_UNIT_POINT] =
                        unit->contacts[0].points[i].point;
                    Vector between;
                    vector_subtract(&between, &points[ITEM_TARGET_UNIT_POINT],
                                    &unit->positions[2]);
                    distances[ITEM_TARGET_UNIT_POINT] =
                        sqrt(vector_dot_inline(&between, &between));
                    touched = unit->contacts[0].points[i].other;
                } else {
                    candidate = unit->contacts[0].points[i].point;
                    Vector between;
                    vector_subtract(&between, &candidate, &unit->positions[2]);
                    distance = sqrt(vector_dot_inline(&between, &between));
                    if (distance < distances[ITEM_TARGET_UNIT_POINT]) {
                        distances[ITEM_TARGET_UNIT_POINT] = distance;
                        points[ITEM_TARGET_UNIT_POINT] = candidate;
                        touched = unit->contacts[0].points[i].other;
                    }
                }
            }
        }
    }
    if (wanted[ITEM_TARGET_CHARACTER]) {
        for (int i = 0; i < CONTACT_PAIRS; i++) {
            ContactPair *pair = &unit->contacts[0].pairs[i];
            if (pair->used == 1 &&
                units[pair->other].family == UNIT_CHARACTER &&
                item_current_info->side !=
                    character_infos[units[pair->other].record].side &&
                item_nearest_offer(&points[ITEM_TARGET_CHARACTER],
                                   &distances[ITEM_TARGET_CHARACTER],
                                   &keys[ITEM_TARGET_CHARACTER], pair->other,
                                   ITEM_TARGET_CHARACTER)) {
                character = pair->other;
            }
        }
    }
    if (wanted[ITEM_TARGET_ITEM]) {
        for (int i = 0; i < CONTACT_PAIRS; i++) {
            ContactPair *pair = &unit->contacts[0].pairs[i];
            if (pair->used == 1 && units[pair->other].family == UNIT_ITEM &&
                item_current_info->side !=
                    item_infos[units[pair->other].record].side &&
                item_units_may_pair(item_current_index, pair->other) &&
                item_nearest_offer(
                    &points[ITEM_TARGET_ITEM], &distances[ITEM_TARGET_ITEM],
                    &keys[ITEM_TARGET_ITEM], pair->other, ITEM_TARGET_ITEM)) {
                item_unit = pair->other;
            }
        }
    }
    if (keys[ITEM_TARGET_CHARACTER] == ITEM_TARGET_CHARACTER &&
        keys[ITEM_TARGET_ITEM] == ITEM_TARGET_ITEM &&
        item_states[units[item_unit].record].category ==
            ITEM_CATEGORY_PAIRING &&
        character == units[item_unit].carrier) {
        keys[ITEM_TARGET_CHARACTER] = -1;
    }
    float least = ITEM_SEARCH_FAR;
    int i = 0;
    do {
        if (i == keys[i] && distances[i] < least) {
            least = distances[i];
            nearest = i;
        }
        i++;
    } while (i < ITEM_TARGET_KINDS);
    if (nearest == ITEM_TARGET_UNIT_POINT) {
        character = touched;
    } else if (nearest == ITEM_TARGET_ITEM) {
        character = item_unit;
    }
    *out = character;
    return nearest;
}

int player_move_is_tallied_parry(void)
{
    int result = 0;
    Move *move = unit_move(&units[0], units[0].move);
    if (move && ACTION_IS_TALLIED_PARRY(move->action)) {
        result = 1;
    }
    return result;
}
