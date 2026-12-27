// the actions on the template (event/template.h), and those of event/actions.h
// that choose a kind's row, raise points_max, give drops and start a level

#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "ai/group.h"
#include "ai/members.h"
#include "character/info.h"
#include "character/move.h"
#include "character/state.h"
#include "character/vitals.h"
#include "effect/afterimage.h"
#include "event/actions.h"
#include "event/conditions.h"
#include "event/template.h"
#include "file/rows.h"
#include "game/difficulty.h"
#include "game/level.h"
#include "game/world.h"
#include "item/carried.h"
#include "item/drop.h"
#include "item/info.h"
#include "item/table.h"
#include "item/unit.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/room.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/vector.h"
#include "object/info.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "stage/stage.h"
#include "unit/create.h"
#include "unit/kinds.h"
#include "unit/remove.h"
#include "unit/saved.h"
#include "unit/unit.h"

// the 4-byte fields to an entry of each list (event/template.h)
#define POINT_FIELDS 4
#define POSE_FIELDS 7
#define ANGLES_FIELDS 3

// count unused entries. count and stride both measure 32-bit fields
static inline int list_free_count(int *list, int count, int stride)
{
    int free_count = 0;
    for (int i = 0; i < count; i += stride) {
        if (!*list++) {
            free_count++;
        }
        list += stride - 1;
    }
    return free_count;
}
// @hack link: use static __forceinline instead of static alone to keep the code
// for the three health actions and their caller event_actions_run in place
static __forceinline void template_health_total_update(void)
{
    template_info.health_total = 0;
    for (int i = 0; i < HEALTH_WORDS; i++) {
        if (template_info.health[i] != HEALTH_UNUSED) {
            template_info.health_total += template_info.health[i];
        }
    }
}
// release the held unit and clear the template
//
// @hack link: a static function here changes the generated code for
// trail_haze_queue
#define HELD_LET_GO(held, held_index)                                          \
    do {                                                                       \
        *(held_index) = 0;                                                     \
        *(held) = 0;                                                           \
        template_empty();                                                      \
    } while (0)
static void saved_unit_forget_move_and_place(unsigned char family,
                                             unsigned short kind,
                                             unsigned char number)
{
    saved_unit_forget(family, kind, number);
    saved_unit_place_forget(family, kind, number);
}
// @hack link: use static __forceinline instead of static alone to keep the code
// for all three callers in place
static __forceinline void template_turn_to_world(void)
{
    matrix_push_base();
    matrix_copy_rotation(matrix_current.m,
                         map_frames[map_frame_current].to_world.m);
    matrix_product(&matrix_current, &template_unit.matrices[0],
                   &matrix_current);
    matrix_current_get(&template_unit.matrices[0]);
    matrix_pop(1);
}

unsigned short room_stages[ROOMS];

unsigned char template_family_mask;

bool action_keep_if_move(unsigned char mode, Unit **held, unsigned short which,
                         unsigned short value, unsigned char *held_index)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    Unit *unit = *held;
    if (!unit) {
        return true;
    }
    switch (which) {
    case MOVE_TEST_CLASS:
        if (value == unit->move_class) {
            return true;
        }
        break;
    case MOVE_TEST_SUBCLASS:
        if (value == unit->move_subclass) {
            return true;
        }
        break;
    case MOVE_TEST_MOVE: {
        unsigned short move = value;
        if (unit->family == UNIT_CHARACTER) {
            move = unit_move_for_slot(unit, value);
        }
        if (move == unit->move) {
            return true;
        }
        break;
    }
    }
    HELD_LET_GO(held, held_index);
    return true;
}

bool action_keep_if_side(unsigned char side, unsigned char mode, Unit **held,
                         unsigned char *held_index)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    Unit *unit = *held;
    if (!unit) {
        return true;
    }
    if (unit->family == UNIT_CHARACTER) {
        if (side == character_infos[unit->record].side) {
            return true;
        }
    } else if (unit->family == UNIT_ITEM) {
        if (side == item_infos[unit->record].side) {
            return true;
        }
    }
    HELD_LET_GO(held, held_index);
    return true;
}

bool action_keep_if_hanging(unsigned char mode, Unit **held, bool hanging,
                            unsigned char *held_index)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (*held && hanging != ((*held)->carrier != UNIT_NONE)) {
        HELD_LET_GO(held, held_index);
    }
    return true;
}

bool action_keep_if_hanging_from(unsigned char mode, Unit **held,
                                 unsigned char family, unsigned short kind,
                                 unsigned char number,
                                 unsigned char *held_index)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    Unit *unit = *held;
    if (!unit) {
        return true;
    }
    unsigned char carrier = unit->carrier;
    if (carrier != UNIT_NONE) {
        Unit *from = &units[carrier];
        if (family == from->family && kind == from->kind &&
            number == from->number) {
            return true;
        }
    }
    HELD_LET_GO(held, held_index);
    return true;
}

bool action_template_side_set(unsigned char mode, unsigned char side)
{
    bool result = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    if (template_unit.family == UNIT_CHARACTER) {
        template_info.side = side;
        result = true;
    } else if (template_unit.family == UNIT_ITEM) {
        template_item_info.side = side;
        result = true;
    }
    return result;
}

