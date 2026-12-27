// each mark on the second unit tests against the first unit's marks. boxes can
// register a hit but never push the units apart

#include "collision/box.h"
#include "contact/contact.h"
#include "contact/mark.h"
#include "math/angle.h"
#include "math/box.h"
#include "math/geometry.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "unit/unit.h"

#define NEAR_ZERO 0.001F

// spheres and capsules use the list age to compute their radius. at zero radius
// they hit nothing. a travel segment follows the unit's movement
//
// meet and push are optional. push moves the second mark out of the first by
// the depth of overlap. boxes can register hits but never push, and two boxes
// never collide
bool mark_sphere_hits_sphere(
    MarkSphere *sphere, MarkSphere *other, unsigned char sphere_list,
    unsigned char sphere_index, const Matrix *sphere_matrices,
    const Matrix *sphere_matrix, unsigned char other_list,
    unsigned char other_index, const Matrix *other_matrices,
    const Matrix *other_matrix, Vector *meet, Vector *push);
bool mark_sphere_hits_capsule(
    MarkSphere *sphere, MarkCapsule *capsule, unsigned char sphere_list,
    unsigned char sphere_index, const Matrix *sphere_matrices,
    const Matrix *sphere_matrix, unsigned char capsule_list,
    unsigned char capsule_index, const Matrix *capsule_matrices,
    const Matrix *capsule_matrix, Vector *meet, Vector *push);
bool mark_sphere_hits_segment(MarkSphere *sphere, Unit *unit,
                              unsigned char sphere_list,
                              unsigned char sphere_index,
                              const Matrix *sphere_matrices,
                              const Matrix *sphere_matrix,
                              const Matrix *segment_matrix,
                              MarkSegment *segment, Vector *meet, Vector *push);
bool mark_sphere_hits_box(MarkSphere *sphere, MarkBox *box,
                          unsigned char sphere_list, unsigned char sphere_index,
                          const Matrix *sphere_matrices,
                          const Matrix *sphere_matrix,
                          const Matrix *box_matrices, const Matrix *box_matrix,
                          Vector *meet, Vector *push);
bool mark_capsule_hits_capsule(
    MarkCapsule *capsule, MarkCapsule *other, unsigned char capsule_list,
    unsigned char capsule_index, const Matrix *capsule_matrices,
    const Matrix *capsule_matrix, unsigned char other_list,
    unsigned char other_index, const Matrix *other_matrices,
    const Matrix *other_matrix, Vector *meet, Vector *push);
bool mark_capsule_hits_segment(
    MarkCapsule *capsule, Unit *unit, unsigned char capsule_list,
    unsigned char capsule_index, const Matrix *capsule_matrices,
    const Matrix *capsule_matrix, const Matrix *segment_matrix,
    MarkSegment *segment, Vector *meet, Vector *push);
bool mark_capsule_hits_box(MarkCapsule *capsule, MarkBox *box,
                           unsigned char capsule_list,
                           unsigned char capsule_index,
                           const Matrix *capsule_matrices,
                           const Matrix *capsule_matrix,
                           const Matrix *box_matrices, const Matrix *box_matrix,
                           Vector *meet, Vector *push);
bool mark_segment_hits_segment(Unit *unit, Unit *other_unit,
                               const Matrix *segment_matrix,
                               MarkSegment *segment, const Matrix *other_matrix,
                               MarkSegment *other, Vector *meet, Vector *push);
bool mark_segment_hits_box(MarkSegment *segment, MarkBox *box,
                           const Matrix *segment_matrices,
                           const Matrix *segment_matrix,
                           const Matrix *box_matrices, const Matrix *box_matrix,
                           Vector *meet, Vector *push);
// both spheres carry their radii in w. distance is centre to centre

// push b out of a and store the depth in w. use the x axis when the centres are
// too close to give a direction
void sphere_overlap_push(Vector *out, const Vector *a, const Vector *b,
                         float distance);
// divide the line between centres in proportion to the radii and set w to 1. if
// either sphere contains the other's centre, use a's centre. for centre
// distances below NEAR_ZERO, use the midpoint and preserve w
void sphere_meeting_point(Vector *out, const Vector *a, const Vector *b,
                          float distance);
inline void sphere_overlap_push_inline(Vector *out, const Vector *a,
                                       const Vector *b, float distance)
{
    if (distance < NEAR_ZERO && distance > -NEAR_ZERO) {
        out->w = a->w + b->w;
        float overlap = out->w;
        out->x = overlap;
        out->y = 0.0F * overlap;
        out->z = 0.0F * overlap;
        return;
    }
    float overlap = a->w + b->w - distance;
    out->w = overlap;
    float scale = overlap / distance;
    out->x = (b->x - a->x) * scale;
    out->y = (b->y - a->y) * scale;
    out->z = (b->z - a->z) * scale;
}
static inline void push_reverse(Vector *push)
{
    push->x = -push->x;
    push->y = -push->y;
    push->z = -push->z;
}

