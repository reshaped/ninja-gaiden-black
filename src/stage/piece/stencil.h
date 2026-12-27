// pieces that mark the stencil where they draw, and pieces drawn only where
// nothing is marked. the mark is bit 0x80
//
// each function stores a piece in use, and sets the states for its draw. the
// draw puts the old states back. the piece's node must not be null, unchecked.
// where the frame's pools of states are spent, the piece draws as any other
#ifndef STAGE_PIECE_STENCIL_H
#define STAGE_PIECE_STENCIL_H

struct StagePiece;

// draw the piece into the stencil alone: it writes neither colour nor z
void piece_stencil_mark(StagePiece *pieces, int stage_index, int index);
// draw only where the stencil bit is clear. preserve the stencil
void piece_stencil_masked(StagePiece *pieces, int stage_index, int index);

#endif
