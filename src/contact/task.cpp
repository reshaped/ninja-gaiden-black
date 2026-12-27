// each step, separate units, resolve stage and object collisions, then test
// strikes at the resulting positions

#include "camera/view.h"
#include "character/info.h"
#include "collision/probe.h"
#include "contact/contact.h"
#include "contact/strike.h"
#include "contact/mark.h"
#include "contact/push.h"
#include "contact/settle.h"
#include "contact/task.h"
#include "math/geometry.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "scene/scene.h"
#include "stage/collision.h"
#include "stage/piece.h"
#include "system/task.h"
#include "unit/unit.h"

// a scene can switch passes on or off for a group of units. zero disables a
// pass and CONTACT_SWITCH_UNSET preserves it. the first free slot ends the list
struct ContactSwitch {
    unsigned short kind;
    unsigned char family; // UNIT_NO_FAMILY for a free switch
    unsigned char number;
    unsigned char push;
    unsigned char settle;
    unsigned char strike;
    char pad_7;
};

void contact_switches_reset(void);
unsigned char unit_marks_seen(Unit *unit);
bool sphere_is_seen(const Vector *sphere);
void contact_shifts_reset(void);
void contact_slots_clear(void);
void contact_shifts_carry(void);
void contact_shifts_finish(void);

ContactSwitch contact_switches[CONTACT_SWITCHES];

ContactShift contact_shifts[UNITS];

// resume the visibility check after this unit, initially the player
unsigned char foe_tried_index = 0;

void contact_switches_apply(void)
{
    if (scene_current == SCENE_NONE) {
        contact_switches_reset();
        return;
    }
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_NO_FAMILY) {
            contact_off[i] = 0;
            continue;
        }
        if (unit->fresh) {
            contact_off[i] = unit_contact_off;
        }
        for (int j = 0; j < CONTACT_SWITCHES; j++) {
            ContactSwitch *entry = &contact_switches[j];
            if (entry->family == UNIT_NO_FAMILY) {
                break;
            }
            if (entry->family != unit->family || entry->kind != unit->kind ||
                entry->number != unit->number) {
                continue;
            }
            if (entry->push != CONTACT_SWITCH_UNSET) {
                if (entry->push) {
                    contact_off[i] &= ~CONTACT_OFF_PUSH;
                } else {
                    contact_off[i] |= CONTACT_OFF_PUSH;
                }
            }
            if (entry->settle != CONTACT_SWITCH_UNSET) {
                if (entry->settle) {
                    contact_off[i] &= ~CONTACT_OFF_SETTLE;
                } else {
                    contact_off[i] |= CONTACT_OFF_SETTLE;
                }
            }
            if (entry->strike != CONTACT_SWITCH_UNSET) {
                if (entry->strike) {
                    contact_off[i] &= ~CONTACT_OFF_STRIKE;
                } else {
                    contact_off[i] |= CONTACT_OFF_STRIKE;
                }
            }
        }
    }
    for (int j = 0; j < CONTACT_SWITCHES; j++) {
        ContactSwitch *entry = &contact_switches[j];
        if (entry->family == UNIT_NO_FAMILY) {
            break;
        }
        entry->family = UNIT_NO_FAMILY;
        entry->push = CONTACT_SWITCH_UNSET;
        entry->settle = CONTACT_SWITCH_UNSET;
        entry->strike = CONTACT_SWITCH_UNSET;
    }
}

void unit_part_points_update(Unit *unit)
{
    if (unit->family != UNIT_CHARACTER) {
        return;
    }
    // @hack redundant: matrix_load_at replaces the base matrix
    matrix_load_base();
    matrix_load_at(&unit->matrices[0], unit->position);
    for (int i = 0; i < UNIT_PARTS; i++) {
        if (unit->part_used[i]) {
            matrix_stack_push();
            matrix_multiply(&unit->matrices[UNIT_OWN_MATRICES + i]);
            floats3_copy(&unit->points[i].x, &matrix_current.m[12]);
            matrix_stack_pop();
        }
    }
}

unsigned char unit_push_marks_hit_by_segment(int index, Unit *unit,
                                             const Vector *from,
                                             const Vector *to, float radius)
{
    return unit_marks_hit_by_segment(index, unit, CONTACT_LIST_PUSH, from, to,
                                     radius);
}

