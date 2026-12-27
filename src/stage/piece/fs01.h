// each FS01 piece runs the sprites from one entry in the stage model's FS01
// file. both kinds of sprite rise, drift and fade
#ifndef STAGE_PIECE_FS01_H
#define STAGE_PIECE_FS01_H

struct Stage;

// store a piece in use and start its sprites. the piece becomes PIECE_FS01. it
// must have a mesh and a node. neither piece_fs01_start nor piece_fs01_step
// checks for them
void piece_fs01_start(Stage *stage, int stage_index, int index);
// update sprites once per unpaused frame and queue their draw. models with both
// random tables suppress all sprites. a visible piece with no sprites still
// draws its mesh once at the node
void piece_fs01_step(Stage *stage, int stage_index, int index);

#endif
