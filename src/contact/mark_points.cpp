// sample marks in world coordinates or write the complete shapes

#include "collision/mesh.h"
#include "contact/mark.h"
#include "math/box.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "unit/unit.h"

unsigned char unit_mark_points(unsigned char list, Unit *unit, int max,
                               Vector *points, unsigned char *parts)
{
    unsigned char count = 0;
    Vector *point_out = points;
    unsigned char *part_out = parts;
    matrix_load_at(unit->matrices, unit->position);
    __declspec(align(16)) Matrix unit_matrix;
    matrix_current_get(&unit_matrix);
    int *ops = unit_contact_ops(unit, list);
    if (ops) {
        unsigned char mark_count;
        int *mark = unit_contact_marks(unit, ops, &mark_count);
        if (mark) {
            for (unsigned char i = 0; i < mark_count; i++) {
                if (*mark == MARK_SPHERE) {
                    if (point_out) {
                        MarkSphere sphere;
                        mark = mark_sphere_read(mark, &sphere);
                        matrix_load(&unit_matrix);
                        if (sphere.part != UNIT_WHOLE) {
                            matrix_multiply(&unit->matrices[UNIT_OWN_MATRICES +
                                                            sphere.part]);
                        }
                        Vector centre;
                        point_set(&centre, sphere.centre[0], sphere.centre[1],
                                  sphere.centre[2]);
                        matrix_current_transform_point_in_place(&centre.x);
                        if (max > count) {
                            centre.w = sphere.radius_to;
                            vector_copy(point_out++, &centre);
                            if (part_out) {
                                *part_out++ = sphere.part;
                            }
                            count++;
                        }
                    } else if (max > count) {
                        // @bug logic: a null points skips every reader. the
                        // count becomes the first mark's point count times the
                        // run length. all callers pass a buffer
                        count++;
                    }
                } else if (*mark == MARK_CAPSULE) {
                    if (point_out) {
                        MarkCapsule capsule;
                        mark = mark_capsule_read(mark, &capsule);
                        Vector start;
                        Vector middle;
                        Vector tip;
                        point_set(&start, capsule.start[0], capsule.start[1],
                                  capsule.start[2]);
                        point_set(&tip, capsule.end[0], capsule.end[1],
                                  capsule.end[2]);
                        point_set(&middle,
                                  (capsule.end[0] + capsule.start[0]) * 0.5F,
                                  (capsule.end[1] + capsule.start[1]) * 0.5F,
                                  (capsule.end[2] + capsule.start[2]) * 0.5F);
                        matrix_load(&unit_matrix);
                        if (capsule.part != UNIT_WHOLE) {
                            matrix_multiply(&unit->matrices[UNIT_OWN_MATRICES +
                                                            capsule.part]);
                        }
                        matrix_current_transform_point_in_place(&start.x);
                        matrix_current_transform_point_in_place(&tip.x);
                        matrix_current_transform_point_in_place(&middle.x);
                        if (max > count) {
                            start.w = capsule.radius_to;
                            vector_copy(point_out++, &start);
                            if (part_out) {
                                *part_out++ = capsule.part;
                            }
                            count++;
                        }
                        if (max > count) {
                            tip.w = capsule.radius_to;
                            vector_copy(point_out++, &tip);
                            if (part_out) {
                                *part_out++ = capsule.part;
                            }
                            count++;
                        }
                        if (max > count) {
                            middle.w = capsule.radius_to;
                            vector_copy(point_out++, &middle);
                            if (part_out) {
                                *part_out++ = capsule.part;
                            }
                            count++;
                        }
                    } else {
                        if (max > count) {
                            count++;
                        }
                        if (max > count) {
                            count++;
                        }
                        if (max > count) {
                            count++;
                        }
                    }
                } else if (*mark == MARK_SEGMENT) {
                    if (point_out) {
                        MarkSegment segment;
                        mark = mark_segment_read(mark, &segment);
                        Vector start;
                        Vector end;
                        Vector middle;
                        if (segment.is_travel) {
                            // @bug logic: all three samples use the start of
                            // travel. none reaches the unit's current position
                            point_set(&end,
                                      unit->position[0] - unit->velocity[0],
                                      unit->position[1] - unit->velocity[1],
                                      unit->position[2] - unit->velocity[2]);
                            vector_copy(&start, &end);
                            vector_copy(&middle, &end);
                        } else {
                            vector_copy(&start, &segment.start);
                            vector_copy(&end, &segment.end);
                            point_set(&middle,
                                      (segment.start.x + segment.end.x) * 0.5F,
                                      (segment.start.y + segment.end.y) * 0.5F,
                                      (segment.start.z + segment.end.z) * 0.5F);
                            matrix_load(&unit_matrix);
                            if (segment.part != UNIT_WHOLE) {
                                matrix_multiply(
                                    &unit->matrices[UNIT_OWN_MATRICES +
                                                    segment.part]);
                            }
                            matrix_current_transform_point_in_place(&start.x);
                            matrix_current_transform_point_in_place(&end.x);
                            matrix_current_transform_point_in_place(&middle.x);
                        }
                        if (max > count) {
                            start.w = 0.0F;
                            vector_copy(point_out++, &start);
                            if (part_out) {
                                *part_out++ = segment.part;
                            }
                            count++;
                        }
                        if (max > count) {
                            end.w = 0.0F;
                            vector_copy(point_out++, &end);
                            if (part_out) {
                                *part_out++ = segment.part;
                            }
                            count++;
                        }
                        if (max > count) {
                            middle.w = 0.0F;
                            vector_copy(point_out++, &middle);
                            if (part_out) {
                                *part_out++ = segment.part;
                            }
                            count++;
                        }
                    } else {
                        if (max > count) {
                            count++;
                        }
                        if (max > count) {
                            count++;
                        }
                        if (max > count) {
                            count++;
                        }
                    }
                } else if (*mark == MARK_BOX) {
                    if (point_out) {
                        MarkBox box;
                        mark = mark_box_read(mark, &box);
                        // @bug logic: this ignores the rotation applied by
                        // contact_marks_meet
                        Vector middle;
                        point_set(&middle, box.size[0] * 0.5F + box.corner[0],
                                  box.size[1] * 0.5F + box.corner[1],
                                  box.size[2] * 0.5F + box.corner[2]);
                        matrix_load(&unit_matrix);
                        if (box.part != UNIT_WHOLE) {
                            matrix_multiply(
                                &unit->matrices[UNIT_OWN_MATRICES + box.part]);
                        }
                        matrix_current_transform_point_in_place(&middle.x);
                        middle.w = 1.0F;
                        if (max > count) {
                            vector_copy(point_out++, &middle);
                            if (part_out) {
                                *part_out++ = box.part;
                            }
                            count++;
                        }
                    } else if (max > count) {
                        count++;
                    }
                }
            }
        }
    }
    return count;
}