bool contact_marks_meet(unsigned char first_list, unsigned char first_index,
                        Unit *first, int *first_ops, unsigned char *first_part,
                        unsigned char second_list, unsigned char second_index,
                        Unit *second, int *second_ops,
                        unsigned char *second_part, Vector *meet, Vector *push)
{
    unsigned char first_mark_part = UNIT_WHOLE, second_mark_part = UNIT_WHOLE;
    bool any = false, hit = false;
    unsigned char second_count = 0, first_count = 0;
    if (push) {
        vector_set(push, 0.0F, 0.0F, 0.0F, 1.0F);
    }
    int *second_run = unit_contact_marks(second, second_ops, &second_count);
    int *first_run = unit_contact_marks(first, first_ops, &first_count);
    if (first_run && first_list == CONTACT_LIST_STRIKE) {
        if (first->family != UNIT_ITEM) {
            first_run = 0;
        }
        if (first->move_subclass == ITEM_SUBCLASS_NO_STRIKE) {
            first_run = 0;
        }
    }
    if (second_run && first_run) {
        int *second_mark = second_run;
        __declspec(align(16)) Matrix first_matrix;
        __declspec(align(16)) Matrix second_matrix;
        for (unsigned char j = 0; j < second_count; j++) {
            MarkSphere second_sphere;
            MarkCapsule second_capsule;
            MarkSegment second_segment;
            MarkBox second_box;
            second_sphere.used = 0;
            second_capsule.used = 0;
            second_segment.used = 0;
            second_box.used = 0;
            if (*second_mark == MARK_SPHERE) {
                second_mark = mark_sphere_read(second_mark, &second_sphere);
            } else if (*second_mark == MARK_CAPSULE) {
                second_mark = mark_capsule_read(second_mark, &second_capsule);
            } else if (*second_mark == MARK_SEGMENT) {
                second_mark = mark_segment_read(second_mark, &second_segment);
            } else if (*second_mark == MARK_BOX) {
                second_mark = mark_box_read(second_mark, &second_box);
            }
            matrix_load_at(second->matrices, second->position);
            matrix_current_get(&second_matrix);
            int *first_mark = first_run;
            Vector pair_push;
            for (unsigned char i = 0; i < first_count; i++) {
                MarkSphere first_sphere;
                MarkCapsule first_capsule;
                MarkSegment first_segment;
                MarkBox first_box;
                first_sphere.used = 0;
                first_capsule.used = 0;
                first_segment.used = 0;
                first_box.used = 0;
                if (*first_mark == MARK_SPHERE) {
                    first_mark = mark_sphere_read(first_mark, &first_sphere);
                } else if (*first_mark == MARK_CAPSULE) {
                    first_mark = mark_capsule_read(first_mark, &first_capsule);
                } else if (*first_mark == MARK_SEGMENT) {
                    first_mark = mark_segment_read(first_mark, &first_segment);
                } else if (*first_mark == MARK_BOX) {
                    first_mark = mark_box_read(first_mark, &first_box);
                }
                matrix_load_at(first->matrices, first->position);
                matrix_current_get(&first_matrix);
                // swapping the arguments reverses the push. flip it back so it
                // always moves second away from first
                if (first_sphere.used && second_sphere.used) {
                    hit = mark_sphere_hits_sphere(
                        &first_sphere, &second_sphere, first_list, first_index,
                        first->matrices, &first_matrix, second_list,
                        second_index, second->matrices, &second_matrix, meet,
                        &pair_push);
                    first_mark_part = first_sphere.part;
                    second_mark_part = second_sphere.part;
                } else if (first_sphere.used && second_capsule.used) {
                    hit = mark_sphere_hits_capsule(
                        &first_sphere, &second_capsule, first_list, first_index,
                        first->matrices, &first_matrix, second_list,
                        second_index, second->matrices, &second_matrix, meet,
                        &pair_push);
                    first_mark_part = first_sphere.part;
                    second_mark_part = second_capsule.part;
                } else if (first_sphere.used && second_segment.used) {
                    hit = mark_sphere_hits_segment(
                        &first_sphere, second, first_list, first_index,
                        first->matrices, &first_matrix, &second_matrix,
                        &second_segment, meet, &pair_push);
                    first_mark_part = first_sphere.part;
                    second_mark_part = second_segment.part;
                } else if (first_sphere.used && second_box.used) {
                    hit = mark_sphere_hits_box(
                        &first_sphere, &second_box, first_list, first_index,
                        first->matrices, &first_matrix, second->matrices,
                        &second_matrix, meet, &pair_push);
                    first_mark_part = first_sphere.part;
                    second_mark_part = second_box.part;
                } else if (first_capsule.used && second_sphere.used) {
                    hit = mark_sphere_hits_capsule(
                        &second_sphere, &first_capsule, second_list,
                        second_index, second->matrices, &second_matrix,
                        first_list, first_index, first->matrices, &first_matrix,
                        meet, &pair_push);
                    push_reverse(&pair_push);
                    first_mark_part = first_capsule.part;
                    second_mark_part = second_sphere.part;
                } else if (first_capsule.used && second_capsule.used) {
                    hit = mark_capsule_hits_capsule(
                        &first_capsule, &second_capsule, first_list,
                        first_index, first->matrices, &first_matrix,
                        second_list, second_index, second->matrices,
                        &second_matrix, meet, &pair_push);
                    first_mark_part = first_capsule.part;
                    second_mark_part = second_capsule.part;
                } else if (first_capsule.used && second_segment.used) {
                    hit = mark_capsule_hits_segment(
                        &first_capsule, second, first_list, first_index,
                        first->matrices, &first_matrix, &second_matrix,
                        &second_segment, meet, &pair_push);
                    first_mark_part = first_capsule.part;
                    second_mark_part = second_segment.part;
                } else if (first_capsule.used && second_box.used) {
                    hit = mark_capsule_hits_box(
                        &first_capsule, &second_box, first_list, first_index,
                        first->matrices, &first_matrix, second->matrices,
                        &second_matrix, meet, &pair_push);
                    first_mark_part = first_capsule.part;
                    second_mark_part = second_box.part;
                } else if (first_segment.used && second_sphere.used) {
                    hit = mark_sphere_hits_segment(
                        &second_sphere, first, second_list, second_index,
                        second->matrices, &second_matrix, &first_matrix,
                        &first_segment, meet, &pair_push);
                    push_reverse(&pair_push);
                    first_mark_part = first_segment.part;
                    second_mark_part = second_sphere.part;
                } else if (first_segment.used && second_capsule.used) {
                    hit = mark_capsule_hits_segment(
                        &second_capsule, first, second_list, second_index,
                        second->matrices, &second_matrix, &first_matrix,
                        &first_segment, meet, &pair_push);
                    push_reverse(&pair_push);
                    first_mark_part = first_segment.part;
                    second_mark_part = second_capsule.part;
                } else if (first_segment.used && second_segment.used) {
                    hit = mark_segment_hits_segment(
                        first, second, &first_matrix, &first_segment,
                        &second_matrix, &second_segment, meet, &pair_push);
                    first_mark_part = first_segment.part;
                    second_mark_part = second_segment.part;
                } else if (first_segment.used && second_box.used) {
                    hit = mark_segment_hits_box(
                        &first_segment, &second_box, first->matrices,
                        &first_matrix, second->matrices, &second_matrix, meet,
                        &pair_push);
                    first_mark_part = first_segment.part;
                    second_mark_part = second_box.part;
                } else if (first_box.used && second_sphere.used) {
                    hit = mark_sphere_hits_box(
                        &second_sphere, &first_box, second_list, second_index,
                        second->matrices, &second_matrix, first->matrices,
                        &first_matrix, meet, &pair_push);
                    push_reverse(&pair_push);
                    first_mark_part = first_box.part;
                    second_mark_part = second_sphere.part;
                } else if (first_box.used && second_capsule.used) {
                    hit = mark_capsule_hits_box(
                        &second_capsule, &first_box, second_list, second_index,
                        second->matrices, &second_matrix, first->matrices,
                        &first_matrix, meet, &pair_push);
                    push_reverse(&pair_push);
                    first_mark_part = first_box.part;
                    second_mark_part = second_capsule.part;
                } else if (first_box.used && second_segment.used) {
                    hit = mark_segment_hits_box(
                        &second_segment, &first_box, second->matrices,
                        &second_matrix, first->matrices, &first_matrix, meet,
                        &pair_push);
                    push_reverse(&pair_push);
                    first_mark_part = first_box.part;
                    second_mark_part = second_segment.part;
                } else if (first_box.used && second_box.used) {
                    hit = false;
                }
                if (hit) {
                    // add the push directions, then set the sum's length to the
                    // deepest overlap so far
                    any |= hit;
                    if (first_part) {
                        *first_part = first_mark_part;
                    }
                    if (second_part) {
                        *second_part = second_mark_part;
                    }
                    if (!push) {
                        break;
                    }
                    float length = vector_length(&pair_push);
                    float longest = vector_length(push);
                    if (longest > length) {
                        length = longest;
                    }
                    vector_add_all(push, push, &pair_push);
                    vector_set_length(push, push, length);
                }
            }
        }
    }
    return any;
}

