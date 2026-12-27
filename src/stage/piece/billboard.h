// billboards are pieces that turn with the camera instead of following their
// own matrix. an upright billboard takes only the camera's heading. a tilted
// one takes that heading and a fixed pitch. any other takes both heading and
// pitch from the camera. pieces not in use don't turn
#ifndef STAGE_PIECE_BILLBOARD_H
#define STAGE_PIECE_BILLBOARD_H

struct StagePiece;

// turn the piece by the camera's heading, with an alpha of 1
void piece_store_billboard_upright(StagePiece *pieces, int stage_index,
                                   int index);
// turn it by camera_facing_matrix, with an alpha of 1. the turn is left as the
// current matrix, even for a piece not in use
void piece_store_billboard(StagePiece *pieces, int stage_index, int index);

// turn it as the two above do, and leave its alpha alone. each start also puts
// the piece's texture animations at random entries
void piece_billboard_upright_start(StagePiece *pieces, int stage_index,
                                   int index);
void piece_billboard_upright(StagePiece *pieces, int stage_index, int index);
void piece_billboard_start(StagePiece *pieces, int stage_index, int index);
void piece_billboard(StagePiece *pieces, int stage_index, int index);

// limit the heading to 60 degrees either side of 270, 180 or 90. at exactly
// 210, 240 or 150 degrees respectively, the heading jumps to the opposite
// end of the arc. piece_billboard_held_0 follows the camera without limits
void piece_billboard_held_270(StagePiece *pieces, int stage_index, int index);
void piece_billboard_held_180(StagePiece *pieces, int stage_index, int index);
void piece_billboard_held_0(StagePiece *pieces, int stage_index, int index);
void piece_billboard_held_90(StagePiece *pieces, int stage_index, int index);
// piece_store_billboard, with the heading held within 45 degrees of 180. a turn
// of 35 degrees about x takes the place of the pitch.
// piece_billboard_held_0_tilted doesn't hold the heading
void piece_billboard_held_180_tilted(StagePiece *pieces, int stage_index,
                                     int index);
void piece_billboard_held_0_tilted(StagePiece *pieces, int stage_index,
                                   int index);

#endif
