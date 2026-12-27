// a member number counts a group's living members from 0, in unit index order.
// only the first GROUP_MEMBERS have one

#include <math.h>
#include "ai/decision.h"
#include "ai/group.h"
#include "ai/members.h"
#include "ai/route.h"
#include "character/decision_block.h"
#include "character/hand.h"
#include "character/state.h"
#include "item/table.h"
#include "math/angle.h"
#include "math/random.h"
#include "math/vector.h"
#include "unit/unit.h"

#define FORMATION_NONE GROUP_MEMBERS

// assigned point per member, or FORMATION_NONE
unsigned char formation_member_point[GROUP_MEMBERS];

Vector formation_facing_points[GROUP_MEMBERS];

int formation_member_count;

// squared distance to the player, in group_member_indices order
float rank_distances_squared[GROUP_MEMBERS];

// indexed by point, then member
float formation_point_distances[GROUP_MEMBERS][GROUP_MEMBERS];

// nearest unassigned member per point, or FORMATION_NONE
unsigned char formation_point_nearest[GROUP_MEMBERS];

Vector formation_points[GROUP_MEMBERS];

// world coordinates
Vector formation_points_placed[GROUP_MEMBERS];

// indices into group_member_indices in rank order
unsigned char rank_order[GROUP_MEMBERS];

// set once the distance for a point and member is known
unsigned char formation_point_reachable[GROUP_MEMBERS][GROUP_MEMBERS];

Vector formation_member_positions[GROUP_MEMBERS];

int formation_point_count;

int formation_facing_count;

// 1 for an unassigned point
unsigned char formation_point_open[GROUP_MEMBERS];

unsigned short group_member_indices[GROUP_MEMBERS];

int group_formation_copy(Vector *to, Group *group, int max);
int group_facing_copy(Vector *to, Group *group, int max);

static inline int group_member_indices_find(int id)
{
    return group_members_find(group_member_indices, 0, id, GROUP_MEMBERS, 0);
}

// DECISION_CODE_TARGET makes the points relative to the player. other codes use
// world coordinates. the group must be active or origin is uninitialized
// @hack link: force inlining in group_formation_assign instead of relying on
// plain inline
static __forceinline void formation_points_place(int id, int count)
{
    Vector origin;
    Group *group = group_for_id(id);
    if (group && group->state) {
        if (group->formation_code == DECISION_CODE_TARGET) {
            vector_copy3(&origin, &units[0].positions[0]);
        } else {
            vector_set_xyz(&origin, 0.0F, 0.0F, 0.0F);
        }
    }
    // @hack spelling: write count > i instead of i < count
    for (int i = 0; count > i; i++) {
        vector_add(&formation_points_placed[i], &formation_points[i], &origin);
    }
}

// write the route length only if a route exists
static inline int group_route_joins(int id, const float *from, const float *to,
                                    float *distance)
{
    Group *group = group_for_id(id);
    if (!group) {
        return 0;
    }
    if (!group->state) {
        return 0;
    }
    RouteQuery query = {group, from, to};
    // @hack redundant: request an unused waypoint instead of passing null
    unsigned char waypoint;
    return group_route_measure(&query, &waypoint, distance);
}

// @hack link: the inline wrapper changes code generation for group_members_find
static inline int formation_member_positions_find(int id)
{
    return group_members_find(0, formation_member_positions, id, GROUP_MEMBERS,
                              0);
}

// @hack link: the inline wrapper affects group_member_nth and
// group_test_members_pass
static inline int formation_member_nth(int id, int n)
{
    return group_member_nth(id, n);
}

void group_members_variable_set(int id, unsigned char value)
{
    group_members_variable_set_where(id, GROUP_PICK_ALL, value, 0,
                                     GROUP_FILTER_NONE);
}