bool action_template_place_at(unsigned char mode, float x, float y, float z)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family != UNIT_NO_FAMILY) {
        vector_set_xyz(&template_unit.positions[0], x, y, z);
        matrix_push(&map_frames[map_frame_current].to_world);
        matrix_current_transform_point_in_place(&template_unit.positions[0].x);
        matrix_pop(1);
    }
    return true;
}

bool action_template_place_at_listed(unsigned char mode, int offset, int index)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    const Vector *point = (const Vector *)(map_file_base() + offset) + index;
    vector_copy3(&template_unit.positions[0], point);
    matrix_push(&map_frames[map_frame_current].to_world);
    matrix_current_transform_point_in_place(&template_unit.positions[0].x);
    matrix_pop(1);
    return true;
}

bool action_template_place_by_unit(unsigned char family, unsigned char mode,
                                   unsigned short kind, unsigned char number,
                                   float x, float y, float z)
{
    bool result = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (family == unit->family && kind == unit->kind &&
            number == unit->number) {
            template_unit.positions[0].x = unit->position[0] + x;
            template_unit.positions[0].y = unit->position[1] + y;
            template_unit.positions[0].z = unit->position[2] + z;
            result = true;
            break;
        }
    }
    return result;
}

bool action_template_place_on_unit(unsigned char mode, unsigned char family,
                                   unsigned short kind, unsigned char number,
                                   float x, float y, float z)
{
    bool result = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (family == unit->family && kind == unit->kind &&
            number == unit->number) {
            Vector offset;
            point_set(&offset, x, y, z);
            matrix_push_base();
            matrix_translate(unit->position);
            matrix_product(&matrix_current, &unit->matrices[0],
                           &matrix_current);
            matrix_current_transform_point(&template_unit.positions[0].x,
                                           &offset.x);
            matrix_pop(1);
            result = true;
            break;
        }
    }
    return result;
}

bool action_points_free_all(unsigned char mode, int *offset, int count)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    // @hack type: offset holds a byte count in an int * until relocation
#ifdef NGB_ARM64
    offset = ngb::map_event_list((Pack *)map_file, (FileAddress)offset, count,
                                 POINT_FIELDS);
#else
    offset = (int *)((char *)offset + map_file_base());
#endif
    // @hack spelling: advance offset alongside i instead of indexing offset[i]
    for (int i = 0; i < count; i += POINT_FIELDS) {
        *offset = 0;
        offset += POINT_FIELDS;
    }
    return true;
}

// return the free point count. if the list is exhausted, reset it first
int point_list_free_count_or_refill(int *points, int count)
{
    int free_count = list_free_count(points, count, POINT_FIELDS);
    if (free_count > 0) {
        return free_count;
    }
    int *point = points;
    for (int i = 0; i < count; i += POINT_FIELDS) {
        *point = 0;
        point += POINT_FIELDS;
        free_count++;
    }
    return free_count;
}

