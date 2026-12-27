#include "character/rule.h"
#include "character/state.h"
#include "collision/mesh.h"
#include "collision/probe.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "unit/unit.h"

#define GROUND_PROBE_OFF 1

int unit_ground_below(unsigned short index, float height, const Vector *offset,
                      float *ground_height, float *normal_out)
{
    Unit *unit = character_in_range(index);
    if (!unit) {
        return 0;
    }
    UnitRule *rule =
        unit_rule(unit, UNIT_RULE_KEY(RULE_KIND_GROUND_PROBE, UNIT_RULE_NOW));
    if (rule && rule->byte_a == GROUND_PROBE_OFF) {
        return 0;
    }
    Vector start;
    Vector end;
    vector_set(&start, 0.0F, height, 0.0F, 0.0F);
    vector_scale(&end, &start, -1.0F);
    if (offset) {
        vector_add(&start, &start, offset);
        vector_add(&end, &end, offset);
    }
    matrix_stack_push();
    matrix_load_at(&unit->matrices[0], unit->position);
    __declspec(align(16)) Matrix space;
    matrix_current_get(&space);
    point_transform_inline(&start.x, &start.x, &matrix_current);
    point_transform_inline(&end.x, &end.x, &matrix_current);
    matrix_pop(1);
    Vector point;
    Vector normal;
    unsigned short surface;
    int result =
        probe_segment(unit, &start.x, &end.x, &point, &normal, 0, &surface);
    // @hack type: compare the unshifted mesh bits as a short
    if (result && ((surface & SURFACE_GROUP_KIND) == GROUP_KIND_PASSED_OVER ||
                   (short)(surface & SURFACE_MESH_KIND) ==
                       MESH_KIND_NOT_GROUND << SURFACE_MESH_KIND_SHIFT)) {
        result = 0;
    }
    if (result) {
        matrix_push(&space);
        matrix_invert_rigid();
        Vector local;
        matrix_current_transform_point(&local.x, &point.x);
        matrix_current_transform_direction(normal_out, &normal.x);
        matrix_pop(1);
        *ground_height = local.y;
    }
    return result;
}

int probe_segment_centred(Vector *point, const Vector *direction,
                          const Vector *at, Vector *normal, float *distance,
                          unsigned short *surface, float length, Unit *unit)
{
    Vector start;
    Vector end;
    if (direction) {
        vector_set_length(&start, direction, length);
    } else {
        vector_set(&start, 0.0F, length, 0.0F, 0.0F);
    }
    vector_scale(&end, &start, -1.0F);
    if (at) {
        vector_add(&start, &start, at);
        vector_add(&end, &end, at);
    }
    return probe_segment(unit, &start.x, &end.x, point, normal, distance,
                         surface);
}
