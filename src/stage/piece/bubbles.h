// bubbles: pieces that each run a cloud of bubbles, which rise and drift in the
// camera's water fog. a cloud is an entry of the stage model's BBL1 file, or a
// default one
#ifndef STAGE_PIECE_BUBBLES_H
#define STAGE_PIECE_BUBBLES_H

struct Stage;

// store a piece in use and start its bubbles. nothing checks that the entry its
// data names exists
void piece_bubbles_start(Stage *stage, int stage_index, int index);
// while the sphere is in view, queue the bubbles and step their entry, at most
// once per frame. out of view or paused, they freeze. motion stops if both
// random tables contain RANDOM_TABLE_MASK + 1 values. requires a node and mesh.
// with one or two command slots left, the writes overrun the pool
void piece_bubbles_step(Stage *stage, int stage_index, int index);

#endif