bool mark_sphere_hits_sphere(
    MarkSphere *sphere, MarkSphere *other, unsigned char sphere_list,
    unsigned char sphere_index, const Matrix *sphere_matrices,
    const Matrix *sphere_matrix, unsigned char other_list,
    unsigned char other_index, const Matrix *other_matrices,
    const Matrix *other_matrix, Vector *meet, Vector *push)
{
    bool hit = false;
    matrix_load(sphere_matrix);
    if (sphere->part != UNIT_WHOLE) {
        matrix_multiply(&sphere_matrices[UNIT_OWN_MATRICES + sphere->part]);
    }
    Vector centre;
    point_set(&centre, sphere->centre[0], sphere->centre[1], sphere->centre[2]);
    point_transform_inline(&centre.x, &centre.x, &matrix_current);
    centre.w = mark_radius(sphere_index, sphere_list, sphere->radius_from,
                           sphere->radius_to, sphere->ramp_steps);
    if (centre.w <= 0.0F) {
        return false;
    }
    matrix_load(other_matrix);
    if (other->part != UNIT_WHOLE) {
        matrix_multiply(&other_matrices[UNIT_OWN_MATRICES + other->part]);
    }
    Vector other_centre;
    point_set(&other_centre, other->centre[0], other->centre[1],
              other->centre[2]);
    point_transform_inline(&other_centre.x, &other_centre.x, &matrix_current);
    other_centre.w = mark_radius(other_index, other_list, other->radius_from,
                                 other->radius_to, other->ramp_steps);
    if (other_centre.w <= 0.0F) {
        return false;
    }
    // reject separation on any axis before computing distance
    float reach = other_centre.w + centre.w;
    if (ABS(centre.x - other_centre.x) > reach) {
        return false;
    }
    if (ABS(centre.z - other_centre.z) > reach) {
        return false;
    }
    if (ABS(centre.y - other_centre.y) > reach) {
        return false;
    }
    float distance = vector_distance(&centre, &other_centre);
    if (other_centre.w + centre.w >= distance) {
        hit = true;
        if (meet) {
            sphere_meeting_point(meet, &centre, &other_centre, distance);
        }
        if (push) {
            sphere_overlap_push(push, &centre, &other_centre, distance);
        }
    }
    return hit;
}