// the same loop clears both arrays because CONTACT_SWITCHES and UNITS are both
// 64
void contact_switches_reset(void)
{
    for (int i = 0; i < CONTACT_SWITCHES; i++) {
        contact_off[i] = 0;
        contact_switches[i].family = UNIT_NO_FAMILY;
        contact_switches[i].push = CONTACT_SWITCH_UNSET;
        contact_switches[i].settle = CONTACT_SWITCH_UNSET;
        contact_switches[i].strike = CONTACT_SWITCH_UNSET;
    }
    unit_contact_off = 0;
}

void contact_switch_set_push(unsigned char family, unsigned short kind,
                             unsigned char number, unsigned char value)
{
    if (scene_current == SCENE_NONE) {
        return;
    }
    for (int i = 0; i < CONTACT_SWITCHES; i++) {
        if (contact_switches[i].family == UNIT_NO_FAMILY) {
            contact_switches[i].family = family;
            contact_switches[i].kind = kind;
            contact_switches[i].number = number;
            contact_switches[i].push = value;
            return;
        }
        if (contact_switches[i].family == family &&
            contact_switches[i].kind == kind &&
            contact_switches[i].number == number) {
            contact_switches[i].push = value;
            return;
        }
    }
}

void contact_switch_set_settle(unsigned char family, unsigned short kind,
                               unsigned char number, unsigned char value)
{
    if (scene_current == SCENE_NONE) {
        return;
    }
    for (int i = 0; i < CONTACT_SWITCHES; i++) {
        if (contact_switches[i].family == UNIT_NO_FAMILY) {
            contact_switches[i].family = family;
            contact_switches[i].kind = kind;
            contact_switches[i].number = number;
            contact_switches[i].settle = value;
            return;
        }
        if (contact_switches[i].family == family &&
            contact_switches[i].kind == kind &&
            contact_switches[i].number == number) {
            contact_switches[i].settle = value;
            return;
        }
    }
}

void contact_switch_set_strike(unsigned char family, unsigned short kind,
                               unsigned char number, unsigned char value)
{
    if (scene_current == SCENE_NONE) {
        return;
    }
    for (int i = 0; i < CONTACT_SWITCHES; i++) {
        if (contact_switches[i].family == UNIT_NO_FAMILY) {
            contact_switches[i].family = family;
            contact_switches[i].kind = kind;
            contact_switches[i].number = number;
            contact_switches[i].strike = value;
            return;
        }
        if (contact_switches[i].family == family &&
            contact_switches[i].kind == kind &&
            contact_switches[i].number == number) {
            contact_switches[i].strike = value;
            return;
        }
    }
}

void player_invulnerable_steps_raise(unsigned int steps)
{
    if (units[0].family != UNIT_CHARACTER) {
        return;
    }
    CharacterInfo *info = &character_infos[units[0].record];
    if (info->in_use && info->invulnerable_steps < steps) {
        info->invulnerable_steps = steps;
    }
}

bool character_info_is_invulnerable(unsigned char index)
{
    bool result = false;
    Unit *unit = &units[index];
    if (unit->family != UNIT_CHARACTER) {
        return false;
    }
    CharacterInfo *info = &character_infos[unit->record];
    if (!info->in_use) {
        return false;
    }
    if (info->invulnerable_steps) {
        result = true;
    }
    if (info->invulnerable) {
        result = true;
    }
    return result;
}

float segment_nearest_within(const Vector *start, const Vector *end,
                             Vector *nearest, const Vector *point, float limit)
{
    float distance = (SegmentProjection<Vector>::segment_nearest(point, start,
                                                                 end, nearest));
    if (limit > 0.0F) {
        if (limit >= distance) {
            vector_copy(nearest, point);
            return 0.0F;
        }
        Vector offset;
        vector_subtract_all(&offset, nearest, point);
        distance -= limit;
        vector_set_length(&offset, &offset, distance);
        vector_add_all(nearest, point, &offset);
    }
    return distance;
}

unsigned char foe_next_is_seen(void)
{
    unsigned char cursor = foe_tried_index;
    for (int i = 0; i < UNITS; i++) {
        cursor++;
        if (cursor >= UNITS) {
            cursor = 0;
        }
        Unit *unit = &units[cursor];
        if (cursor != 0 && unit->family == UNIT_CHARACTER &&
            unit->record < CHARACTERS) {
            CharacterInfo *info = &character_infos[unit->record];
            if (info->in_use && info->side == SIDE_FOE) {
                break;
            }
        }
    }
    foe_tried_index = cursor;
    if (cursor != 0) {
        Unit *unit = &units[cursor];
        if (unit->family == UNIT_CHARACTER && unit->record < CHARACTERS) {
            CharacterInfo *info = &character_infos[unit->record];
            if (info->side == SIDE_FOE && info->in_use &&
                unit_marks_seen(unit)) {
                return 1;
            }
        }
    }
    return 0;
}

