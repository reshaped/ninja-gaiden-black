// a level from 0 to 1 controls mesh shape. it rises as the player moves away
// and falls on approach. the handlers require a node and ignore the used flag.
// draw active pieces with their original matrices. pieces without data only
// draw
#ifndef STAGE_PIECE_LEVELS_H
#define STAGE_PIECE_LEVELS_H

struct StagePiece;

// update the level unless paused and apply it to the node's morph. cap it at
// 0.5 above the lower of two neighbors. neighbors already updated this frame
// contribute their previous morph weights, making the result order-dependent.
// requires a mesh
void piece_level_by_player_distance(StagePiece *pieces, int stage_index,
                                    int index);
// blend the two levels updated by piece_level_by_player_distance to set point
// heights for the node's first morph
void piece_points_level(StagePiece *pieces, int stage_index, int index);

#endif
