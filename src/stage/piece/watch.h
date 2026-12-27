// pieces that turn to watch a unit or the camera, pieces that always face the
// camera, and pieces drawn with a z bias. none of these touches a piece that
// isn't in use
#ifndef STAGE_PIECE_WATCH_H
#define STAGE_PIECE_WATCH_H

struct Stage;
struct StagePiece;

// face the piece along the direction in its data, run its first step and make
// it PIECE_WATCH. it watches the camera for 60 to 299 steps, until it first
// chooses what to watch. a piece with no data isn't even stored
void piece_watch_start(Stage *stage, int stage_index, int index);
// turn toward the target within a 30 degree cone, keeping the piece upright.
// without data, just store the piece. pausing stops the countdown and turn.
//
// choose again every 300 to 419 steps or on losing the target. two rolls in
// four select the player, one the camera and one a random character. the last
// case skips the lowest slot and falls back to the player with fewer than two
// characters
void piece_watch_step(Stage *stage, int stage_index, int index);

// face the piece to the camera, and move it toward the camera by its data's
// first float. the second is its alpha. with no data, it moves by 0.5 and has
// an alpha of 0.995
void piece_store_toward_camera(StagePiece *pieces, int stage_index, int index);
// store the piece, and draw it with the D3DRS_ZBIAS its data gives, an int, or
// 2 with no data. the draw puts the old bias back. the piece's node must not be
// null, unchecked
void piece_store_z_bias(StagePiece *pieces, int stage_index, int index);

#endif