bool mark_sphere_hits_capsule(
    MarkSphere *sphere, MarkCapsule *capsule, unsigned char sphere_list,
    unsigned char sphere_index, const Matrix *sphere_matrices,
    const Matrix *sphere_matrix, unsigned char capsule_list,
    unsigned char capsule_index, const Matrix *capsule_matrices,
    const Matrix *capsule_matrix, Vector *meet, Vector *push)
{
    bool hit = false;
    matrix_load(sphere_matrix);
    if (sphere->part != UNIT_WHOLE) {
        matrix_multiply(&sphere_matrices[UNIT_OWN_MATRICES + sphere->part]);
    }
    Vector centre;
    point_set(&centre, sphere->centre[0], sphere->centre[1], sphere->centre[2]);
    point_transform_inline(&centre.x, &centre.x, &matrix_current);
    centre.w = mark_radius(sphere_index, sphere_list, sphere->radius_from,
                           sphere->radius_to, sphere->ramp_steps);
    if (centre.w <= 0.0F) {
        return false;
    }
    Vector start;
    point_set(&start, capsule->start[0], capsule->start[1], capsule->start[2]);
    Vector end;
    point_set(&end, capsule->end[0], capsule->end[1], capsule->end[2]);
    matrix_load(capsule_matrix);
    if (capsule->part != UNIT_WHOLE) {
        matrix_multiply(&capsule_matrices[UNIT_OWN_MATRICES + capsule->part]);
    }
    point_transform_inline(&start.x, &start.x, &matrix_current);
    point_transform_inline(&end.x, &end.x, &matrix_current);
    float radius =
        mark_radius(capsule_index, capsule_list, capsule->radius_from,
                    capsule->radius_to, capsule->ramp_steps);
    start.w = radius;
    // @hack redundant: unused end.w
    end.w = radius;
    if (radius <= 0.0F) {
        return false;
    }
    Vector nearest;
    float distance = SegmentProjection<Vector>::segment_nearest(&centre, &start,
                                                                &end, &nearest);
    if (start.w + centre.w >= distance) {
        hit = true;
        nearest.w = start.w;
        if (meet) {
            sphere_meeting_point(meet, &centre, &nearest, distance);
        }
        if (push) {
            sphere_overlap_push_inline(push, &centre, &nearest, distance);
        }
    }
    return hit;
}

bool mark_sphere_hits_segment(MarkSphere *sphere, Unit *unit,
                              unsigned char sphere_list,
                              unsigned char sphere_index,
                              const Matrix *sphere_matrices,
                              const Matrix *sphere_matrix,
                              const Matrix *segment_matrix,
                              MarkSegment *segment, Vector *meet, Vector *push)
{
    bool hit = false;
    matrix_load(sphere_matrix);
    if (sphere->part != UNIT_WHOLE) {
        matrix_multiply(&sphere_matrices[UNIT_OWN_MATRICES + sphere->part]);
    }
    Vector centre;
    point_set(&centre, sphere->centre[0], sphere->centre[1], sphere->centre[2]);
    point_transform_inline(&centre.x, &centre.x, &matrix_current);
    centre.w = mark_radius(sphere_index, sphere_list, sphere->radius_from,
                           sphere->radius_to, sphere->ramp_steps);
    if (centre.w <= 0.0F) {
        return false;
    }
    Vector start;
    Vector end;
    // @hack redundant: both branches write an unused end.w
    if (segment->is_travel) {
        vector_copy(&end, &unit->positions[0]);
        end.w = 0.0F;
        start.x = end.x - unit->velocity[0];
        start.y = end.y - unit->velocity[1];
        start.z = end.z - unit->velocity[2];
        start.w = 0.0F;
    } else {
        matrix_load(segment_matrix);
        if (segment->part != UNIT_WHOLE) {
            matrix_multiply(&unit->matrices[UNIT_OWN_MATRICES + segment->part]);
        }
        point_transform_inline(&start.x, &segment->start.x, &matrix_current);
        point_transform_inline(&end.x, &segment->end.x, &matrix_current);
        start.w = 0.0F;
        end.w = 0.0F;
    }
    Vector nearest;
    float distance = SegmentProjection<Vector>::segment_nearest(&centre, &start,
                                                                &end, &nearest);
    if (start.w + centre.w >= distance) {
        hit = true;
        nearest.w = start.w;
        if (meet) {
            sphere_meeting_point(meet, &centre, &nearest, distance);
        }
        if (push) {
            sphere_overlap_push_inline(push, &centre, &nearest, distance);
        }
    }
    return hit;
}

bool mark_sphere_hits_box(MarkSphere *sphere, MarkBox *box,
                          unsigned char sphere_list, unsigned char sphere_index,
                          const Matrix *sphere_matrices,
                          const Matrix *sphere_matrix,
                          const Matrix *box_matrices, const Matrix *box_matrix,
                          Vector *meet, Vector *push)
{
    bool hit = false;
    matrix_load(sphere_matrix);
    if (sphere->part != UNIT_WHOLE) {
        matrix_multiply(&sphere_matrices[UNIT_OWN_MATRICES + sphere->part]);
    }
    Vector centre;
    point_set(&centre, sphere->centre[0], sphere->centre[1], sphere->centre[2]);
    point_transform_inline(&centre.x, &centre.x, &matrix_current);
    matrix_load(box_matrix);
    if (box->part != UNIT_WHOLE) {
        matrix_multiply(&box_matrices[UNIT_OWN_MATRICES + box->part]);
    }
    // test against axis-aligned faces in box coordinates. the matrix turned
    // maps the contact point back into world space
    matrix_rotate_y(angle_from_degrees_by_reciprocal(box->angles[1]));
    matrix_rotate_x(angle_from_degrees_by_reciprocal(box->angles[0]));
    matrix_rotate_z(angle_from_degrees_by_reciprocal(box->angles[2]));
    __declspec(align(16)) Matrix turned;
    matrix_current_get(&turned);
    matrix_invert_rigid();
    point_transform_inline(&centre.x, &centre.x, &matrix_current);
    centre.w = mark_radius(sphere_index, sphere_list, sphere->radius_from,
                           sphere->radius_to, sphere->ramp_steps);
    if (centre.w <= 0.0F) {
        return false;
    }
    // @hack redundant: corner.w and size.w go unused
    AxisBox aligned;
    aligned.corner.x = box->corner[0];
    aligned.corner.y = box->corner[1];
    aligned.corner.z = box->corner[2];
    aligned.corner.w = 1.0F;
    aligned.size.x = box->size[0];
    aligned.size.y = box->size[1];
    aligned.size.z = box->size[2];
    aligned.size.w = 1.0F;
    if (box_touches_sphere(&aligned, &centre)) {
        hit = true;
        if (meet) {
            point_set(meet, centre.x, centre.y, centre.z);
            box_nearest(&aligned, meet, meet);
            matrix_load(&turned);
            matrix_current_transform_point_in_place(&meet->x);
        }
        if (push) {
            vector_set(push, 0.0F, 0.0F, 0.0F, 1.0F);
        }
    }
    return hit;
}