bool action_template_place_pick(unsigned char how, int *offset, int count,
                                unsigned char mode)
{
    bool picked = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    // @hack type: offset holds a byte count in an int * until relocation
#ifdef NGB_ARM64
    offset = ngb::map_event_list((Pack *)map_file, (FileAddress)offset, count,
                                 POINT_FIELDS);
#else
    offset = (int *)((char *)offset +
                     *(int *)((char *)map_file + map_file->offsets));
#endif
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    Vector player; // in the current map's space, as the points are
    matrix_push(&map_frames[map_frame_current].from_world);
    matrix_current_transform_point(&player.x, units[0].position);
    matrix_pop(1);
    switch (how) {
    case TEMPLATE_PICK_FARTHEST: {
        float farthest_squared = -1.0F;
        int found = -1;
        int index = 0;
        Vector chosen;
        int *walk = offset;
        point_list_free_count_or_refill(offset, count);
        for (int i = 0; i < count; i += POINT_FIELDS) {
            // @hack spelling: walk is an int * cast to float * for the
            // coordinates, here and in each pick below, instead of a pointer to
            // a point struct
            if (!*walk++) {
                float x = *(float *)walk++;
                float y = *(float *)walk++;
                float z = *(float *)walk++;
                Vector at;
                point_set(&at, x, y, z);
                float distance_squared = vector_distance_squared(&at, &player);
                if (farthest_squared < 0.0F ||
                    distance_squared > farthest_squared) {
                    farthest_squared = distance_squared;
                    vector_set_xyz(&chosen, x, y, z);
                    found = index;
                }
            } else {
                walk += POINT_FIELDS - 1;
            }
            index++;
        }
        if (found != -1) {
            offset[found * POINT_FIELDS] = 1;
            vector_set_xyz(&template_unit.positions[0], chosen.x, chosen.y,
                           chosen.z);
            picked = true;
        }
        break;
    }
    case TEMPLATE_PICK_NEAREST: {
        float nearest_squared = -1.0F;
        int found = -1;
        int index = 0;
        Vector chosen;
        int *walk = offset;
        point_list_free_count_or_refill(offset, count);
        for (int i = 0; i < count; i += POINT_FIELDS) {
            if (!*walk++) {
                float x = *(float *)walk++;
                float y = *(float *)walk++;
                float z = *(float *)walk++;
                Vector at;
                point_set(&at, x, y, z);
                float distance_squared = vector_distance_squared(&at, &player);
                if (nearest_squared < 0.0F ||
                    distance_squared < nearest_squared) {
                    nearest_squared = distance_squared;
                    vector_set_xyz(&chosen, x, y, z);
                    found = index;
                }
            } else {
                walk += POINT_FIELDS - 1;
            }
            index++;
        }
        if (found != -1) {
            offset[found * POINT_FIELDS] = 1;
            vector_set_xyz(&template_unit.positions[0], chosen.x, chosen.y,
                           chosen.z);
            picked = true;
        }
        break;
    }
    case TEMPLATE_PICK_AT_RANDOM: {
        int i = 0;
        int passed = 0;
        int *walk = offset;
        int free_count = point_list_free_count_or_refill(offset, count);
        while (i < count) {
            if (picked) {
                break;
            }
            int *flag = walk;
            if (free_count <= passed) {
                break;
            }
            if (!*walk++) {
                float x = *(float *)walk++;
                float y = *(float *)walk++;
                float z = *(float *)walk++;
                // this gives every free point the same chance in the end
                float chance = 1.0F / (free_count - passed);
                if (chance > RANDOM_FRACTION()) {
                    *flag = 1;
                    vector_set_xyz(&template_unit.positions[0], x, y, z);
                    picked = true;
                }
                passed++;
            } else {
                walk += POINT_FIELDS - 1;
            }
            i += POINT_FIELDS;
        }
        break;
    }
    case TEMPLATE_PICK_AT_RANDOM_NEAR: {
        float nearest_squared = -1.0F;
        Vector at;
        int *walk = offset;
        int free_count = point_list_free_count_or_refill(offset, count);
        int i = 0;
        while (i < count) {
            if (!*walk++) {
                float x = *(float *)walk++;
                float y = *(float *)walk++;
                float z = *(float *)walk++;
                point_set(&at, x, y, z);
                float distance_squared = vector_distance_squared(&at, &player);
                if (nearest_squared < 0.0F ||
                    distance_squared < nearest_squared) {
                    nearest_squared = distance_squared;
                }
            } else {
                walk += POINT_FIELDS - 1;
            }
            i += POINT_FIELDS;
        }
        i = 0;
        int passed = 0;
        walk = offset;
        while (i < count) {
            if (picked) {
                break;
            }
            int *flag = walk;
            if (free_count <= passed) {
                break;
            }
            if (!*walk++) {
                float x = *(float *)walk++;
                float y = *(float *)walk++;
                float z = *(float *)walk++;
                float chance = 1.0F / (free_count - passed);
                point_set(&at, x, y, z);
                // the nearest point gets half the gap to 1 as a bonus.
                // farther points get a smaller bonus
                //
                // @bug arithmetic: a point at the player gets 0/0 and fails
                // the draw. all others lose their bonus. if that point comes
                // last, the loop can end without a pick
                chance +=
                    (nearest_squared / vector_distance_squared(&at, &player)) *
                    (1.0F - chance) * 0.5F;
                if (chance > RANDOM_FRACTION()) {
                    *flag = 1;
                    vector_set_xyz(&template_unit.positions[0], x, y, z);
                    picked = true;
                }
                passed++;
            } else {
                walk += POINT_FIELDS - 1;
            }
            i += POINT_FIELDS;
        }
        break;
    }
    }
    if (picked == true) {
        matrix_push(&map_frames[map_frame_current].to_world);
        matrix_current_transform_point_in_place(&template_unit.positions[0].x);
        matrix_pop(1);
    }
    return picked;
}

bool action_poses_free_all(unsigned char mode, int *offset, int count)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    // @hack type: offset holds a byte count in an int * until relocation
#ifdef NGB_ARM64
    offset = ngb::map_event_list((Pack *)map_file, (FileAddress)offset, count,
                                 POSE_FIELDS);
#else
    offset = (int *)((char *)offset + map_file_base());
#endif
    // @hack spelling: advance offset alongside i instead of indexing offset[i]
    for (int i = 0; i < count; i += POSE_FIELDS) {
        *offset = 0;
        offset += POSE_FIELDS;
    }
    return true;
}

// point_list_free_count_or_refill for a list of poses
int pose_list_free_count_or_refill(int *poses, int count)
{
    int free_count = list_free_count(poses, count, POSE_FIELDS);
    if (free_count > 0) {
        return free_count;
    }
    int *pose = poses;
    for (int i = 0; i < count; i += POSE_FIELDS) {
        *pose = 0;
        pose += POSE_FIELDS;
        free_count++;
    }
    return free_count;
}

