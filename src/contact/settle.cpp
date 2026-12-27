// sphere marks sweep from their previous positions before the game resolves
// overlaps and places characters on the ground

#include "character/info.h"
#include "character/move.h"
#include "character/query.h"
#include "collision/column_rest.h"
#include "collision/probe.h"
#include "contact/contact.h"
#include "contact/mark.h"
#include "contact/settle.h"
#include "contact/task.h"
#include "item/rule.h"
#include "item/unit.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "scene/scene.h"
#include "unit/unit.h"

void unit_ground_probe(Unit *unit, unsigned char index);
void unit_place_at_column_rest(Unit *unit, unsigned char index);
unsigned char unit_push_out(int *ops, unsigned char index, Unit *unit);
unsigned char unit_marks_touch(Unit *unit, unsigned char index,
                               unsigned char count, int *marks, float *deepest,
                               Vector *push);
unsigned char unit_sphere_mark_touch(MarkSphere *sphere, unsigned char mark,
                                     unsigned char index, Unit *unit,
                                     const Matrix *matrix, float *deepest,
                                     Vector *push);
unsigned char unit_segment_mark_touch(Unit *unit, unsigned char index,
                                      const Matrix *matrix,
                                      const MarkSegment *segment,
                                      float *deepest, Vector *push);
int unit_contact_add_stage(Unit *unit, const Vector *point,
                           const Vector *normal, unsigned short surface);
int unit_contact_add_object(Unit *unit, unsigned char index,
                            unsigned char other, unsigned char part,
                            const Vector *point, const Vector *normal,
                            unsigned short surface);
void unit_settle_push_finish(Unit *unit, Vector *push, float length);
void contact_settle_finish(void);

static inline bool unit_carries(unsigned char carrier, unsigned char index)
{
    if (carrier >= UNITS || index >= UNITS) {
        return false;
    }
    Unit *carried = &units[index];
    if (carried->family == UNIT_NO_FAMILY) {
        return false;
    }
    // @hack redundant: carrier cannot be UNIT_NONE
    if (carried->carrier == UNIT_NONE || carrier != carried->carrier) {
        return false;
    }
    if (units[carrier].family == UNIT_NO_FAMILY) {
        return false;
    }
    return true;
}

static inline unsigned char unit_is_pushed_out(Unit *unit)
{
    unsigned char pushed = 0;
    switch (unit->family) {
    case UNIT_CHARACTER:
        pushed = 1;
        break;
    case UNIT_OBJECT:
        if (unit->carrier == UNIT_NONE) {
            pushed = 1;
        }
        break;
    case UNIT_ITEM:
        pushed = item_unit_is_pushed_out(unit);
        break;
    }
    return pushed;
}

Vector touch_points[QUERY_HITS];

unsigned short touch_surfaces[QUERY_HITS];

MarkTrail mark_trails[UNITS];

Vector touch_normals[QUERY_HITS];

// object and part IDs from the last sphere probe
unsigned char touch_objects[QUERY_HITS];
unsigned char touch_parts[QUERY_HITS];

float touch_depths[QUERY_HITS];

void contact_settle_pass(void)
{
    unsigned char listed[UNITS];
    unsigned char count = 0;
    for (unsigned char i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_NO_FAMILY ||
            (contact_off[i] & CONTACT_OFF_SETTLE) ||
            (unit->family == UNIT_CHARACTER &&
             !character_infos[unit->record].solid) ||
            !unit_contact_ops(unit, CONTACT_LIST_SETTLE)) {
            continue;
        }
        listed[count++] = i;
    }
    for (unsigned char j = 0; j < count; j++) {
        unsigned char index = listed[j];
        Unit *unit = &units[index];
        unit_push_out(unit_contact_ops(unit, CONTACT_LIST_SETTLE), index, unit);
        unit_ground_probe(unit, index);
        unit_place_at_column_rest(unit, index);
    }
    contact_settle_finish();
}

// probe distances along the character's local y axis
#define GROUND_PROBE_ABOVE 1.0F
#define GROUND_PROBE_BELOW 5.0F