bool mark_capsule_hits_capsule(
    MarkCapsule *capsule, MarkCapsule *other, unsigned char capsule_list,
    unsigned char capsule_index, const Matrix *capsule_matrices,
    const Matrix *capsule_matrix, unsigned char other_list,
    unsigned char other_index, const Matrix *other_matrices,
    const Matrix *other_matrix, Vector *meet, Vector *push)
{
    bool hit = false;
    Vector start;
    point_set(&start, capsule->start[0], capsule->start[1], capsule->start[2]);
    Vector end;
    point_set(&end, capsule->end[0], capsule->end[1], capsule->end[2]);
    matrix_load(capsule_matrix);
    if (capsule->part != UNIT_WHOLE) {
        matrix_multiply(&capsule_matrices[UNIT_OWN_MATRICES + capsule->part]);
    }
    point_transform_inline(&start.x, &start.x, &matrix_current);
    point_transform_inline(&end.x, &end.x, &matrix_current);
    float radius =
        mark_radius(capsule_index, capsule_list, capsule->radius_from,
                    capsule->radius_to, capsule->ramp_steps);
    start.w = radius;
    // @hack redundant: end.w and other_end.w go unused
    end.w = radius;
    if (radius <= 0.0F) {
        return false;
    }
    Vector other_start;
    point_set(&other_start, other->start[0], other->start[1], other->start[2]);
    Vector other_end;
    point_set(&other_end, other->end[0], other->end[1], other->end[2]);
    matrix_load(other_matrix);
    if (other->part != UNIT_WHOLE) {
        matrix_multiply(&other_matrices[UNIT_OWN_MATRICES + other->part]);
    }
    point_transform_inline(&other_start.x, &other_start.x, &matrix_current);
    point_transform_inline(&other_end.x, &other_end.x, &matrix_current);
    float other_radius =
        mark_radius(other_index, other_list, other->radius_from,
                    other->radius_to, other->ramp_steps);
    other_start.w = other_radius;
    other_end.w = other_radius;
    if (other_radius <= 0.0F) {
        return false;
    }
    Vector on_capsule;
    Vector on_other;
    float distance = segments_nearest(&start, &end, &other_start, &other_end,
                                      &on_capsule, &on_other);
    if (start.w + other_start.w >= distance) {
        hit = true;
        on_capsule.w = start.w;
        on_other.w = other_start.w;
        if (meet) {
            sphere_meeting_point(meet, &on_capsule, &on_other, distance);
        }
        if (push) {
            sphere_overlap_push_inline(push, &on_capsule, &on_other, distance);
        }
    }
    return hit;
}

bool mark_capsule_hits_segment(MarkCapsule *capsule, Unit *unit,
                               unsigned char capsule_list,
                               unsigned char capsule_index,
                               const Matrix *capsule_matrices,
                               const Matrix *capsule_matrix,
                               const Matrix *segment_matrix,
                               MarkSegment *segment, Vector *meet, Vector *push)
{
    bool hit = false;
    Vector start;
    point_set(&start, capsule->start[0], capsule->start[1], capsule->start[2]);
    Vector end;
    point_set(&end, capsule->end[0], capsule->end[1], capsule->end[2]);
    matrix_load(capsule_matrix);
    if (capsule->part != UNIT_WHOLE) {
        matrix_multiply(&capsule_matrices[UNIT_OWN_MATRICES + capsule->part]);
    }
    point_transform_inline(&start.x, &start.x, &matrix_current);
    point_transform_inline(&end.x, &end.x, &matrix_current);
    float radius =
        mark_radius(capsule_index, capsule_list, capsule->radius_from,
                    capsule->radius_to, capsule->ramp_steps);
    start.w = radius;
    // @hack redundant: end.w and segment_end.w go unused
    end.w = radius;
    if (radius <= 0.0F) {
        return false;
    }
    Vector segment_start;
    Vector segment_end;
    if (segment->is_travel) {
        vector_copy(&segment_end, &unit->positions[0]);
        segment_end.w = 0.0F;
        segment_start.x = segment_end.x - unit->velocity[0];
        segment_start.y = segment_end.y - unit->velocity[1];
        segment_start.z = segment_end.z - unit->velocity[2];
        segment_start.w = 0.0F;
    } else {
        matrix_load(segment_matrix);
        if (segment->part != UNIT_WHOLE) {
            matrix_multiply(&unit->matrices[UNIT_OWN_MATRICES + segment->part]);
        }
        point_transform_inline(&segment_start.x, &segment->start.x,
                               &matrix_current);
        point_transform_inline(&segment_end.x, &segment->end.x,
                               &matrix_current);
        segment_start.w = 0.0F;
        segment_end.w = 0.0F;
    }
    Vector on_capsule;
    Vector on_segment;
    float distance = segments_nearest(&start, &end, &segment_start,
                                      &segment_end, &on_capsule, &on_segment);
    if (start.w >= distance) {
        hit = true;
        on_capsule.w = start.w;
        on_segment.w = segment_start.w;
        if (meet) {
            sphere_meeting_point(meet, &on_capsule, &on_segment, distance);
        }
        if (push) {
            sphere_overlap_push_inline(push, &on_capsule, &on_segment,
                                       distance);
        }
    }
    return hit;
}