bool action_template_pose_pick(unsigned char mode, unsigned char how,
                               int *offset, int count)
{
    bool picked = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    // @hack type: offset holds a byte count in an int * until relocation
#ifdef NGB_ARM64
    offset = ngb::map_event_list((Pack *)map_file, (FileAddress)offset, count,
                                 POSE_FIELDS);
#else
    offset = (int *)((char *)offset + map_file_base());
#endif
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    Vector player; // in the current map's space, as the poses are
    __declspec(align(16)) Matrix turned; // as matrix_current_get needs
    matrix_push(&map_frames[map_frame_current].from_world);
    matrix_current_transform_point(&player.x, units[0].position);
    matrix_pop(1);
    switch (how) {
    case TEMPLATE_PICK_FARTHEST: {
        float farthest_squared = -1.0F;
        int found = -1;
        int index = 0;
        Vector chosen;
        int *walk = offset;
        pose_list_free_count_or_refill(offset, count);
        int i = 0;
        while (i < count) {
            // @hack spelling: walk is an int * instead of a pointer to a pose
            // struct. cast walk to float * to read the coordinates here and in
            // each pick below
            if (!*walk++) {
                float x = *(float *)walk++;
                float y = *(float *)walk++;
                float z = *(float *)walk++;
                int angle_x = *walk++;
                int angle_y = *walk++;
                int angle_z = *walk++;
                Vector at;
                point_set(&at, x, y, z);
                float distance_squared = vector_distance_squared(&at, &player);
                if (farthest_squared < 0.0F ||
                    distance_squared > farthest_squared) {
                    farthest_squared = distance_squared;
                    vector_set_xyz(&chosen, x, y, z);
                    matrix_push_base();
                    matrix_rotate_y(angle_y);
                    matrix_rotate_x(angle_x);
                    matrix_rotate_z(angle_z);
                    matrix_current_get(&turned);
                    matrix_pop(1);
                    found = index;
                }
            } else {
                walk += POSE_FIELDS - 1;
            }
            i += POSE_FIELDS;
            index++;
        }
        if (found != -1) {
            offset[found * POSE_FIELDS] = 1;
            vector_set_xyz(&template_unit.positions[0], chosen.x, chosen.y,
                           chosen.z);
            matrix_copy(&template_unit.matrices[0], &turned);
            picked = true;
        }
        break;
    }
    case TEMPLATE_PICK_NEAREST: {
        float nearest_squared = -1.0F;
        int found = -1;
        int index = 0;
        Vector chosen;
        int *walk = offset;
        pose_list_free_count_or_refill(offset, count);
        int i = 0;
        while (i < count) {
            if (!*walk++) {
                float x = *(float *)walk++;
                float y = *(float *)walk++;
                float z = *(float *)walk++;
                int angle_x = *walk++;
                int angle_y = *walk++;
                int angle_z = *walk++;
                Vector at;
                point_set(&at, x, y, z);
                float distance_squared = vector_distance_squared(&at, &player);
                if (nearest_squared < 0.0F ||
                    distance_squared < nearest_squared) {
                    nearest_squared = distance_squared;
                    vector_set_xyz(&chosen, x, y, z);
                    matrix_push_base();
                    matrix_rotate_y(angle_y);
                    matrix_rotate_x(angle_x);
                    matrix_rotate_z(angle_z);
                    matrix_current_get(&turned);
                    matrix_pop(1);
                    found = index;
                }
            } else {
                walk += POSE_FIELDS - 1;
            }
            i += POSE_FIELDS;
            index++;
        }
        if (found != -1) {
            offset[found * POSE_FIELDS] = 1;
            vector_set_xyz(&template_unit.positions[0], chosen.x, chosen.y,
                           chosen.z);
            matrix_copy(&template_unit.matrices[0], &turned);
            picked = true;
        }
        break;
    }
    case TEMPLATE_PICK_AT_RANDOM: {
        int i = 0;
        int passed = 0;
        int *walk = offset;
        int free_count = pose_list_free_count_or_refill(offset, count);
        while (i < count) {
            if (picked) {
                break;
            }
            int *flag = walk;
            if (free_count <= passed) {
                break;
            }
            if (!*walk++) {
                float x = *(float *)walk++;
                float y = *(float *)walk++;
                float z = *(float *)walk++;
                int angle_x = *walk++;
                int angle_y = *walk++;
                int angle_z = *walk++;
                matrix_push_base();
                matrix_rotate_y(angle_y);
                matrix_rotate_x(angle_x);
                matrix_rotate_z(angle_z);
                matrix_current_get(&turned);
                matrix_pop(1);
                // this gives every free pose the same chance in the end
                float chance = 1.0F / (free_count - passed);
                if (chance > RANDOM_FRACTION()) {
                    *flag = 1;
                    vector_set_xyz(&template_unit.positions[0], x, y, z);
                    matrix_copy(&template_unit.matrices[0], &turned);
                    picked = true;
                }
                passed++;
            } else {
                walk += POSE_FIELDS - 1;
            }
            i += POSE_FIELDS;
        }
        break;
    }
    case TEMPLATE_PICK_AT_RANDOM_NEAR: {
        float nearest_squared = -1.0F;
        Vector at;
        int *walk = offset;
        int free_count = pose_list_free_count_or_refill(offset, count);
        int i = 0;
        while (i < count) {
            if (!*walk++) {
                float x = *(float *)walk++;
                float y = *(float *)walk++;
                float z = *(float *)walk++;
                walk += POSE_FIELDS - POINT_FIELDS;
                point_set(&at, x, y, z);
                float distance_squared = vector_distance_squared(&at, &player);
                if (nearest_squared < 0.0F ||
                    distance_squared < nearest_squared) {
                    nearest_squared = distance_squared;
                }
            } else {
                walk += POSE_FIELDS - 1;
            }
            i += POSE_FIELDS;
        }
        i = 0;
        int passed = 0;
        walk = offset;
        while (i < count) {
            if (picked) {
                break;
            }
            int *flag = walk;
            if (free_count <= passed) {
                break;
            }
            if (!*walk++) {
                float x = *(float *)walk++;
                float y = *(float *)walk++;
                float z = *(float *)walk++;
                int angle_x = *walk++;
                int angle_y = *walk++;
                int angle_z = *walk++;
                float chance = 1.0F / (free_count - passed);
                point_set(&at, x, y, z);
                matrix_push_base();
                matrix_rotate_y(angle_y);
                matrix_rotate_x(angle_x);
                matrix_rotate_z(angle_z);
                matrix_current_get(&turned);
                matrix_pop(1);
                // @bug arithmetic: a pose at the player gets 0/0 and fails
                // the draw, as in action_template_place_pick
                chance +=
                    (nearest_squared / vector_distance_squared(&at, &player)) *
                    (1.0F - chance) * 0.5F;
                if (chance > RANDOM_FRACTION()) {
                    *flag = 1;
                    vector_set_xyz(&template_unit.positions[0], x, y, z);
                    matrix_copy(&template_unit.matrices[0], &turned);
                    picked = true;
                }
                passed++;
            } else {
                walk += POSE_FIELDS - 1;
            }
            i += POSE_FIELDS;
        }
        break;
    }
    }
    if (picked == true) {
        matrix_push(&map_frames[map_frame_current].to_world);
        matrix_current_transform_point_in_place(&template_unit.positions[0].x);
        matrix_pop(1);
        // @hack link: repeat the body of template_turn_to_world instead of
        // calling it. this keeps matrix_current_get out of line here
        matrix_push_base();
        matrix_copy_rotation(matrix_current.m,
                             map_frames[map_frame_current].to_world.m);
        matrix_product(&matrix_current, &template_unit.matrices[0],
                       &matrix_current);
        matrix_current_get(&template_unit.matrices[0]);
        matrix_pop(1);
    }
    return picked;
}