// characters that cannot act still need the ground information
void unit_ground_probe(Unit *unit, unsigned char index)
{
    Vector above = {0.0F, GROUND_PROBE_ABOVE, 0.0F};
    Vector below = {0.0F, -GROUND_PROBE_BELOW, 0.0F};
    CharacterInfo *info = &character_infos[unit->record];
    if (unit->family != UNIT_CHARACTER) {
        return;
    }
    info->stage_met = 0;
    info->unit_met = 0;
    if (unit->move_class == MOVE_CLASS_ALOFT ||
        (unit->carrier != UNIT_NONE && unit->hung_on == unit->carrier) ||
        unit_can_act(unit)) {
        return;
    }
    matrix_load_at(&info->matrices[0], unit->position);
    Vector from;
    Vector to;
    matrix_current_transform_point(&from.x, &above.x);
    matrix_current_transform_point(&to.x, &below.x);
    Vector ground;
    Vector normal;
    float distance;
    unsigned short surface;
    info->stage_met = probe_segment_stage(unit, &from.x, &to.x, &ground,
                                          &normal, &distance, &surface);
    if (info->stage_met) {
        vector_copy(&info->stage_point, &ground);
        vector_copy(&info->stage_normal, &normal);
        info->stage_distance = distance - above.y;
        info->stage_face = surface;
    }
    info->unit_met = probe_segment_objects_hit(
        unit, index, &from.x, &to.x, &ground, &normal, &distance, &surface);
    if (info->unit_met) {
        vector_copy(&info->unit_point, &ground);
        vector_copy(&info->unit_normal, &normal);
        info->unit_distance = distance - above.y;
        info->unit_face = surface;
    }
}

void unit_place_at_column_rest(Unit *unit, unsigned char index)
{
    CharacterInfo *info = &character_infos[unit->record];
    if (unit->family != UNIT_CHARACTER) {
        return;
    }
    if ((unit->carrier != UNIT_NONE && unit->hung_on == unit->carrier) ||
        !unit_can_act(unit)) {
        return;
    }
    unsigned char part;
    Vector position;
    Vector normal;
    unsigned short surface;
    unsigned char rest =
        unit_column_rest(unit, &part, &position, &normal, &surface);
    if (!rest) {
        return;
    }
    if (rest == PROBE_STAGE) {
        unit_contact_add_stage(unit, &position, &normal, surface);
        info->stage_met = 1;
        vector_copy(&info->stage_point, &position);
        vector_copy(&info->stage_normal, &normal);
        info->stage_distance = 0.0F;
        info->stage_face = surface;
    } else {
        unit_contact_add_object(unit, index, PROBE_OBJECT_INDEX(rest), part,
                                &position, &normal, surface);
        info->unit_met = 1;
        vector_copy(&info->unit_point, &position);
        vector_copy(&info->unit_normal, &normal);
        info->unit_distance = 0.0F;
        info->unit_face = surface;
    }
    vector_copy(&unit->positions[0], &position);
}

