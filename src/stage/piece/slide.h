// scroll along x between two bounds with a local fog override
#ifndef STAGE_PIECE_SLIDE_H
#define STAGE_PIECE_SLIDE_H

struct StagePiece;

// store the piece, and make it PIECE_SLIDE
void piece_slide_start(StagePiece *pieces, int stage_index, int index);
// move at the specified speed, wrapping to the opposite bound. pausing stops
// movement. draw with the indexed map fog. requires a node and data. with one
// or two command slots left the writes overrun the pool
void piece_slide_step(StagePiece *pieces, int stage_index, int index);

#endif