bool action_template_turn(unsigned char mode, int x, int y, int z)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family != UNIT_NO_FAMILY) {
        matrix_push_base();
        matrix_rotate_y(y);
        matrix_rotate_x(x);
        matrix_rotate_z(z);
        matrix_current_get(&template_unit.matrices[0]);
        matrix_pop(1);
        template_turn_to_world();
    }
    return true;
}

bool action_template_turn_listed(unsigned char mode, int offset, int index)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family != UNIT_NO_FAMILY) {
        int *angles = (int *)(map_file_base() + offset) + index * ANGLES_FIELDS;
        int x = *angles++;
        int y = *angles++;
        int z = *angles;
        matrix_push_base();
        matrix_rotate_y(y);
        matrix_rotate_x(x);
        matrix_rotate_z(z);
        matrix_current_get(&template_unit.matrices[0]);
        matrix_pop(1);
        template_turn_to_world();
    }
    return true;
}

bool action_template_face_unit(unsigned char family, unsigned char mode,
                               unsigned short kind, unsigned char number)
{
    bool result = false;
    // @hack redundant: tilt and turn set to 0, which nothing reads
    float tilt = 0.0F;
    float turn = 0.0F;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (family == unit->family && kind == unit->kind &&
            number == unit->number) {
            Vector forward;
            Vector toward;
            point_set(&forward, 0.0F, 0.0F, 1.0F);
            // zero vertical displacement confines rotation to yaw
            point_set(&toward, unit->position[0] - template_unit.positions[0].x,
                      0.0F, unit->position[2] - template_unit.positions[0].z);
            vector_turn_and_tilt(&forward, &toward, &tilt, &turn);
            matrix_push_base();
            matrix_rotate_y_radians(turn);
            matrix_rotate_x_radians(tilt);
            matrix_current_get(&template_unit.matrices[0]);
            matrix_pop(1);
            result = true;
            break;
        }
    }
    return result;
}

bool action_template_turn_by_unit(unsigned char mode, unsigned char family,
                                  unsigned short kind, unsigned char number,
                                  int x, int y, int z)
{
    bool result = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (family == unit->family && kind == unit->kind &&
            number == unit->number) {
            matrix_push(&unit->matrices[0]);
            matrix_rotate_y(y);
            matrix_rotate_x(x);
            matrix_rotate_z(z);
            matrix_current_get(&template_unit.matrices[0]);
            matrix_pop(1);
            result = true;
            break;
        }
    }
    return result;
}