// move carried units and character carriers by the same amount. items wait for
// contact_settle_finish. return 1 on contact, 0 otherwise
unsigned char unit_push_out(int *ops, unsigned char index, Unit *unit)
{
    unsigned char touched = 0;
    unsigned char count = 0;
    int *marks = unit_contact_marks(unit, ops, &count);
    if (unit->fresh || !count || scene_current != SCENE_NONE) {
        mark_trail_clear(index);
    }
    unsigned char before = mark_trails[index].marks;
    if (before != count) {
        int low;
        int high;
        if (before < count) {
            low = before;
            high = count;
        } else {
            low = count;
            high = before;
        }
        // @bug memory: starting at low - 1 clears the trail's marks field if
        // low is zero. the next assignment restores it. high above 11 clears
        // past the trail
        for (--low; low < high; ++low) {
            mark_trails[index].counts[low] = 0;
        }
    }
    mark_trails[index].marks = count;
    if (marks) {
        float deepest = 0.0F;
        Vector push = {0.0F};
        touched = unit_marks_touch(unit, index, count, marks, &deepest, &push);
        if (touched && deepest > 0.0F) {
            unit_settle_push_finish(unit, &push, deepest);
            vector_add_all(&unit->positions[0], &unit->positions[0], &push);
        } else {
            // @hack redundant: contact_shifts_finish replaces contact_travel
            // before use
            vector_set(&unit->contact_travel, 0.0F, 0.0F, 0.0F, 1.0F);
        }
        // @bug logic: displacement includes earlier pushes. a character and a
        // carried non-item can pass the first unit's push back to it, moving
        // that unit twice
        vector_subtract_all(&push, &unit->positions[0],
                            &contact_shifts[index].after_push);
        for (int i = 0; i < UNITS; i++) {
            if (unit_carries(index, i) && units[i].family != UNIT_ITEM) {
                vector_add_all(&units[i].positions[0], &units[i].positions[0],
                               &push);
            }
        }
        if (unit_carries(unit->carrier, index)) {
            Unit *carrier = &units[unit->carrier];
            if (carrier->family == UNIT_CHARACTER) {
                vector_add_all(&carrier->positions[0], &carrier->positions[0],
                               &push);
            }
        }
    }
    return touched;
}

// sum the separation vectors and track the deepest overlap. return 1 on
// contact, 0 otherwise
unsigned char unit_marks_touch(Unit *unit, unsigned char index,
                               unsigned char count, int *marks, float *deepest,
                               Vector *push)
{
    unsigned char touched = 0;
    for (unsigned char i = 0; i < count; i++) {
        MarkSphere sphere;
        MarkSegment segment;
        sphere.used = 0;
        segment.used = 0;
        // @bug logic: a capsule or box stalls the cursor. later marks never get
        // tested
        if (*marks == MARK_SPHERE) {
            marks = mark_sphere_read(marks, &sphere);
        } else if (*marks == MARK_SEGMENT) {
            marks = mark_segment_read(marks, &segment);
        }
        // a sphere sweep can move the unit between marks
        matrix_load_at(unit->matrices, unit->position);
        Matrix matrix;
        matrix_copy_inline(&matrix, &matrix_current);
        if (sphere.used) {
            touched |= unit_sphere_mark_touch(&sphere, i, index, unit, &matrix,
                                              deepest, push);
        } else if (segment.used) {
            touched |= unit_segment_mark_touch(unit, index, &matrix, &segment,
                                               deepest, push);
        }
    }
    return touched;
}

