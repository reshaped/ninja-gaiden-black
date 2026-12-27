#include "character/ground_fit.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "unit/unit.h"

int unit_ground_fit_point(Unit *unit, float *point)
{
    CharacterState *state = &character_states[unit->record];
    // transform the sampled height into world space with last step's matrix
    Vector mean = {0.0F, ground_fit.mean, 0.0F, 0.0F};
    matrix_stack_push();
    matrix_load_at(&state->decision.snapshot.unit_matrix,
                   &state->decision.snapshot.unit_point.x);
    matrix_current_transform_point_in_place(&mean.x);
    matrix_pop(1);
    // @hack spelling: reuse mean for the offset from positions[0] and its
    // projection onto local y instead of keeping separate vectors
    vector_subtract(&mean, &mean, &unit->positions[0]);
    float along =
        vector_dot_inline(&mean, (const Vector *)&unit->matrices[0]._21);
    vector_scale(&mean, (const Vector *)&unit->matrices[0]._21, along);
    floats3_add(point, unit->position, &mean.x);
    return 1;
}