bool action_template_face_point(unsigned char mode, float x, float y, float z)
{
    // @hack redundant: tilt and turn set to 0, which nothing reads
    float tilt = 0.0F;
    float turn = 0.0F;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    Vector position; // the template's, in the current map's space
    matrix_push(&map_frames[map_frame_current].from_world);
    matrix_current_transform_point(&position.x, &template_unit.positions[0].x);
    matrix_pop(1);
    Vector forward;
    Vector toward;
    point_set(&forward, 0.0F, 0.0F, 1.0F);
    point_set(&toward, x - position.x, y - position.y, z - position.z);
    vector_turn_and_tilt(&forward, &toward, &tilt, &turn);
    matrix_push_base();
    matrix_rotate_y_radians(turn);
    matrix_rotate_x_radians(tilt);
    matrix_current_get(&template_unit.matrices[0]);
    matrix_pop(1);
    template_turn_to_world();
    return true;
}

bool action_template_info_byte_set(unsigned char mode, unsigned char value)
{
    bool result = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    if (template_unit.family == UNIT_OBJECT) {
        template_object_info.info_byte = value;
        result = true;
    } else if (template_unit.family == UNIT_ITEM) {
        template_item_info.info_byte = value;
        result = true;
    }
    return result;
}

bool action_template_slot_item_set(unsigned char slot, unsigned char mode,
                                   unsigned short item)
{
    bool result = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    if (template_unit.family == UNIT_CHARACTER) {
        if (slot < CHARACTER_SLOTS && item < ITEM_NONE) {
            template_info.slot_items[slot] = item;
        }
        result = true;
    }
    return result;
}

bool action_held_state_enabled_set(unsigned char mode, Unit *held, bool value)
{
    bool result = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    if (!held) {
        return true;
    }
    if (held->family == UNIT_CHARACTER &&
        character_infos[held->record].in_use) {
        character_states[held->record].enabled = value;
        result = true;
    }
    return result;
}

bool action_template_group_set(unsigned char mode, unsigned short group)
{
    bool result = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    if (group == GROUP_NO_ID) {
        result = true;
    } else if (template_unit.family == UNIT_CHARACTER) {
        Group *found = group_for_id(group);
        if (found && found->state) {
            template_info.group = group;
            result = true;
        }
    }
    return result;
}

bool action_template_health_take(unsigned char mode, unsigned short amount,
                                 unsigned char always)
{
    bool result = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    if (template_unit.family == UNIT_CHARACTER) {
        if (!always &&
            unit_is_invulnerable(unit_find(UNIT_CHARACTER, template_unit.kind,
                                           template_unit.number))) {
            return true;
        }
        unsigned short left = amount;
        for (int i = HEALTH_WORDS - 1; i >= 0; i--) {
            if (template_info.health[i] == HEALTH_UNUSED) {
                continue;
            }
            if (template_info.health[i] >= left) {
                // @bug logic: left stays nonzero after this word covers the
                // damage. earlier words take the remaining amount again
                template_info.health[i] -= left;
            } else {
                left -= template_info.health[i];
                template_info.health[i] = 0;
            }
        }
        template_health_total_update();
        result = true;
    }
    return result;
}

bool action_template_health_word_take(unsigned char mode, unsigned char word,
                                      unsigned short amount,
                                      unsigned char always)
{
    bool result = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    if (template_unit.family == UNIT_CHARACTER) {
        if (!always &&
            unit_is_invulnerable(unit_find(UNIT_CHARACTER, template_unit.kind,
                                           template_unit.number))) {
            return true;
        }
        if (template_info.health[word] != HEALTH_UNUSED) {
            if (template_info.health[word] >= amount) {
                template_info.health[word] -= amount;
            } else {
                template_info.health[word] = 0;
            }
        }
        template_health_total_update();
        result = true;
    }
    return result;
}

bool action_template_health_add(unsigned char mode, Unit *held,
                                unsigned short amount)
{
    bool result = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    if (!held) {
        return true;
    }
    if (held->family == UNIT_CHARACTER &&
        character_infos[held->record].in_use) {
        unsigned short left = amount;
        for (int i = 0; i < HEALTH_WORDS; i++) {
            if (template_info.health[i] != HEALTH_UNUSED) {
                template_info.health[i] += left;
                // @bug logic: a word that absorbs all the healing leaves left
                // unchanged, so the next active word receives it again
                if (template_info.health[i] > template_info.health_max[i]) {
                    left =
                        template_info.health[i] - template_info.health_max[i];
                    template_info.health[i] = template_info.health_max[i];
                }
            }
        }
        template_health_total_update();
        // @bug logic: neither flag is ever set, since template_info isn't in
        // character_infos. unit_update_character sets both once template_apply
        // writes the template to the player
        if (&template_info - character_infos == 0) {
            watched_changed[WATCHED_PLAYER_HEALTH_TOTAL] = 1;
        }
        if (&template_info - character_infos == 0) {
            watched_changed[WATCHED_PLAYER_HEALTH] = 1;
        }
        result = true;
    }
    return result;
}

bool action_template_points_add(unsigned char mode, Unit *held,
                                unsigned short amount)
{
    bool result = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    if (!held) {
        return true;
    }
    if (held->family == UNIT_CHARACTER &&
        character_infos[held->record].in_use) {
        template_info.points += amount;
        if (template_info.points > template_info.points_max) {
            template_info.points = template_info.points_max;
        }
        // @bug logic: the flag stays unset, as in action_template_health_add
        if (&template_info - character_infos == 0) {
            watched_changed[WATCHED_PLAYER_POINTS] = 1;
        }
        result = true;
    }
    return result;
}