// sweep from the saved position. on a hit, move back to the first obstacle
unsigned char unit_sphere_mark_touch(MarkSphere *sphere, unsigned char mark,
                                     unsigned char index, Unit *unit,
                                     const Matrix *matrix, float *deepest,
                                     Vector *push)
{
    unsigned char touched = 0;
    matrix_copy_inline(&matrix_current, matrix);
    if (sphere->part != UNIT_WHOLE) {
        matrix_product(&matrix_current,
                       &unit->matrices[UNIT_OWN_MATRICES + sphere->part],
                       &matrix_current);
    }
    Vector centre;
    point_set(&centre, sphere->centre[0], sphere->centre[1], sphere->centre[2]);
    point_transform_inline(&centre.x, &centre.x, &matrix_current);
    centre.w = mark_radius(index, CONTACT_LIST_SETTLE, sphere->radius_from,
                           sphere->radius_to, sphere->ramp_steps);
    if (centre.w <= 0.0F) {
        return 0;
    }
    unsigned char kept;
    if (mark < MARK_TRAIL_MARKS &&
        (kept = mark_trails[index].counts[mark]) > 0) {
        // @bug logic: indexing places as [age][mark] swaps the dimensions. a
        // sweep can start at the latest position of the mark two slots ahead
        Vector *start = &mark_trails[index].places[--kept][mark];
        Vector from;
        Vector to;
        Vector point;
        Vector normal;
        point_set(&from, start->x, start->y, start->z);
        point_set(&to, centre.x, centre.y, centre.z);
        // @bug logic: the sweep can hit the unit's own attached objects, which
        // the overlap test ignores
        if (probe_segment(unit, &from.x, &to.x, &point, &normal, 0, 0)) {
            Vector back;
            point_set(&back, point.x - to.x, point.y - to.y, point.z - to.z);
            // @hack redundant: the radius is already positive
            if (centre.w > 0.0F) {
                vector_set_length(&back, &back,
                                  vector_length(&back) + centre.w);
            }
            float length = vector_length(&back);
            float along = vector_dot(&normal, &back);
            // the bounds force any nonzero projection to length or -length.
            // length already includes the radius and the scale adds it again
            if (0.0F != along) {
                float squared = length * length;
                along = squared / along;
            }
            if (along > length) {
                along = length;
            } else if (along < -length) {
                along = -length;
            }
            vector_scale(&back, &normal, along + centre.w);
            vector_add_all(&unit->positions[0], &unit->positions[0], &back);
            vector_add_all(&centre, &centre, &back);
        }
    }
    // @bug memory: the twelfth mark writes its count past the trail. the
    // fifteenth writes its older sample past places
    if (mark_trails[index].counts[mark] == 0) {
        mark_trails[index].counts[mark] = 1;
        mark_trails[index].places[0][mark] = centre;
    } else {
        mark_trails[index].counts[mark] = MARK_TRAIL_PLACES;
        mark_trails[index].places[1][mark] = mark_trails[index].places[0][mark];
        mark_trails[index].places[0][mark] = centre;
    }
    int count =
        probe_sphere_stage_all(unit, &centre.x, touch_points, touch_normals,
                               touch_depths, touch_surfaces);
    if (count > 0) {
        int i = 0;
        do {
            if (unit_contact_add_stage(unit, &touch_points[i],
                                       &touch_normals[i], touch_surfaces[i])) {
                if (unit_is_pushed_out(unit)) {
                    if (touch_depths[i] > *deepest) {
                        *deepest = touch_depths[i];
                    }
                    if (0.0F != touch_normals[i].x ||
                        0.0F != touch_normals[i].y ||
                        0.0F != touch_normals[i].z) {
                        vector_set_length(&touch_normals[i], &touch_normals[i],
                                          touch_depths[i]);
                    }
                    vector_add_all(push, push, &touch_normals[i]);
                }
                touched = 1;
            }
        } while (++i < count);
    }
    count = probe_sphere_objects_all(unit, index, &centre.x, touch_objects,
                                     touch_parts, touch_points, touch_normals,
                                     touch_depths, touch_surfaces);
    if (count > 0) {
        int i = 0;
        do {
            if (index != units[touch_objects[i]].carrier &&
                unit_contact_add_object(unit, index, touch_objects[i],
                                        touch_parts[i], &touch_points[i],
                                        &touch_normals[i], touch_surfaces[i])) {
                if (unit_is_pushed_out(unit)) {
                    if (touch_depths[i] > *deepest) {
                        *deepest = touch_depths[i];
                    }
                    if (0.0F != touch_normals[i].x ||
                        0.0F != touch_normals[i].y ||
                        0.0F != touch_normals[i].z) {
                        vector_set_length(&touch_normals[i], &touch_normals[i],
                                          touch_depths[i]);
                    }
                    vector_add_all(push, push, &touch_normals[i]);
                }
                touched = 1;
            }
        } while (++i < count);
    }
    return touched;
}

