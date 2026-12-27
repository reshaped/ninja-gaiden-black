// a store records the translated matrix in piece_matrices and full opacity in
// piece_alphas. a start switches the piece to the kind in its data. unless
// noted, these handlers skip unused pieces
#ifndef STAGE_PIECE_STORE_H
#define STAGE_PIECE_STORE_H

struct Stage;
struct StagePiece;

// store the piece, then make it PIECE_STILL
void piece_store(StagePiece *pieces, int stage_index, int index);
// store the piece, and leave its kind
void piece_store_every_step(StagePiece *pieces, int stage_index, int index);
// store the piece with an alpha of 0
void piece_store_transparent(StagePiece *pieces, int stage_index, int index);
// store the piece with its data's float as the alpha, or 0.95 with no data
void piece_store_alpha(StagePiece *pieces, int stage_index, int index);
// leave the piece unrotated. odd frames choose a random alpha below 0.4 and
// even frames keep it
void piece_store_flicker(StagePiece *pieces, int stage_index, int index);
// start unrotated at full opacity. past half a turn of camera pitch, face the
// camera with up to five degrees of tilt. the camera-facing matrix remains
// current even for an unused piece
void piece_store_tilted(StagePiece *pieces, int stage_index, int index);
// rotate around local z by the angle in the piece data, in radians. each
// unpaused step adds piece_spin_degrees converted to radians. data is required
void piece_store_spin(StagePiece *pieces, int stage_index, int index);
// store the piece, scaled by its data's three floats if it has data, then make
// it PIECE_SCALED_STILL
void piece_store_scaled(StagePiece *pieces, int stage_index, int index);
// stretch along local x and switch to PIECE_STILL. kinds 0x78 through 0x7f use
// scales from 1.07 to 1.42
void piece_store_stretch_78(StagePiece *pieces, int stage_index, int index);
void piece_store_stretch_79(StagePiece *pieces, int stage_index, int index);
void piece_store_stretch_7a(StagePiece *pieces, int stage_index, int index);
void piece_store_stretch_7b(StagePiece *pieces, int stage_index, int index);
void piece_store_stretch_7c(StagePiece *pieces, int stage_index, int index);
void piece_store_stretch_7d(StagePiece *pieces, int stage_index, int index);
void piece_store_stretch_7e(StagePiece *pieces, int stage_index, int index);
void piece_store_stretch_7f(StagePiece *pieces, int stage_index, int index);
// store the piece at its data's scale. in every other turn of the data's phase,
// the scale dips by the data's depth and comes back. the phase stands still
// while the world is paused. a piece with no data or no node is stored at its
// own size
void piece_store_pulse(StagePiece *pieces, int stage_index, int index);

// the next two show and hide the piece whether or not it is in use

// hide the piece until a SOBJ_SWITCH is in move 2. then show it and store it,
// and make it PIECE_STILL, which leaves it shown for good
void piece_store_after_switch(StagePiece *pieces, int stage_index, int index);
// hide the piece, with an alpha of 0, while a SOBJ_SWITCH is in move 2.
// otherwise show it, and store it if it is in use
void piece_store_unless_switch(StagePiece *pieces, int stage_index, int index);

// the next three show and hide the piece's node whether or not the piece is in
// use, and do nothing for a piece without a node. a hidden piece keeps its
// matrix and alpha

// hide the node when the player is in STG_TLNA_02 or STG_TLNA_07 and the
// piece belongs to a different stage. otherwise show and store the piece
void piece_store_unless_player_tlna(Stage *stage, int stage_index, int index);
// show the node and place the piece, leaving its alpha, while
// player_outside_boxes returns 1. otherwise hide the node
void piece_store_outside_boxes(Stage *stage, int stage_index, int index);
// hide the node in scenes 0x3c and 0x3f. otherwise show it and place the piece,
// leaving its alpha
void piece_store_unless_scenes_3c_3f(Stage *stage, int stage_index, int index);

// test the player's first part against a box rotated about y in the current
// MapFrame. two faces ignore the rotation, so points near them can be
// misclassified

// return 0 while the player is in either of two boxes, and 1 otherwise
int player_outside_boxes(void);
// hide the piece with zero alpha while the player is inside the box for its
// kind
void piece_store_hidden_in_box_62(StagePiece *pieces, int stage_index,
                                  int index);
void piece_store_hidden_in_box_69(StagePiece *pieces, int stage_index,
                                  int index);

// each start reads a required record that supplies the new kind and map data
// offset. if the stage is active, run the new kind immediately

// override fog, depth writes and stencil settings on every mesh material.
// a value of -1 preserves that field. assumes the mesh exists
void piece_start_materials(Stage *stage, int stage_index, int index);
// first store the piece, scaled by the record's three floats
void piece_start_scaled(Stage *stage, int stage_index, int index);
// apply the record's scale to the required node
void piece_kind_switch(Stage *stage, int stage_index, int index);

#endif
