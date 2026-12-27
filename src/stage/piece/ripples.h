// waves on the hanging wire deform the mesh and move SOBJ_GL_WIRE_HIT_ objects
#ifndef STAGE_PIECE_RIPPLES_H
#define STAGE_PIECE_RIPPLES_H

struct Stage;
struct StagePiece;

// store the active piece, flatten the waves and switch to PIECE_RIPPLES.
// release riders in place even on an unused piece
void piece_ripples_start(StagePiece *pieces, int stage_index, int index);
// step the waves on an active wire unless the world is paused. the waves bend
// the mesh and carry the attached objects while the player hangs on. the code
// assumes the piece has a mesh and a node, and the midpoint of the player's
// hands lies between the ends of the wire. the wire starts at local x = 0
//
// a bug leaves matrix_current set to the inverse of the piece's matrix, or to
// the player's matrix while the player hangs on
void piece_ripples_step(Stage *stage, int stage_index, int index);

#endif