bool mark_capsule_hits_box(MarkCapsule *capsule, MarkBox *box,
                           unsigned char capsule_list,
                           unsigned char capsule_index,
                           const Matrix *capsule_matrices,
                           const Matrix *capsule_matrix,
                           const Matrix *box_matrices, const Matrix *box_matrix,
                           Vector *meet, Vector *push)
{
    bool hit = false;
    Vector start;
    point_set(&start, capsule->start[0], capsule->start[1], capsule->start[2]);
    Vector end;
    point_set(&end, capsule->end[0], capsule->end[1], capsule->end[2]);
    matrix_load(capsule_matrix);
    if (capsule->part != UNIT_WHOLE) {
        matrix_multiply(&capsule_matrices[UNIT_OWN_MATRICES + capsule->part]);
    }
    point_transform_inline(&start.x, &start.x, &matrix_current);
    point_transform_inline(&end.x, &end.x, &matrix_current);
    matrix_load(box_matrix);
    if (box->part != UNIT_WHOLE) {
        matrix_multiply(&box_matrices[UNIT_OWN_MATRICES + box->part]);
    }
    matrix_rotate_y(angle_from_degrees_by_reciprocal(box->angles[1]));
    matrix_rotate_x(angle_from_degrees_by_reciprocal(box->angles[0]));
    matrix_rotate_z(angle_from_degrees_by_reciprocal(box->angles[2]));
    __declspec(align(16)) Matrix turned;
    matrix_current_get(&turned);
    matrix_invert_rigid();
    point_transform_inline(&start.x, &start.x, &matrix_current);
    point_transform_inline(&end.x, &end.x, &matrix_current);
    float radius =
        mark_radius(capsule_index, capsule_list, capsule->radius_from,
                    capsule->radius_to, capsule->ramp_steps);
    start.w = radius;
    // @hack redundant: unused end.w
    end.w = radius;
    if (radius <= 0.0F) {
        return false;
    }
    // @hack redundant: corner.w and size.w go unused
    AxisBox aligned;
    aligned.corner.x = box->corner[0];
    aligned.corner.y = box->corner[1];
    aligned.corner.z = box->corner[2];
    aligned.corner.w = 1.0F;
    aligned.size.x = box->size[0];
    aligned.size.y = box->size[1];
    aligned.size.z = box->size[2];
    aligned.size.w = 1.0F;
    Vector point;
    if (capsule_box_hit(&aligned, &start, &end, &point)) {
        hit = true;
        if (meet) {
            matrix_load(&turned);
            matrix_current_transform_point(&meet->x, &point.x);
        }
        if (push) {
            vector_set(push, 0.0F, 0.0F, 0.0F, 1.0F);
        }
    }
    return hit;
}

// the hit threshold doubles as the radius of each segment, so the push exceeds
// the overlap by one radius
#define SEGMENT_REACH 0.05F

bool mark_segment_hits_segment(Unit *unit, Unit *other_unit,
                               const Matrix *segment_matrix,
                               MarkSegment *segment, const Matrix *other_matrix,
                               MarkSegment *other, Vector *meet, Vector *push)
{
    bool hit = false;
    Vector start;
    Vector end;
    // @hack redundant: unused w components at both ends
    if (segment->is_travel) {
        vector_copy(&end, &unit->positions[0]);
        end.w = 0.0F;
        start.x = end.x - unit->velocity[0];
        start.y = end.y - unit->velocity[1];
        start.z = end.z - unit->velocity[2];
        start.w = 0.0F;
    } else {
        matrix_load(segment_matrix);
        if (segment->part != UNIT_WHOLE) {
            matrix_multiply(&unit->matrices[UNIT_OWN_MATRICES + segment->part]);
        }
        point_transform_inline(&start.x, &segment->start.x, &matrix_current);
        point_transform_inline(&end.x, &segment->end.x, &matrix_current);
        start.w = 0.0F;
        end.w = 0.0F;
    }
    Vector other_start;
    Vector other_end;
    if (other->is_travel) {
        vector_copy(&other_end, &other_unit->positions[0]);
        other_end.w = 0.0F;
        other_start.x = other_end.x - other_unit->velocity[0];
        other_start.y = other_end.y - other_unit->velocity[1];
        other_start.z = other_end.z - other_unit->velocity[2];
        other_start.w = 0.0F;
    } else {
        matrix_load(other_matrix);
        if (other->part != UNIT_WHOLE) {
            matrix_multiply(
                &other_unit->matrices[UNIT_OWN_MATRICES + other->part]);
        }
        point_transform_inline(&other_start.x, &other->start.x,
                               &matrix_current);
        point_transform_inline(&other_end.x, &other->end.x, &matrix_current);
        other_start.w = 0.0F;
        other_end.w = 0.0F;
    }
    Vector on_segment;
    Vector on_other;
    float distance = segments_nearest(&start, &end, &other_start, &other_end,
                                      &on_segment, &on_other);
    if (distance <= SEGMENT_REACH) {
        hit = true;
        on_segment.w = SEGMENT_REACH;
        on_other.w = SEGMENT_REACH;
        if (meet) {
            sphere_meeting_point(meet, &on_segment, &on_other, distance);
        }
        if (push) {
            sphere_overlap_push_inline(push, &on_segment, &on_other, distance);
        }
    }
    return hit;
}