// push back from the segment's endpoint to the hit
unsigned char unit_segment_mark_touch(Unit *unit, unsigned char index,
                                      const Matrix *matrix,
                                      const MarkSegment *segment,
                                      float *deepest, Vector *push)
{
    Vector from;
    Vector to;
    Vector point;
    Vector normal;
    Vector back;
    unsigned char touched = 0;
    if (segment->is_travel) {
        vector_copy(&to, &unit->positions[0]);
        // @hack redundant: both branches set unused w components
        to.w = 1.0F;
        point_set(&from, to.x - unit->velocity[0], to.y - unit->velocity[1],
                  to.z - unit->velocity[2]);
    } else {
        matrix_copy_inline(&matrix_current, matrix);
        if (segment->part != UNIT_WHOLE) {
            matrix_product(&matrix_current,
                           &unit->matrices[UNIT_OWN_MATRICES + segment->part],
                           &matrix_current);
        }
        point_transform_inline(&from.x, &segment->start.x, &matrix_current);
        point_transform_inline(&to.x, &segment->end.x, &matrix_current);
        from.w = 1.0F;
        to.w = 1.0F;
    }
    unsigned short surface;
    if (probe_segment_stage(unit, &from.x, &to.x, &point, &normal, 0,
                            &surface) &&
        unit_contact_add_stage(unit, &point, &normal, surface)) {
        if (unit_is_pushed_out(unit)) {
            float depth = vector_distance(&point, &to);
            if (depth > *deepest) {
                *deepest = depth;
            }
            point_set(&back, point.x - to.x, point.y - to.y, point.z - to.z);
            vector_add_all(push, push, &back);
        }
        touched = 1;
    }
    unsigned char part;
    int met = probe_segment_object_part(unit, index, &from.x, &to.x, &part,
                                        &point, &normal, 0, &surface);
    if (met && index != units[PROBE_OBJECT_INDEX(met)].carrier &&
        unit_contact_add_object(unit, index, PROBE_OBJECT_INDEX(met), part,
                                &point, &normal, surface)) {
        if (unit_is_pushed_out(unit)) {
            float depth = vector_distance(&point, &to);
            if (depth > *deepest) {
                *deepest = depth;
            }
            point_set(&back, point.x - to.x, point.y - to.y, point.z - to.z);
            vector_add_all(push, push, &back);
        }
        touched = 1;
    }
    return touched;
}

// a full point list still returns success
int unit_contact_add_stage(Unit *unit, const Vector *point,
                           const Vector *normal, unsigned short surface)
{
    UnitContacts *contacts = &unit->contacts[0];
    unsigned short word = surface;
    for (int i = 0; i < CONTACT_POINTS; i++) {
        if (!contacts->points[i].used) {
            contacts->points[i].used = 1;
            contacts->points[i].other = CONTACT_STAGE;
            contacts->points[i].part = UNIT_WHOLE;
            contacts->points[i].surface = word;
            vector_copy(&contacts->points[i].point, point);
            vector_copy(&contacts->points[i].normal, normal);
            break;
        }
    }
    return 1;
}

// record the point and both sides of the pair if space permits. always return 1
int unit_contact_add_object(Unit *unit, unsigned char index,
                            unsigned char other, unsigned char part,
                            const Vector *point, const Vector *normal,
                            unsigned short surface)
{
    Unit *object = &units[other];
    UnitContacts *contacts = &unit->contacts[0];
    unsigned short word = surface;
    for (int i = 0; i < CONTACT_POINTS; i++) {
        if (!contacts->points[i].used) {
            contacts->points[i].used = 1;
            contacts->points[i].other = other;
            contacts->points[i].part = part;
            contacts->points[i].surface = word;
            vector_copy(&contacts->points[i].point, point);
            vector_copy(&contacts->points[i].normal, normal);
            break;
        }
    }
    for (int i = 0; i < CONTACT_PAIRS; i++) {
        if (contacts->pairs[i].used == 1 && other == contacts->pairs[i].other) {
            break;
        }
        if (contacts->pairs[i].used == 0) {
            contacts->pairs[i].used = 1;
            contacts->pairs[i].other = other;
            contacts->pairs[i].other_part = part;
            contacts->pairs[i].own_part = UNIT_WHOLE;
            vector_copy(&contacts->pairs[i].direction, normal);
            break;
        }
    }
    UnitContacts *theirs = &object->contacts[0];
    for (int i = 0; i < CONTACT_PAIRS; i++) {
        if (theirs->pairs[i].used == 1 && index == theirs->pairs[i].other) {
            break;
        }
        if (theirs->pairs[i].used == 0) {
            theirs->pairs[i].used = 1;
            theirs->pairs[i].other = index;
            theirs->pairs[i].other_part = UNIT_WHOLE;
            theirs->pairs[i].own_part = part;
            vector_scale(&theirs->pairs[i].direction, normal, -1.0F);
            break;
        }
    }
    return 1;
}

