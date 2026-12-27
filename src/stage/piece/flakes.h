// flakes: pieces that each run a set of flakes, which fall through a cube about
// the piece. some kinds tumble, and some come to rest in boxes
#ifndef STAGE_PIECE_FLAKES_H
#define STAGE_PIECE_FLAKES_H

struct Stage;

// store a piece in use and start its flakes. it becomes PIECE_FLAKES. it must
// have a node. the index in its data must be from -1 to -7, for one of seven
// sets of flakes. neither is checked, here or in the step
void piece_flakes_start(Stage *stage, int stage_index, int index);
// move the flakes on an active piece and queue their draw. pausing or missing
// random tables freezes them
void piece_flakes_step(Stage *stage, int stage_index, int index);

// do nothing. it fills the empty places of handler tables
void nothing(void);

#endif