// a unit without settle marks counts as visible
unsigned char unit_marks_seen(Unit *unit)
{
    unsigned char seen = 0;
    int index = unit - units;
    if (index < 0 || index >= UNITS) {
        return 0;
    }
    matrix_load_at(&unit->matrices[0], unit->position);
    __declspec(align(16)) Matrix base;
    matrix_current_get(&base);
    int *ops = unit_contact_ops(unit, CONTACT_LIST_SETTLE);
    if (!ops) {
        return 1;
    }
    unsigned char count;
    int *mark = unit_contact_marks(unit, ops, &count);
    if (!mark) {
        return 1;
    }
    for (unsigned char i = 0; i < count; i++) {
        if (*mark == MARK_SPHERE) {
            MarkSphere sphere;
            mark = mark_sphere_read(mark, &sphere);
            matrix_load(&base);
            if (sphere.part != UNIT_WHOLE) {
                matrix_multiply(
                    &unit->matrices[UNIT_OWN_MATRICES + sphere.part]);
            }
            Vector centre;
            point_set(&centre, sphere.centre[0], sphere.centre[1],
                      sphere.centre[2]);
            matrix_current_transform_point_in_place(&centre.x);
            centre.w =
                mark_radius(index, CONTACT_LIST_SETTLE, sphere.radius_from,
                            sphere.radius_to, sphere.ramp_steps);
            seen = sphere_is_seen(&centre);
        } else if (*mark == MARK_CAPSULE) {
            MarkCapsule capsule;
            mark = mark_capsule_read(mark, &capsule);
            Vector start;
            Vector end;
            point_set(&start, capsule.start[0], capsule.start[1],
                      capsule.start[2]);
            point_set(&end, capsule.end[0], capsule.end[1], capsule.end[2]);
            matrix_load(&base);
            if (capsule.part != UNIT_WHOLE) {
                matrix_multiply(
                    &unit->matrices[UNIT_OWN_MATRICES + capsule.part]);
            }
            matrix_current_transform_point_in_place(&start.x);
            matrix_current_transform_point_in_place(&end.x);
            // @hack redundant: the step vector spans one sixth of the capsule
            // axis but never gets used
            Vector along;
            point_set(&along, end.x - start.x, end.y - start.y,
                      end.z - start.z);
            Vector step;
            vector_scale(&step, &along, 1.0F / 6.0F);
            start.w =
                mark_radius(index, CONTACT_LIST_SETTLE, capsule.radius_from,
                            capsule.radius_to, capsule.ramp_steps);
            end.w = start.w;
            // @bug logic: testing only the ends misses capsules whose middle is
            // in view
            seen = sphere_is_seen(&start);
            if (!seen) {
                seen = sphere_is_seen(&end);
            }
        } else if (*mark == MARK_SEGMENT) {
            MarkSegment segment;
            mark = mark_segment_read(mark, &segment);
            Vector start;
            Vector end;
            if (segment.is_travel) {
                vector_copy(&end, &unit->positions[0]);
                vector_subtract(&start, &end, &unit->velocities[0]);
            } else {
                vector_copy(&start, &segment.start);
                vector_copy(&end, &segment.end);
                matrix_load(&base);
                if (segment.part != UNIT_WHOLE) {
                    matrix_multiply(
                        &unit->matrices[UNIT_OWN_MATRICES + segment.part]);
                }
                matrix_current_transform_point_in_place(&start.x);
                matrix_current_transform_point_in_place(&end.x);
            }
            end.w = 1.0F;
            start.w = 1.0F;
            // @bug logic: an obstructed endpoint makes the segment visible. two
            // clear endpoints hide it. this also skips the view test
            seen = probe_segment_any(&camera.position.x, &start.x);
            if (!seen) {
                seen = probe_segment_any(&camera.position.x, &end.x);
            }
        } else {
            // @bug logic: the cursor stalls at a box and skips all later marks
            continue;
        }
        if (seen) {
            break;
        }
    }
    return seen;
}

// the sphere must be in view and its centre visible from the camera
bool sphere_is_seen(const Vector *sphere)
{
    bool seen = false;
    if (!camera_sphere_visible(sphere)) {
        return false;
    }
    Vector centre;
    point_set(&centre, sphere->x, sphere->y, sphere->z);
    if (!probe_segment_any(&camera.position.x, &centre.x)) {
        seen = true;
    }
    return seen;
}

