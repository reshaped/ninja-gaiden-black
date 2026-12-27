#include <string.h>
#include "character/actions.h"
#include "character/current.h"
#include "character/ground_fit.h"
#include "character/move.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "collision/column_rest.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define SAMPLE_REACH 0.7F // vertical reach above and below each sample
#define FACES_RADIUS 5.0F // maximum face distance from the unit

// local to part 0
Vector ground_fit_points[GROUND_FIT_SAMPLES] = {
#include "character/ground_fit/ground_fit_points.inc"
};

// sample the ground at the specified pose and reset the fit. write the
// transform from part 0 to world space to *placed. return the hit count
// @hack link: __forceinline keeps this inline in ground_fit_measure_current and
// ground_fit_measure
static __forceinline int ground_fit_sample(Matrix *placed, const Matrix *matrix,
                                           float *position, Unit *unit)
{
    memset(ground_fit.met, 0, sizeof(ground_fit.met));
    ground_fit.mean = 0.0F;
    vector_set(&ground_fit.normal, 0.0F, 1.0F, 0.0F, 0.0F);
    matrix_stack_push();
    matrix_load_at(matrix, position);
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    matrix_copy_inline(placed, &matrix_current);
    matrix_stack_pop();
    return points_ground_heights(placed, ground_fit.met, ground_fit.heights,
                                 ground_fit_points, GROUND_FIT_SAMPLES,
                                 SAMPLE_REACH, FACES_RADIUS);
}

void ground_fit_reset(void)
{
    for (int i = 0; i < GROUND_FIT_SAMPLES; i++) {
        ground_fit_spans[i] =
            length_xz(ground_fit_points[i].x, ground_fit_points[i].z) * 2.0F;
    }
    for (int i = 0; i < GROUND_FIT_SAMPLES; i++) {
        ground_fit.met[i] = 0;
        ground_fit.heights[i] = 0.0F;
    }
    ground_fit.mean = 0.0F;
    vector_set(&ground_fit.normal, 0.0F, 1.0F, 0.0F, 0.0F);
}

#define TANK_KEEP_GROUND_FIT_SLOT 4

void ground_fit_measure_current(void)
{
    CharacterState *state = current_state;
    if (state->action == ACTION_INACTIVE) {
        return;
    }
    Unit *unit = current_unit;
    if (!state->move_restart) {
        if (!unit->move) {
            return;
        }
        if (unit_move_for_slot_inline(unit, TANK_KEEP_GROUND_FIT_SLOT) ==
            unit->move) {
            return;
        }
    }
    __declspec(align(16)) Matrix placed;
    int hits = ground_fit_sample(&placed, &state->decision.snapshot.unit_matrix,
                                 &state->decision.snapshot.unit_point.x, unit);
    if (!hits) {
        return;
    }
    // tilt the normal away from high samples and toward low ones. weight each
    // by height divided by span
    Vector sum;
    vector_set(&sum, 0.0F, 0.0F, 0.0F, 0.0F);
    for (int i = 0; i < GROUND_FIT_SAMPLES; i++) {
        if (ground_fit.met[i]) {
            Vector lean;
            vector_copy3(&lean, &ground_fit_points[i]);
            lean.y = 0.0F;
            vector_set_length(&lean, &lean,
                              -(ground_fit.heights[i] / ground_fit_spans[i]));
            vector_add(&sum, &sum, &lean);
        }
    }
    vector_scale(&sum, &sum, 1.0F / hits);
    sum.y += 1.0F;
    vector_normalize(&sum, &sum);
    matrix_push(&placed);
    matrix_transform_direction(&matrix_current, &ground_fit.normal.x, &sum.x);
    matrix_stack_pop();
    float total = 0.0F;
    for (int i = 0; i < GROUND_FIT_SAMPLES; i++) {
        if (ground_fit.met[i]) {
            total += ground_fit.heights[i];
        }
    }
    ground_fit.mean = 1.0F / hits * total;
}

void ground_fit_normal_get(Vector *a, Vector *b)
{
    vector_copy3(a, &ground_fit.normal);
    vector_copy3(b, &ground_fit.normal);
}

int ground_fit_measure(Unit *unit)
{
    if (unit->kind != CHAR_TANK) {
        return 0;
    }
    __declspec(align(16)) Matrix placed;
    ground_fit_sample(&placed, &unit->matrices[1], unit->position_before, unit);
    return 1;
}

int ground_fit_heights_get(float *heights, Unit *unit)
{
    if (unit->kind != CHAR_TANK) {
        return 0;
    }
    for (int i = 0; i < GROUND_FIT_SAMPLES; heights++, i++) {
        if (ground_fit.met[i]) {
            *heights = ground_fit.heights[i] - ground_fit.mean;
        } else {
            *heights = 0.0F;
        }
    }
    return 1;
}
