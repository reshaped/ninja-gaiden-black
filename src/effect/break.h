// breaking a unit up. nodes of its model fly off in pieces, and each piece is a
// particle of kind EFFECT_BROKEN_PIECE
#ifndef EFFECT_BREAK_H
#define EFFECT_BREAK_H

struct ModelNode;
struct Unit;

// lift: a piece's speed up or down, in units a step
#define BREAK_LIFT_UP 0 // up by 0.1 to 0.15
#define BREAK_LIFT_DOWN 1 // down by up to 0.05
#define BREAK_LIFT_HIGH 2 // up by 0.15 to 0.2

// without a layout the piece tumbles about all three axes
#define BREAK_NO_LAYOUT -1

// split MESH_COMMAND_HIDE nodes into up to eight pieces. layouts 0 through 7
// assign nodes and sides. layout 7 has only seven sides, so the eighth piece
// reads a stray byte. lift and size pass through to unit_piece_throw
//
// scan tilt_mesh_count meshes starting at tilt_mesh_first. the model needs a
// node at the first mesh and another beyond the last. each piece holds at most
// seven nodes and throws the first four. these limits are unchecked
void unit_break_into_pieces(Unit *unit, short layout, short lift, short size);
// throw a piece using the first four nodes in the nonempty, null-terminated
// parts list. side 0 points forward. successive sides turn 45 degrees toward
// local -x. the piece rolls along its path or tumbles for BREAK_NO_LAYOUT.
//
// speed, spin and life use the character kind table even for objects and items.
// only CHAR_HAIKI and CHAR_HAMU use size. they multiply horizontal speed by 1 +
// size / 256 and leave lift unchanged.
//
// CHAR_ARMY and CHAR_M_ARM lose TRAIL_LINES. CHAR_KAGE loses EFFECT_KAGE_GLOW
// and 0x26. each piece emits blood if the unit has an EFFECT_BLOOD record and
// is not CHAR_GUURU
void unit_piece_throw(ModelNode **parts, short size, Unit *unit, short layout,
                      char side, short lift);

#endif