void contact_task(void)
{
    contact_task_reset();
    for (;;) {
        task_leave(1);
        contact_shifts_reset();
        for (unsigned char i = 0; i < STAGES; i++) {
            stage_collision_place(i);
        }
        contact_switches_apply();
        contact_slots_clear();
        mark_lists_age();
        contact_push_pass();
        contact_settle_pass();
        contact_shifts_carry();
        contact_strike_pass();
        contact_shifts_finish();
    }
}

void contact_shifts_reset(void)
{
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_NO_FAMILY) {
            continue;
        }
        vector_set(&contact_shifts[i].pushed, 0.0F, 0.0F, 0.0F, 1.0F);
        vector_set(&contact_shifts[i].settled, 0.0F, 0.0F, 0.0F, 1.0F);
        vector_set(&contact_shifts[i].unk_20, 0.0F, 0.0F, 0.0F, 1.0F);
        vector_copy(&contact_shifts[i].after_push, &unit->positions[0]);
        vector_copy(&contact_shifts[i].start, &unit->positions[0]);
    }
}

// non-solid characters keep their contact points and struck_by entries
void contact_slots_clear(void)
{
    for (unsigned char i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (units[i].family == UNIT_NO_FAMILY) {
            continue;
        }
        for (int j = 0; j < CONTACT_STRIKES; j++) {
            unit->contacts[0].strikes[j].used = 0;
        }
        for (int j = 0; j < CONTACT_PAIRS; j++) {
            unit->contacts[0].pairs[j].used = 0;
        }
        if (units[i].family == UNIT_CHARACTER &&
            !character_infos[unit->record].solid) {
            continue;
        }
        for (int j = 0; j < CONTACT_POINTS; j++) {
            unit->contacts[0].points[j].used = 0;
        }
        if (units[i].family != UNIT_CHARACTER) {
            continue;
        }
        if (!character_infos[unit->record].in_use) {
            continue;
        }
        // preserve MOTION_COMMAND_STRUCK_BY_SELF for one step
        if (i != character_infos[unit->record].struck_by[0].unit ||
            i == character_infos[unit->record].struck_by[1].unit) {
            character_infos[unit->record].struck_by[0].unit = UNIT_NONE;
        }
    }
}

#define CARRY_SPEED_SQUARED_LEAST 0.0001F
#define CARRY_SHIFT_LEAST 0.001F

// moving units also inherit the component of each neighbour's settle shift
// directed toward them
void contact_shifts_carry(void)
{
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_NO_FAMILY) {
            continue;
        }
        ContactShift *shift = &contact_shifts[i];
        Vector moved;
        vector_add_all(&moved, &shift->pushed, &shift->settled);
        if (unit_weight(unit) == WEIGHT_FIXED) {
            continue;
        }
        Vector *velocity = &unit->velocities[0];
        if (vector_dot_inline(velocity, velocity) > CARRY_SPEED_SQUARED_LEAST) {
            for (int j = 0; j < CONTACT_PAIRS; j++) {
                ContactPair *pair = &unit->contacts[0].pairs[j];
                if (!pair->used) {
                    continue;
                }
                Vector toward;
                vector_subtract_all(&toward, &unit->positions[0],
                                    &units[pair->other].positions[0]);
                Vector carried;
                vector_copy(&carried, &contact_shifts[pair->other].settled);
                vector_normalize(&toward, &toward);
                float along = vector_dot_inline(&toward, &carried);
                if (along > CARRY_SHIFT_LEAST) {
                    vector_scale(&carried, &toward, along);
                    vector_add_all(&moved, &moved, &carried);
                }
            }
        }
        // @bug logic: an item with a lower index than its carrier saved its
        // shift before item_unit_follow_carrier moved it. restoring the shift
        // undoes that move
        vector_add_all(&unit->positions[0], &shift->start, &moved);
    }
}

void contact_shifts_finish(void)
{
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_NO_FAMILY) {
            continue;
        }
        ContactShift *shift = &contact_shifts[i];
        point_set(&unit->contact_travel, unit->positions[0].x - shift->start.x,
                  unit->positions[0].y - shift->start.y,
                  unit->positions[0].z - shift->start.z);
        unit_part_points_update(unit);
    }
}

void contact_clear(void)
{
    for (unsigned char i = 0; i < STAGES; i++) {
        stage_collision_reset(i);
    }
    // @bug logic: the STAGES bound clears only five trails. units 5 and up can
    // sweep from positions saved before the clear
    for (unsigned char i = 0; i < STAGES; i++) {
        mark_trail_clear(i);
    }
    contact_slots_clear();
    contact_switches_reset();
}
