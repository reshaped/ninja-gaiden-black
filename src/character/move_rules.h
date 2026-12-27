#ifndef CHARACTER_MOVE_RULES_H
#define CHARACTER_MOVE_RULES_H

#include "math/matrix.h"

struct Unit;

// UNIT_CONDITION_MARK distinguishes marked rules
enum MoveRulesWhen {
    // unmarked RULE_KIND_START_ rules use the previous state on a successor
    // transition
    MOVE_RULES_BEFORE,
    // marked RULE_KIND_START_ rules use the current state at move start
    MOVE_RULES_START,
    // RULE_KIND_STEP_ rules run in the movement pass
    MOVE_RULES_STEP,
    // shift by the change in class origin. unused and ignored by unit_move_turn
    MOVE_RULES_CLASS_CHANGE
};

// write four floats for the world position of the origin in move_class. apply
// RULE_KIND_CLASS_OFFSET and the optional offset to the snapshot position in
// the previous support frame. ignore non-characters
void unit_class_point(float *to, Unit *unit, const float *offset,
                      unsigned short move_class);

// unit_move_shift and unit_move_turn do nothing without a motion_request

// apply shift rules and snap to RULE_KIND_SHIFT_TO_PART, setting part_shifted.
// combining both adds two absolute positions. skip collision for
// ACTION_SNAP_TO_GOAL and ACTION_SKIP_POSITION_PROBE or after
// MOVE_CLASS_GROUND, MOVE_CLASS_KEPT_ON_REST or MOVE_CLASS_HOLD_TARGET.
// otherwise stop at the first obstruction. either way, add the full
// displacement to step_shift in the unit's local coordinates
void unit_move_shift(Unit *unit, int when);
// apply turn rules and rebuild both spaces. TURN_AXIS_ also updates heading_up,
// ground_normal and rest_normal from unit_surface_up
void unit_move_turn(Unit *unit, int when);

// write the matrix rotated by RULE_KIND_BODY_TURN. to must be 16-byte aligned
void unit_body_matrix(Matrix *to, Unit *unit);
extern "C" {
// restore body_space unless RULE_KIND_KEEPS_MATRIX or
// RULE_KIND_KEEPS_ROOT_OFFSET prevents it
void unit_body_matrix_restore(Unit *unit);
}

#endif