bool mark_segment_hits_box(MarkSegment *segment, MarkBox *box,
                           const Matrix *segment_matrices,
                           const Matrix *segment_matrix,
                           const Matrix *box_matrices, const Matrix *box_matrix,
                           Vector *meet, Vector *push)
{
    bool hit = false;
    Vector first;
    Vector second;
    // @bug logic: this ignores is_travel and always tests the stored endpoints
    point_set(&first, segment->start.x, segment->start.y, segment->start.z);
    point_set(&second, segment->end.x, segment->end.y, segment->end.z);
    matrix_load(segment_matrix);
    if (segment->part != UNIT_WHOLE) {
        matrix_multiply(&segment_matrices[UNIT_OWN_MATRICES + segment->part]);
    }
    point_transform_inline(&first.x, &first.x, &matrix_current);
    point_transform_inline(&second.x, &second.x, &matrix_current);
    matrix_load(box_matrix);
    if (box->part != UNIT_WHOLE) {
        matrix_multiply(&box_matrices[UNIT_OWN_MATRICES + box->part]);
    }
    matrix_rotate_y(angle_from_degrees_by_reciprocal(box->angles[1]));
    matrix_rotate_x(angle_from_degrees_by_reciprocal(box->angles[0]));
    matrix_rotate_z(angle_from_degrees_by_reciprocal(box->angles[2]));
    __declspec(align(16)) Matrix turned;
    matrix_current_get(&turned);
    matrix_invert_rigid();
    point_transform_inline(&first.x, &first.x, &matrix_current);
    point_transform_inline(&second.x, &second.x, &matrix_current);
    // @hack redundant: corner.w and size.w go unused
    AxisBox aligned;
    aligned.corner.x = box->corner[0];
    aligned.corner.y = box->corner[1];
    aligned.corner.z = box->corner[2];
    aligned.corner.w = 1.0F;
    aligned.size.x = box->size[0];
    aligned.size.y = box->size[1];
    aligned.size.z = box->size[2];
    aligned.size.w = 1.0F;
    Vector point;
    if (segment_box_hit(&aligned, &first, &second, &point)) {
        hit = true;
        if (meet) {
            matrix_load(&turned);
            point_transform_inline(&meet->x, &point.x, &matrix_current);
        }
        if (push) {
            vector_set(push, 0.0F, 0.0F, 0.0F, 1.0F);
        }
    }
    return hit;
}

void sphere_overlap_push(Vector *out, const Vector *a, const Vector *b,
                         float distance)
{
    // @hack link: calling sphere_overlap_push_inline here changes the code for
    // sphere and capsule tests against capsules and segments
    if (distance < NEAR_ZERO && distance > -NEAR_ZERO) {
        float overlap = a->w + b->w;
        out->w = overlap;
        out->x = overlap;
        out->y = 0.0F * overlap;
        out->z = 0.0F * overlap;
        return;
    }
    float overlap = a->w + b->w - distance;
    out->w = overlap;
    float scale = overlap / distance;
    out->x = (b->x - a->x) * scale;
    out->y = (b->y - a->y) * scale;
    out->z = (b->z - a->z) * scale;
}

void sphere_meeting_point(Vector *out, const Vector *a, const Vector *b,
                          float distance)
{
    if (distance < NEAR_ZERO && distance > -NEAR_ZERO) {
        out->x = (a->x + b->x) * 0.5F;
        out->y = (a->y + b->y) * 0.5F;
        out->z = (a->z + b->z) * 0.5F;
        return;
    }
    if (b->w + a->w > NEAR_ZERO && distance >= a->w && distance >= b->w) {
        Vector between;
        between.x = b->x - a->x;
        between.y = b->y - a->y;
        between.z = b->z - a->z;
        // @hack redundant: out never receives between.w
        between.w = 1.0F;
        float sum = b->w + a->w;
        float ratio = b->w / sum;
        // start at b's surface and advance by b's share of the overlap
        vector_set_length(&between, &between,
                          ratio * (sum - distance) + (distance - b->w));
        vector_add(out, a, &between);
        out->w = 1.0F;
    } else {
        out->x = a->x;
        out->y = a->y;
        out->z = a->z;
        out->w = 1.0F;
    }
}