bool action_template_invulnerable_steps_raise(unsigned char mode,
                                              unsigned int steps)
{
    bool result = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    if (template_unit.family == UNIT_CHARACTER) {
        if (template_info.in_use && template_info.invulnerable_steps < steps) {
            template_info.invulnerable_steps = steps;
        }
        result = true;
    }
    return result;
}

#define ROW_SHIFT_PLAYER_SET 5
#define ROW_SHIFT 5

bool action_kind_row_choice_set(unsigned char family, unsigned short kind,
                                unsigned char choice, unsigned char mode)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (family == UNIT_CHARACTER && kind == CHAR_E_RYU &&
        saved_game.player_set == ROW_SHIFT_PLAYER_SET) {
        choice += ROW_SHIFT;
    }
    kind_row_choice_set(family, kind, choice, false);
    return true;
}

bool action_saved_unit_not_placed_set(unsigned char mode, bool forget)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    if (forget) {
        saved_unit_forget_move_and_place(
            template_unit.family, template_unit.kind, template_unit.number);
    } else {
        saved_unit_set(template_unit.family, template_unit.kind,
                       template_unit.number, UNIT_NOT_PLACED);
    }
    return true;
}

bool action_saved_unit_move_set(unsigned char mode, bool forget,
                                unsigned short move)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    if (forget) {
        saved_unit_forget_move_and_place(
            template_unit.family, template_unit.kind, template_unit.number);
    } else {
        saved_unit_set(template_unit.family, template_unit.kind,
                       template_unit.number, move);
    }
    return true;
}

bool action_saved_unit_place_set(unsigned char mode, bool forget,
                                 unsigned short move)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    if (forget) {
        saved_unit_forget_move_and_place(
            template_unit.family, template_unit.kind, template_unit.number);
    } else {
        saved_unit_place_set(template_unit.family, template_unit.kind,
                             template_unit.number, move);
    }
    return true;
}

bool action_template_room_set(unsigned char mode, unsigned char room)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    template_unit.room = room;
    unsigned short stage;
    if (room == ROOM_NONE) {
        stage = STAGE_ID_NONE;
    } else {
        stage = room_stages[room];
    }
    template_unit.stage = stage;
    return true;
}

bool action_unit_items_equip(unsigned char mode, unsigned char index)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (index >= UNITS || units[index].family != UNIT_CHARACTER) {
        return true;
    }
    if (template_unit.start_move == MOVE_NONE) {
        template_unit.start_move = 0;
    }
    character_items_equip(index);
    return true;
}

bool action_foe_units_remove(unsigned char mode)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    for (int i = 1; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_CHARACTER) {
            CharacterInfo *info = &character_infos[unit->record];
            if (info->in_use && info->side == SIDE_FOE) {
                unit_remove_character(i, unit);
            }
        } else if (unit->family == UNIT_ITEM) {
            ItemInfo *info = &item_infos[unit->record];
            if (info->in_use && info->side == SIDE_FOE) {
                unit_remove_item(i, unit);
            }
        }
    }
    // @hack redundant: setting family to UNIT_NO_FAMILY needs no guard
    if (template_unit.family != UNIT_NO_FAMILY) {
        template_unit.family = UNIT_NO_FAMILY;
    }
    return true;
}

bool action_player_points_max_raise(unsigned char mode, unsigned short amount)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    unsigned short step = vitals_limit(LIMIT_POINTS_STEP);
    int raises = amount / step;
    for (int i = 0; i < raises; i++) {
        player_points_max_raise();
    }
    return true;
}

bool action_held_drop(unsigned char mode, Unit *held)
{
    bool result = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    if (!held) {
        return true;
    }
    if (held->family == UNIT_CHARACTER) {
        unit_drop(held);
        result = true;
    }
    return result;
}

bool action_drops_at(float x, float y, float z, unsigned short money,
                     unsigned char mode, unsigned short health,
                     unsigned short points)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    Vector point;
    point_set(&point, x, y, z);
    drop_scatter_wrapped(&point, money, DROP_MONEY, 0);
    drop_scatter_wrapped(&point, health, DROP_HEALTH, 0);
    drop_scatter_wrapped(&point, points, DROP_POINTS, 0);
    return true;
}

bool action_player_drops_at(unsigned char mode, float x, float y, float z,
                            float health_scale, float points_scale)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    Vector point;
    point_set(&point, x, y, z);
    if (units[0].family == UNIT_CHARACTER) {
        CharacterInfo *info = &character_infos[units[0].record];
        if (info->in_use == 1) {
            // @hack spelling: compute points before both calls to
            // drop_scatter_wrapped instead of in the DROP_POINTS call
            unsigned short points =
                (unsigned short)FLOAT_WORD((info->points_max * points_scale));
            drop_scatter_wrapped(&point,
                                 (unsigned short)FLOAT_WORD(
                                     (info->health_max_total * health_scale)),
                                 DROP_HEALTH, 0);
            drop_scatter_wrapped(&point, points, DROP_POINTS, 0);
        }
    }
    return true;
}