// threshold for a push within about 75 degrees of the reverse path
#define PUSH_OPPOSES_COSINE 0.25F

#define WORK_REVERSE 0 // reversed unit push
#define WORK_DIRECTION 1 // normalized path
#define WORK_PATH 2

// during a ground strike, redirect an opposing push back along the character's
// path since the previous step
void unit_settle_push_finish(Unit *unit, Vector *push, float length)
{
    if (0.0F == push->x && 0.0F == push->y && 0.0F == push->z) {
        push->x = 0.0F;
        push->y = 0.0F;
        push->z = 0.0F;
        push->w = 1.0F;
    } else {
        vector_set_length(push, push, length);
    }
    if (unit->family != UNIT_CHARACTER ||
        unit->move_class != MOVE_CLASS_GROUND ||
        unit->move_subclass != MOVE_SUBCLASS_STRIKE) {
        return;
    }
    Vector work[3];
    work[WORK_REVERSE].x = -push->x;
    work[WORK_REVERSE].y = -push->y;
    work[WORK_REVERSE].z = -push->z;
    work[WORK_REVERSE].w = 1.0F;
    // @hack redundant: vector_normalize also checks the length
    if (!(0.0F == push->x && 0.0F == push->y && 0.0F == push->z)) {
        vector_normalize(&work[WORK_REVERSE], &work[WORK_REVERSE]);
        work[WORK_REVERSE].w = 1.0F;
    }
    work[WORK_PATH].x = unit->position[0] - unit->position_before[0];
    work[WORK_PATH].y = unit->position[1] - unit->position_before[1];
    work[WORK_PATH].z = unit->position[2] - unit->position_before[2];
    work[WORK_PATH].w = 1.0F;
    if (0.0F == work[WORK_PATH].x && 0.0F == work[WORK_PATH].y &&
        0.0F == work[WORK_PATH].z) {
        work[WORK_DIRECTION].x = 0.0F;
        work[WORK_DIRECTION].y = 0.0F;
        work[WORK_DIRECTION].z = 0.0F;
    } else {
        vector_normalize(&work[WORK_DIRECTION], &work[WORK_PATH]);
    }
    work[WORK_DIRECTION].w = 1.0F;
    float cosine =
        vector_dot_inline(&work[WORK_DIRECTION], &work[WORK_REVERSE]);
    if (cosine > PUSH_OPPOSES_COSINE) {
        float push_length = vector_length(push);
        float path_length = vector_length(&work[WORK_PATH]);
        float longer = path_length;
        // distance back along the path needed to clear the obstacle
        float pull = push_length / cosine;
        if (push_length > path_length) {
            longer = push_length;
        }
        // @hack spelling: the negated comparison accepts NaN
        if (!(0.0F > pull)) {
            if (pull > longer) {
                pull = longer;
            }
            if (pull > 0.0F) {
                vector_set_length(push, &work[WORK_PATH], -pull);
                return;
            }
        }
        push->x = 0.0F;
        push->y = 0.0F;
        push->z = 0.0F;
        push->w = 1.0F;
    }
}

void unit_place_at_rest(unsigned char index)
{
    Unit *unit = &units[index];
    if (unit_contact_ops(unit, CONTACT_LIST_SETTLE)) {
        unit_ground_probe(unit, index);
        unit_place_at_column_rest(unit, index);
    }
}

// record displacement and place carried items. the ground check covers every
// character, even those contact_settle_pass skipped. settled ones can record
// another contact point here
void contact_settle_finish(void)
{
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_NO_FAMILY) {
            continue;
        }
        unit_ground_probe(unit, i);
        unit_place_at_column_rest(unit, i);
        ContactShift *shift = &contact_shifts[i];
        vector_subtract_all(&shift->settled, &unit->positions[0],
                            &shift->after_push);
        unit_part_points_update(unit);
        for (int j = 0; j < UNITS; j++) {
            if (units[j].family == UNIT_ITEM && unit_carries(i, j)) {
                item_unit_follow_carrier(j);
            }
        }
    }
}