void group_members_variable_set_where(int id, int pick, unsigned char value,
                                      int key, int filter)
{
    Group *group = group_for_id(id);
    if (!group || !group->state) {
        return;
    }
    int count = group_member_indices_find(id);
    if (!count) {
        return;
    }
    if (filter) {
        for (int i = 0; i < count; i++) {
            Unit *unit = &units[group_member_indices[i]];
            CharacterState *state = &character_states[unit->record];
            bool drop = false;
            switch (filter) {
            case GROUP_FILTER_GROUP_VARIABLE:
                if (key != state->decision.variables[DECISION_VARIABLE_GROUP]) {
                    drop = true;
                }
                break;
            case GROUP_FILTER_NOT_GROUP_VARIABLE:
                if (key == state->decision.variables[DECISION_VARIABLE_GROUP]) {
                    drop = true;
                }
                break;
            case GROUP_FILTER_KIND:
                if (key != unit->kind) {
                    drop = true;
                }
                break;
            case GROUP_FILTER_NOT_KIND:
                if (key == unit->kind) {
                    drop = true;
                }
                break;
            // @hack redundant: held is nonnegative in all four item tests
            case GROUP_FILTER_ITEM_CLASS: {
                int held = unit_slot_item_with_class(unit, key);
                if (!(held >= 0 && held < ITEM_NONE)) {
                    drop = true;
                }
                break;
            }
            case GROUP_FILTER_NOT_ITEM_CLASS: {
                int held = unit_slot_item_with_class(unit, key);
                if (held >= 0 && held < ITEM_NONE) {
                    drop = true;
                }
                break;
            }
            case GROUP_FILTER_ITEM_COMPONENT: {
                int held = unit_slot_item_with_component(unit, key);
                if (!(held >= 0 && held < ITEM_NONE)) {
                    drop = true;
                }
                break;
            }
            case GROUP_FILTER_NOT_ITEM_COMPONENT: {
                int held = unit_slot_item_with_component(unit, key);
                if (held >= 0 && held < ITEM_NONE) {
                    drop = true;
                }
                break;
            }
            }
            if (drop) {
                for (int j = i; j < count - 1; j++) {
                    group_member_indices[j] = group_member_indices[j + 1];
                }
                count--;
                i--;
            }
        }
    }
    if (!count) {
        return;
    }
    switch (pick) {
    case GROUP_PICK_ALL:
        for (int i = 0; i < count; i++) {
            decision_group_variable_set(group_member_indices[i], value);
        }
        break;
    case GROUP_PICK_RANDOM: {
        int picked = random_below(count);
        decision_group_variable_set(group_member_indices[picked], value);
        break;
    }
    case GROUP_PICK_NEAREST: {
        float least = 0.0F;
        int found = 0;
        int nearest = 0;
        for (int i = 0; i < count; i++) {
            Vector offset;
            vector_subtract(&offset,
                            &units[group_member_indices[i]].positions[0],
                            &units[0].positions[0]);
            float distance = vector_length_squared(&offset);
            if (!found || least > distance) {
                nearest = i;
                least = distance;
                found = 1;
            }
        }
        decision_group_variable_set(group_member_indices[nearest], value);
        break;
    }
    case GROUP_PICK_FARTHEST: {
        float most = 0.0F;
        int found = 0;
        int farthest = 0;
        for (int i = 0; i < count; i++) {
            Vector offset;
            vector_subtract(&offset,
                            &units[group_member_indices[i]].positions[0],
                            &units[0].positions[0]);
            float distance = vector_length_squared(&offset);
            if (!found || distance > most) {
                farthest = i;
                most = distance;
                found = 1;
            }
        }
        decision_group_variable_set(group_member_indices[farthest], value);
        break;
    }
    }
}

