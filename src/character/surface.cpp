#include "character/decision_block.h"
#include "character/move.h"
#include "character/rule.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "character/surface.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "unit/unit.h"

int unit_surface_face(int which, Unit *unit)
{
    int face = FACE_UP_Y;
    unsigned char surface;
    if (!unit_surface_rule(unit, &surface, 0, which)) {
        return face;
    }
    switch (surface) {
    case SURFACE_RULE_UP_MINUS_Z:
        face = FACE_UP_MINUS_Z;
        break;
    case SURFACE_RULE_UP_MINUS_X:
        face = FACE_UP_MINUS_X;
        break;
    case SURFACE_RULE_UP_Z:
        face = FACE_UP_Z;
        break;
    case SURFACE_RULE_UP_X:
        face = FACE_UP_X;
        break;
    }
    return face;
}

void unit_surface_up(Unit *unit, float *up)
{
    __declspec(align(16)) Matrix matrix;
    unit_surface_matrix(unit, &matrix, UNIT_RULE_NOW);
    floats3_copy(up, &matrix._21);
}

void unit_surface_matrix(Unit *unit, Matrix *to, int which)
{
    int face = FACE_UP_Y;
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return;
    }
    CharacterState *state = &character_states[unit->record];
    const Matrix *from = 0;
    switch (which) {
    case UNIT_RULE_NOW:
        if (unit->move_class == MOVE_CLASS_GROUND ||
            unit->move_class == MOVE_CLASS_KEPT_ON_REST) {
            face = unit_surface_face(UNIT_RULE_NOW, unit);
        }
        from = unit->matrices;
        break;
    case UNIT_RULE_BEFORE:
        if (unit->move_class_before == MOVE_CLASS_GROUND ||
            unit->move_class_before == MOVE_CLASS_KEPT_ON_REST) {
            face = unit_surface_face(UNIT_RULE_BEFORE, unit);
        }
        from = &state->decision.snapshot.unit_matrix;
        break;
    }
    if (from) {
        matrix_turn_to_face(to, from, face);
    }
}

void matrix_turn_to_face(Matrix *to, const Matrix *from, int face)
{
    // Vector rows keep both matrices aligned for matrix_copy_inline
    Vector turned[4];
    Vector rows[4];
    if (from) {
        matrix_copy_inline((Matrix *)turned, from);
        matrix_copy_inline((Matrix *)rows, from);
    } else {
        matrix_base_get((Matrix *)turned);
        matrix_base_get((Matrix *)rows);
    }
    switch (face) {
    case FACE_UP_X:
        vector_copy3(&turned[1], &rows[0]);
        vector_scale(&turned[0], &rows[1], -1.0F);
        turned[3].y = rows[3].x;
        turned[3].x = -rows[3].y;
        break;
    case FACE_UP_MINUS_X:
        vector_scale(&turned[1], &rows[0], -1.0F);
        vector_copy3(&turned[0], &rows[1]);
        turned[3].y = -rows[3].x;
        turned[3].x = rows[3].y;
        break;
    case FACE_UP_MINUS_Y:
        vector_scale(&turned[1], &rows[1], -1.0F);
        vector_scale(&turned[2], &rows[2], -1.0F);
        turned[3].y = -rows[3].y;
        turned[3].z = -rows[3].z;
        break;
    case FACE_UP_Z:
        vector_copy3(&turned[1], &rows[2]);
        vector_scale(&turned[2], &rows[1], -1.0F);
        turned[3].y = rows[3].z;
        turned[3].z = -rows[3].y;
        break;
    case FACE_UP_MINUS_Z:
        vector_scale(&turned[1], &rows[2], -1.0F);
        vector_copy3(&turned[2], &rows[1]);
        turned[3].y = -rows[3].z;
        turned[3].z = rows[3].y;
        break;
    }
    matrix_copy_inline(to, (Matrix *)turned);
}

void matrix_face_to_face(Matrix *turn, int from_face, int to_face)
{
    if (to_face == from_face) {
        matrix_base_get(turn);
        return;
    }
    __declspec(align(16)) Matrix made;
    matrix_turn_to_face(&made, 0, from_face);
    matrix_inverse_rigid(&made, &made);
    matrix_turn_to_face(&made, &made, to_face);
    matrix_copy_inline(turn, &made);
}

int unit_surface_rule(Unit *unit, unsigned char *surface, float *steps,
                      int which)
{
    int found = 0;
    if (unit->move_subclass == MOVE_SUBCLASS_NO_MOVE ||
        unit->move_subclass == MOVE_SUBCLASS_HUNG) {
        if (surface) {
            *surface = SURFACE_RULE_OUT_Y;
        }
        if (steps) {
            *steps = 1.0F;
        }
        return 1;
    }
    UnitRule *rule = 0;
    switch (which) {
    case UNIT_RULE_NOW:
        // a marked rule counts only in the step a motion starts
        rule = unit->motion_request
                   ? unit_rule(unit,
                               UNIT_RULE_KEY(RULE_KIND_SURFACE, UNIT_RULE_NOW))
                   : unit_rule_unmarked(unit, RULE_KIND_SURFACE);
        break;
    case UNIT_RULE_BEFORE:
        rule =
            unit_rule(unit, UNIT_RULE_KEY(RULE_KIND_SURFACE, UNIT_RULE_BEFORE));
        break;
    }
    if (rule) {
        if (surface) {
            *surface = rule->byte_a;
        }
        if (steps) {
            *steps = rule->float_a;
        }
        found = 1;
    }
    return found;
}