unsigned char unit_marks_hit_by_segment(int index, Unit *unit, int list,
                                        const Vector *from, const Vector *to,
                                        float radius)
{
    unsigned char hit = 0;
    unsigned char mark_count = 0;
    int *ops = unit_contact_ops(unit, list);
    if (ops) {
        int *mark = unit_contact_marks(unit, ops, &mark_count);
        if (mark) {
            for (unsigned char i = 0; i < mark_count; i++) {
                MarkSphere sphere;
                MarkCapsule capsule;
                MarkSegment segment;
                Vector on_mark;
                Vector on_segment;
                // @hack redundant: hit is already 0
                hit = 0;
                sphere.used = 0;
                capsule.used = 0;
                segment.used = 0;
                if (*mark == MARK_SPHERE) {
                    mark = mark_sphere_read(mark, &sphere);
                } else if (*mark == MARK_CAPSULE) {
                    mark = mark_capsule_read(mark, &capsule);
                } else if (*mark == MARK_SEGMENT) {
                    mark = mark_segment_read(mark, &segment);
                }
                // @bug logic: the cursor stalls at a box, skipping all later
                // marks
                matrix_load_at(unit->matrices, unit->position);
                __declspec(align(16)) Matrix unit_matrix;
                matrix_current_get(&unit_matrix);
                Vector start;
                Vector centre;
                if (sphere.used) {
                    matrix_load(&unit_matrix);
                    if (sphere.part != UNIT_WHOLE) {
                        matrix_multiply(
                            &unit->matrices[UNIT_OWN_MATRICES + sphere.part]);
                    }
                    point_set(&centre, sphere.centre[0], sphere.centre[1],
                              sphere.centre[2]);
                    point_transform_inline(&centre.x, &centre.x,
                                           &matrix_current);
                    centre.w = mark_radius(index, list, sphere.radius_from,
                                           sphere.radius_to, sphere.ramp_steps);
                    if (centre.w > 0.0F) {
                        Vector nearest;
                        float distance =
                            SegmentProjection<Vector>::segment_nearest(
                                &centre, from, to, &nearest);
                        if (centre.w + radius >= distance) {
                            hit = 1;
                        }
                    }
                } else if (capsule.used) {
                    Vector end;
                    point_set(&start, capsule.start[0], capsule.start[1],
                              capsule.start[2]);
                    point_set(&end, capsule.end[0], capsule.end[1],
                              capsule.end[2]);
                    matrix_load(&unit_matrix);
                    if (capsule.part != UNIT_WHOLE) {
                        matrix_multiply(
                            &unit->matrices[UNIT_OWN_MATRICES + capsule.part]);
                    }
                    point_transform_inline(&start.x, &start.x, &matrix_current);
                    point_transform_inline(&end.x, &end.x, &matrix_current);
                    // @hack redundant: unused end.w
                    end.w = start.w =
                        mark_radius(index, list, capsule.radius_from,
                                    capsule.radius_to, capsule.ramp_steps);
                    if (start.w > 0.0F) {
                        float distance = segments_nearest(
                            &start, &end, from, to, &on_mark, &on_segment);
                        if (start.w + radius >= distance) {
                            hit = 1;
                        }
                    }
                } else {
                    // @bug uninitialized: after a box the loop tests segment
                    // without loading a new mark
                    Vector start;
                    Vector end;
                    // @hack redundant: unused endpoint w components
                    if (segment.is_travel) {
                        vector_copy(&end, &unit->positions[0]);
                        end.w = 0.0F;
                        start.x = end.x - unit->velocity[0];
                        start.y = end.y - unit->velocity[1];
                        start.z = end.z - unit->velocity[2];
                        start.w = 0.0F;
                    } else {
                        matrix_load(&unit_matrix);
                        if (segment.part != UNIT_WHOLE) {
                            matrix_multiply(&unit->matrices[UNIT_OWN_MATRICES +
                                                            segment.part]);
                        }
                        matrix_current_transform_point(&start.x,
                                                       &segment.start.x);
                        matrix_current_transform_point(&end.x, &segment.end.x);
                        start.w = 0.0F;
                        end.w = 0.0F;
                    }
                    float distance = segments_nearest(&start, &end, from, to,
                                                      &on_mark, &on_segment);
                    if (radius >= distance) {
                        hit = 1;
                    }
                }
                if (hit) {
                    break;
                }
            }
        }
    }
    return hit;
}

void contact_pairs_add(Unit *unit, unsigned char unit_index,
                       unsigned char unit_part, unsigned char other_index,
                       Unit *other, unsigned char other_part,
                       const Vector *direction)
{
    Vector forward;
    Vector back;
    if (direction) {
        if (0.0F == direction->x && 0.0F == direction->y &&
            0.0F == direction->z) {
            vector_set(&forward, 0.0F, 0.0F, 0.0F, 1.0F);
            vector_set(&back, 0.0F, 0.0F, 0.0F, 1.0F);
        } else {
            vector_copy(&forward, direction);
            vector_normalize(&forward, &forward);
            vector_scale(&back, &forward, -1.0F);
        }
    }
    for (int i = 0; i < CONTACT_PAIRS; i++) {
        if (unit->contacts[0].pairs[i].used == 1 &&
            other_index == unit->contacts[0].pairs[i].other) {
            break;
        }
        if (unit->contacts[0].pairs[i].used == 0) {
            unit->contacts[0].pairs[i].used = 1;
            unit->contacts[0].pairs[i].other = other_index;
            unit->contacts[0].pairs[i].other_part = other_part;
            unit->contacts[0].pairs[i].own_part = unit_part;
            if (direction) {
                vector_copy(&unit->contacts[0].pairs[i].direction, &forward);
            }
            break;
        }
    }
    for (int i = 0; i < CONTACT_PAIRS; i++) {
        if (other->contacts[0].pairs[i].used == 1 &&
            unit_index == other->contacts[0].pairs[i].other) {
            break;
        }
        if (other->contacts[0].pairs[i].used == 0) {
            other->contacts[0].pairs[i].used = 1;
            other->contacts[0].pairs[i].other = unit_index;
            other->contacts[0].pairs[i].other_part = unit_part;
            other->contacts[0].pairs[i].own_part = other_part;
            if (direction) {
                vector_copy(&other->contacts[0].pairs[i].direction, &back);
            }
            break;
        }
    }
}