void group_members_rank(int rank, int id, int filter, int key)
{
    Group *group = group_for_id(id);
    if (!group || !group->state) {
        return;
    }
    int count = group_member_indices_find(id);
    if (!count) {
        return;
    }
    if (filter) {
        for (int i = 0; i < count; i++) {
            Unit *unit = &units[group_member_indices[i]];
            CharacterState *state = &character_states[unit->record];
            // @hack spelling: use a switch and flag instead of a comparison
            bool drop = false;
            switch (filter) {
            case GROUP_FILTER_GROUP_VARIABLE:
                if (key != state->decision.variables[DECISION_VARIABLE_GROUP]) {
                    drop = true;
                }
                break;
            }
            if (drop) {
                for (int j = i; j < count - 1; j++) {
                    group_member_indices[j] = group_member_indices[j + 1];
                }
                count--;
                i--;
            }
        }
    }
    if (!count) {
        return;
    }
    for (int i = 0; i < count; i++) {
        rank_order[i] = i;
    }
    switch (rank) {
    case GROUP_RANK_NEAREST:
        for (int i = 0; i < count; i++) {
            rank_distances_squared[i] = vector_distance_squared_inline(
                &units[group_member_indices[i]].positions[0],
                &units[0].positions[0]);
        }
        for (int i = 0; i < count - 1; i++) {
            // @hack spelling: both ranking modes use a guarded do loop in place
            // of a for loop
            int j = i + 1;
            if (j < count) {
                do {
                    unsigned char a = rank_order[i];
                    unsigned char b = rank_order[j];
                    if (rank_distances_squared[a] > rank_distances_squared[b]) {
                        rank_order[i] = b;
                        rank_order[j] = a;
                    }
                    j++;
                } while (j < count);
            }
        }
        break;
    case GROUP_RANK_FARTHEST:
        for (int i = 0; i < count; i++) {
            rank_distances_squared[i] = vector_distance_squared_inline(
                &units[group_member_indices[i]].positions[0],
                &units[0].positions[0]);
        }
        for (int i = 0; i < count - 1; i++) {
            int j = i + 1;
            if (j < count) {
                do {
                    unsigned char a = rank_order[i];
                    unsigned char b = rank_order[j];
                    if (rank_distances_squared[a] < rank_distances_squared[b]) {
                        rank_order[i] = b;
                        rank_order[j] = a;
                    }
                    j++;
                } while (j < count);
            }
        }
        break;
    }
    for (int i = 0; i < count; i++) {
        DecisionBlock *block =
            decision_block_of(group_member_indices[rank_order[i]]);
        if (block) {
            // @hack type: cast i to a byte instead of passing it directly
            block->variables[DECISION_VARIABLE_RANK] = (unsigned char)i;
        }
    }
}