bool model_mesh_box(Model *model, unsigned short index, AxisBox *out)
{
    CollisionMesh *mesh = model_collision_mesh(model, index);
    if (!mesh) {
        return false;
    }
    *out = mesh->box;
    return true;
}

// word counts include the type. the box header also includes its origin
#define MARK_SHAPE_SPHERE_WORDS 5
#define MARK_SHAPE_CAPSULE_WORDS 8
#define MARK_SHAPE_SEGMENT_WORDS 7
#define MARK_SHAPE_BOX_HEAD_WORDS 4
#define MARK_SHAPE_BOX_CORNER_WORDS 3
#define MARK_SHAPE_BOX_CORNERS 8
#define MARK_SHAPE_BOX_WORDS                                                   \
    (MARK_SHAPE_BOX_HEAD_WORDS +                                               \
     MARK_SHAPE_BOX_CORNERS * MARK_SHAPE_BOX_CORNER_WORDS)

unsigned char unit_mark_shapes(unsigned char index, unsigned char list,
                               unsigned int capacity, int *out)
{
    unsigned char complete = 1;
    unsigned int used = 0;
    Unit *unit = &units[index];
    int *cursor = out;
    matrix_load_at(unit->matrices, unit->position);
    __declspec(align(16)) Matrix unit_matrix;
    matrix_current_get(&unit_matrix);
    int *ops = unit_contact_ops(unit, list);
    if (ops) {
        unsigned char mark_count;
        int *mark = unit_contact_marks(unit, ops, &mark_count);
        if (mark) {
            for (unsigned char i = 0; i < mark_count; i++) {
                if (*mark == MARK_SPHERE) {
                    if (!cursor) {
                        continue;
                    }
                    MarkSphere sphere;
                    mark = mark_sphere_read(mark, &sphere);
                    matrix_load(&unit_matrix);
                    if (sphere.part != UNIT_WHOLE) {
                        matrix_multiply(
                            &unit->matrices[UNIT_OWN_MATRICES + sphere.part]);
                    }
                    Vector centre;
                    point_set(&centre, sphere.centre[0], sphere.centre[1],
                              sphere.centre[2]);
                    matrix_current_transform_point_in_place(&centre.x);
                    if (used + MARK_SHAPE_SPHERE_WORDS < capacity) {
                        centre.w =
                            mark_radius(index, list, sphere.radius_from,
                                        sphere.radius_to, sphere.ramp_steps);
                        *cursor++ = MARK_SHAPE_SPHERE;
                        *cursor++ = *(int *)&centre.x;
                        *cursor++ = *(int *)&centre.y;
                        *cursor++ = *(int *)&centre.z;
                        *cursor++ = *(int *)&centre.w;
                        used += MARK_SHAPE_SPHERE_WORDS;
                    } else {
                        complete = 0;
                    }
                } else if (*mark == MARK_CAPSULE) {
                    if (!cursor) {
                        continue;
                    }
                    MarkCapsule capsule;
                    mark = mark_capsule_read(mark, &capsule);
                    Vector start;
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
                    matrix_current_transform_point_in_place(&start.x);
                    matrix_current_transform_point_in_place(&end.x);
                    if (used + MARK_SHAPE_CAPSULE_WORDS < capacity) {
                        // @hack redundant: unused start.w
                        end.w = start.w =
                            mark_radius(index, list, capsule.radius_from,
                                        capsule.radius_to, capsule.ramp_steps);
                        *cursor++ = MARK_SHAPE_CAPSULE;
                        *cursor++ = *(int *)&start.x;
                        *cursor++ = *(int *)&start.y;
                        *cursor++ = *(int *)&start.z;
                        *cursor++ = *(int *)&end.x;
                        *cursor++ = *(int *)&end.y;
                        *cursor++ = *(int *)&end.z;
                        *cursor++ = *(int *)&end.w;
                        used += MARK_SHAPE_CAPSULE_WORDS;
                    } else {
                        complete = 0;
                    }
                } else if (*mark == MARK_SEGMENT) {
                    if (!cursor) {
                        continue;
                    }
                    MarkSegment segment;
                    mark = mark_segment_read(mark, &segment);
                    Vector start;
                    Vector end;
                    if (segment.is_travel) {
                        vector_copy(&end, &unit->positions[0]);
                        // @hack redundant: unused end.w
                        end.w = 0.0F;
                        point_set(&start, end.x - unit->velocity[0],
                                  end.y - unit->velocity[1],
                                  end.z - unit->velocity[2]);
                    } else {
                        vector_copy(&start, &segment.start);
                        vector_copy(&end, &segment.end);
                        matrix_load(&unit_matrix);
                        if (segment.part != UNIT_WHOLE) {
                            matrix_multiply(&unit->matrices[UNIT_OWN_MATRICES +
                                                            segment.part]);
                        }
                        matrix_current_transform_point_in_place(&start.x);
                        matrix_current_transform_point_in_place(&end.x);
                    }
                    if (used + MARK_SHAPE_SEGMENT_WORDS < capacity) {
                        *cursor++ = MARK_SHAPE_SEGMENT;
                        *cursor++ = *(int *)&start.x;
                        *cursor++ = *(int *)&start.y;
                        *cursor++ = *(int *)&start.z;
                        *cursor++ = *(int *)&end.x;
                        *cursor++ = *(int *)&end.y;
                        *cursor++ = *(int *)&end.z;
                        used += MARK_SHAPE_SEGMENT_WORDS;
                    } else {
                        complete = 0;
                    }
                } else if (*mark == MARK_BOX) {
                    if (!cursor) {
                        continue;
                    }
                    MarkBox box;
                    mark = mark_box_read(mark, &box);
                    // @bug logic: this ignores the rotation applied by
                    // contact_marks_meet
                    Vector origin;
                    point_set(&origin, 0.0F, 0.0F, 0.0F);
                    float x0 = box.corner[0];
                    float y0 = box.corner[1];
                    float z0 = box.corner[2];
                    float x1 = box.size[0] + x0;
                    float y1 = box.size[1] + y0;
                    float z1 = box.size[2] + z0;
                    Vector corners[MARK_SHAPE_BOX_CORNERS];
                    point_set(&corners[0], x0, y0, z0);
                    point_set(&corners[1], x1, y0, z0);
                    point_set(&corners[2], x0, y1, z0);
                    point_set(&corners[3], x0, y0, z1);
                    point_set(&corners[4], x1, y1, z0);
                    point_set(&corners[5], x1, y0, z1);
                    point_set(&corners[6], x0, y1, z1);
                    point_set(&corners[7], x1, y1, z1);
                    matrix_load(&unit_matrix);
                    if (box.part != UNIT_WHOLE) {
                        matrix_multiply(
                            &unit->matrices[UNIT_OWN_MATRICES + box.part]);
                    }
                    matrix_current_transform_point_in_place(&origin.x);
                    for (int corner = 0; corner < MARK_SHAPE_BOX_CORNERS;
                         corner++) {
                        matrix_current_transform_point_in_place(
                            &corners[corner].x);
                    }
                    if (used + MARK_SHAPE_BOX_WORDS < capacity) {
                        *cursor++ = MARK_SHAPE_BOX;
                        *cursor++ = *(int *)&origin.x;
                        *cursor++ = *(int *)&origin.y;
                        *cursor++ = *(int *)&origin.z;
                        used += MARK_SHAPE_BOX_HEAD_WORDS;
                        for (int corner = 0; corner < MARK_SHAPE_BOX_CORNERS;
                             corner++) {
                            *cursor++ = *(int *)&corners[corner].x;
                            *cursor++ = *(int *)&corners[corner].y;
                            *cursor++ = *(int *)&corners[corner].z;
                            used += MARK_SHAPE_BOX_CORNER_WORDS;
                        }
                    } else {
                        complete = 0;
                    }
                }
            }
        }
    }
    if (cursor) {
        *cursor = MARK_SHAPES_END;
    }
    return complete;
}