bool action_held_drops(unsigned char mode, unsigned short money,
                       unsigned short health, unsigned short points, Unit *held)
{
    bool result = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    if (!held) {
        return true;
    }
    if (held->family != UNIT_NO_FAMILY) {
        unit_drop_money_steep(held, money);
        unit_drop_health_steep(held, health);
        unit_drop_points_steep(held, points);
        result = true;
    }
    return result;
}

bool action_held_drops_scaled(unsigned char mode, float health_scale,
                              float points_scale, Unit *held)
{
    bool result = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    if (!held) {
        return true;
    }
    if (held->family != UNIT_NO_FAMILY) {
        if (units[0].family == UNIT_CHARACTER) {
            CharacterInfo *info = &character_infos[units[0].record];
            if (info->in_use == 1) {
                unsigned short points = (unsigned short)FLOAT_WORD(
                    (info->points_max * points_scale));
                unsigned short health = (unsigned short)FLOAT_WORD(
                    (info->health_max_total * health_scale));
                unit_drop_health_steep(held, health);
                unit_drop_points_steep(held, points);
            }
        }
        result = true;
    }
    return result;
}

bool action_player_pickups_add(unsigned char mode, float health_scale,
                               float points_scale)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (units[0].family != UNIT_CHARACTER) {
        return true;
    }
    CharacterInfo *info = &character_infos[units[0].record];
    if (info->in_use == 1) {
        unsigned short points =
            (unsigned short)FLOAT_WORD((info->points_max * points_scale));
        unsigned short health =
            (unsigned short)FLOAT_WORD((info->health_max_total * health_scale));
        player_pickup_add(health, DROP_HEALTH);
        player_pickup_add(points, DROP_POINTS);
    }
    return true;
}

bool action_held_rewards_give(unsigned char mode, Unit *held)
{
    bool result = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (template_unit.family == UNIT_NO_FAMILY) {
        return true;
    }
    if (!held) {
        return true;
    }
    if (held->family == UNIT_CHARACTER) {
        unit_rewards_give(held);
        result = true;
    }
    return result;
}

#define PAIR_ANY_DIFFICULTY DIFFICULTIES

bool action_level_start_request(unsigned char mode, unsigned short level,
                                int pairs, int count, int offset, int operand)
{
    int value = 0;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    int i = 0;
    const int *pair = (const int *)(pairs + map_file_base());
    while (i < count) {
        int difficulty = *pair;
        i++;
        pair++;
        if (i++ >= count) {
            break;
        }
        value = *pair++;
        if (difficulty == PAIR_ANY_DIFFICULTY ||
            saved_game.difficulty == difficulty) {
            break;
        }
    }
#ifdef NGB_ARM64
    FileAddress data = offset + map_file_base();
#else
    int data = offset + map_file_base();
#endif
    level_current = level < LEVEL_NONE ? level : LEVEL_NONE;
    level_request = LEVEL_REQUEST_START;
    level_step_limit = value;
    level_start_data = data;
    level_operand = operand;
    level_index = level_current;
    return true;
}

void template_apply(Unit *unit, unsigned char index, unsigned char create,
                    unsigned char remove, unsigned char taken_always)
{
    if (!unit || template_unit.family == UNIT_NO_FAMILY ||
        (template_family_mask & (1 << template_unit.family))) {
        return;
    }
    if (remove) {
        unit_remove(index, unit);
        return;
    }
    if (unit->family == UNIT_NO_FAMILY && create) {
        if ((unit_saved_move_take(&template_unit) &
             unit_saved_place_take(&template_unit)) &&
            unit_room_find(&template_unit)) {
            if (template_unit.family == UNIT_CHARACTER) {
                unit_create_character(index, &template_unit, &template_info);
                unit_character_items_equip(index);
            } else if (template_unit.family == UNIT_OBJECT) {
                unit_create_object(&template_unit, &template_object_info);
            } else if (template_unit.family == UNIT_ITEM) {
                unit_create_item(&template_unit, &template_item_info);
            }
        }
    } else if (unit->family != UNIT_NO_FAMILY) {
        if (unit->family == UNIT_CHARACTER) {
            if (template_info.group == GROUP_NO_ID &&
                character_infos[unit->record].group != GROUP_NO_ID) {
                unit_group_leave(index);
                decision_group_variable_set(index, 0);
            }
            if (template_info.group != GROUP_NO_ID &&
                character_infos[unit->record].group == GROUP_NO_ID) {
                unit_companions_join(template_info.group, index);
            }
            char changed =
                unit_update_character(unit, &template_unit, &template_info);
            if (index != 0) {
                return;
            }
            CharacterInfo *info = &character_infos[unit->record];
            if (changed) {
                afterimages_reset();
                if (unit->start_move == 0) {
                    item_units_finish_all(ITEM_FINISH_UNKEPT_AND_EQUIP);
                }
            }
            if (info->in_use && info->health_total <= 0 && taken_always) {
                saved_game.no_revive = 1;
            }
        } else if (unit->family == UNIT_OBJECT) {
            unit_update_object(&template_unit, &template_object_info);
        } else if (unit->family == UNIT_ITEM) {
            unit_update_item(&template_unit, &template_item_info);
        }
    }
}