void group_formation_assign(int id)
{
    Group *group = group_for_id(id);
    if (!group || !group->state) {
        return;
    }
    formation_point_count =
        group_formation_copy(formation_points, group, GROUP_MEMBERS);
    formation_facing_count =
        group_facing_copy(formation_facing_points, group, GROUP_MEMBERS);
    formation_member_count = formation_member_positions_find(id);
    formation_points_place(id, formation_point_count);
    if (formation_member_count < formation_point_count) {
        formation_point_count = formation_member_count;
    }
    if (!formation_point_count) {
        return;
    }
    // @hack spelling: put the count on the left of each loop test instead of
    // writing i < count
    for (int i = 0; formation_point_count > i; i++) {
        formation_point_open[i] = 1;
    }
    for (int j = 0; formation_member_count > j; j++) {
        formation_member_point[j] = FORMATION_NONE;
    }
    for (int i = 0; formation_point_count > i; i++) {
        Vector *point = &formation_points_placed[i];
        for (int j = 0; formation_member_count > j; j++) {
            // @hack spelling: copy measured instead of passing &distance
            float measured;
            formation_point_reachable[i][j] = group_route_joins(
                id, &formation_member_positions[j].x, &point->x, &measured);
            float distance;
            if (formation_point_reachable[i][j]) {
                distance = measured;
            } else {
                // @hack link: expanding vector_distance_inline here affects
                // group_formation_copy and group_facing_copy
                Vector apart;
                apart.x = point->x - formation_member_positions[j].x;
                apart.y = point->y - formation_member_positions[j].y;
                apart.z = point->z - formation_member_positions[j].z;
                distance = sqrt(vector_dot_inline(&apart, &apart));
                formation_point_reachable[i][j] = 1;
            }
            formation_point_distances[i][j] = distance;
        }
    }
    // first assign the point farthest from its nearest available member.
    // recalculate the nearest members after each assignment
    for (;;) {
        for (int i = 0; formation_point_count > i; i++) {
            unsigned char nearest = FORMATION_NONE;
            float least = 0.0F;
            if (formation_point_open[i]) {
                for (int j = 0; formation_member_count > j; j++) {
                    // @hack redundant: every measured pair is already marked
                    // reachable
                    if (formation_member_point[j] == FORMATION_NONE &&
                        formation_point_reachable[i][j]) {
                        if (nearest == FORMATION_NONE ||
                            least > formation_point_distances[i][j]) {
                            least = formation_point_distances[i][j];
                            nearest = j;
                        }
                    }
                }
                formation_point_nearest[i] = nearest;
            }
        }
        unsigned char farthest = FORMATION_NONE;
        float most = 0.0F;
        for (int i = 0; formation_point_count > i; i++) {
            if (formation_point_open[i] &&
                formation_point_nearest[i] != FORMATION_NONE) {
                if (farthest == FORMATION_NONE ||
                    formation_point_distances[i][formation_point_nearest[i]] >
                        most) {
                    most =
                        formation_point_distances[i]
                                                 [formation_point_nearest[i]];
                    farthest = i;
                }
            }
        }
        if (farthest == FORMATION_NONE) {
            break;
        }
        formation_member_point[formation_point_nearest[farthest]] = farthest;
        formation_point_open[farthest] = 0;
    }
    for (int j = 0; formation_member_count > j; j++) {
        if (formation_member_point[j] != FORMATION_NONE) {
            int index = formation_member_nth(id, j);
            decision_formation_reset(index, group->formation_code);
            decision_formation_set(
                index, &formation_points[formation_member_point[j]].x,
                group->formation_space);
            if (formation_facing_count > formation_member_point[j]) {
                decision_face_reset(index, group->facing_code);
                decision_face_set(
                    index,
                    &formation_facing_points[formation_member_point[j]].x);
            } else {
                decision_face_reset(index, DECISION_CODE_NONE);
            }
        }
    }
}

void group_formation_circle(int code, int id, float radius)
{
    Group *group = group_for_id(id);
    if (!group || !group->state) {
        return;
    }
    int count = group_member_count(id);
    if (!count) {
        return;
    }
    if (count > GROUP_MEMBERS) {
        count = GROUP_MEMBERS;
    }
    Vector *point = group->formation.points;
    Vector *facing = group->facing.points;
    for (int i = 0; i < count; i++) {
        point->y = 0.0F;
        point->w = 0.0F;
        angle_sin_cos_single(i * ANGLE_TURN / count, &point->x, &point->z);
        vector_scale(point, point, radius);
        point++;
        vector_set(facing, 0.0F, 0.0F, 0.0F, 0.0F);
        facing++;
    }
    vector_set(point, 0.0F, 0.0F, 0.0F, GROUP_POINTS_END_W);
    vector_set(facing, 0.0F, 0.0F, 0.0F, GROUP_POINTS_END_W);
    group->formation_code = code;
    group->formation_space = DECISION_SPACE_BASE;
    group->facing_code = code;
    group->facing_space = DECISION_SPACE_BASE;
    group->formation_points = group->formation.points;
    group->facing_points = group->facing.points;
}

// copy up to max formation points, xyz only. return the count
int group_formation_copy(Vector *to, Group *group, int max)
{
    int count = 0;
    Vector *point = group->formation_points;
    if (!point) {
        return 0;
    }
    // @hack spelling: count down max instead of testing count < max
    while (GROUP_POINTS_END_W != point->w && max > 0) {
        vector_copy3(to, point);
        count++;
        point++;
        max--;
        to++;
    }
    return count;
}

// same limit for facing points
int group_facing_copy(Vector *to, Group *group, int max)
{
    int count = 0;
    Vector *point = group->facing_points;
    if (!point) {
        return 0;
    }
    // @hack spelling: count down max instead of testing count < max
    while (GROUP_POINTS_END_W != point->w && max > 0) {
        vector_copy3(to, point);
        count++;
        point++;
        max--;
        to++;
    }
    return count;
}
