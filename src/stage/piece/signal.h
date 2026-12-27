// pieces of water, which signals show and hide, and pieces that draw in a fog
// or change one. each start stores a piece in use. the piece's new kind runs
// the step of the same name. each step runs for a piece in use
#ifndef STAGE_PIECE_SIGNAL_H
#define STAGE_PIECE_SIGNAL_H

struct Stage;
struct StagePiece;

// run piece_store for a piece in use (stage/piece/store.h)
void piece_store_if_used(StagePiece *pieces, int stage_index, int index);

// water starts set the mesh materials. the step updates the WaterSurface in the
// piece data when visible. STG_SUIRO_05 signals 1 and 2 control visibility

// follow no signal, and step the surface even while the piece is hidden
void piece_water_start(StagePiece *pieces, int stage_index, int index);
void piece_water_step(StagePiece *pieces, int stage_index, int index);
// hide permanently on either signal for _either, or only on signal 2 for
// _second
void piece_water_until_either_start(StagePiece *pieces, int stage_index,
                                    int index);
void piece_water_until_either_step(StagePiece *pieces, int stage_index,
                                   int index);
void piece_water_until_second_start(StagePiece *pieces, int stage_index,
                                    int index);
void piece_water_until_second_step(StagePiece *pieces, int stage_index,
                                   int index);
// show the piece only while a signal is up, by the same two pairs
void piece_water_while_either_start(StagePiece *pieces, int stage_index,
                                    int index);
void piece_water_while_either_step(StagePiece *pieces, int stage_index,
                                   int index);
void piece_water_while_second_start(StagePiece *pieces, int stage_index,
                                    int index);
void piece_water_while_second_step(StagePiece *pieces, int stage_index,
                                   int index);
// show and offset the piece along its local axes while a signal is raised.
// signal 2 takes priority over signal 1. the _second pair ignores signal 1
void piece_water_moved_start(StagePiece *pieces, int stage_index, int index);
void piece_water_moved_step(StagePiece *pieces, int stage_index, int index);
void piece_water_moved_second_start(StagePiece *pieces, int stage_index,
                                    int index);
void piece_water_moved_second_step(StagePiece *pieces, int stage_index,
                                   int index);

// draw the node with the fog selected by args[0], then restore the previous
// fog. both handlers assume a valid node. camera fog writes two commands and
// table fog writes three. each checks for just one free slot

void piece_table_fog_start(StagePiece *pieces, int stage_index, int index);
// the int is an index in the map's fog file. fog is left enabled
void piece_table_fog_step(StagePiece *pieces, int stage_index, int index);
// a second int of 1 takes the stencil test off the mesh's materials
void piece_camera_fog_start(Stage *stage, int stage_index, int index);
// the int is a slot of camera_water_fog (camera/water.h). where that gives
// null, the old fog stays
void piece_camera_fog_step(StagePiece *pieces, int stage_index, int index);

void piece_fog_change_start(StagePiece *pieces, int stage_index, int index);
// blend between map fog entries one change at a time. a raised signal starts
// the change and clears on completion. pausing holds the blend
void piece_fog_change_step(StagePiece *pieces, int stage_index, int index);

#endif
