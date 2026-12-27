// pieces shown and hidden by the camera's place, the scene, signals, another
// piece, the pyramid or CHAR_S_ARU. some are moved or faded instead. unless a
// comment says otherwise, a function runs for a piece in use with a node
#ifndef STAGE_PIECE_SHOWN_H
#define STAGE_PIECE_SHOWN_H

struct Stage;
struct StagePiece;

// CameraBoxes' kinds. any other is taken for CAMERA_BOXES_INSIDE
#define CAMERA_BOXES_INSIDE 0 // shown while the camera is in a box
#define CAMERA_BOXES_OUTSIDE 1 // shown while the camera is in none

// a box from position by extent, turned about z, x and y, in degrees
struct BoxPlacement {
    float position[3];
    char unk_c[4];
    float extent[3];
    char unk_1c[4];
    float angles[3];
    char unk_2c[4];
};

// a BoxPlacement packed without its pads
struct CameraBox {
    float position[3];
    float extent[3];
    float angles[3];
};

// a PIECE_BOXES piece's data, or an OCP2 piece's boxes. pieces may share one
struct CameraBoxes {
    int relocated;
    int kind; // a CAMERA_BOXES_ value
    unsigned int count;
    // an offset in the map file's data until relocated is set
    CameraBox *boxes;
    int frame; // system_state.frame_count when shows was worked out
    int shows; // whether the piece is shown
};

// a part of a scene in which a piece is hidden: while scene_clock + 1 is from
// first to last. a PIECE_SPANS piece's data is a run of them, and so are an
// OCP2 piece's spans. a scene of -1 ends the run
struct SceneSpan {
    int scene;
    unsigned int first;
    unsigned int last;
};

// two flags of the pyramid. scroll.h has a third, pyramid_move_not_6_8. the
// pyramid's stage sets them all (stage/set/pyramid.h)

// 1 once the pyramid has been in move 2, 3 or 4, and always from chapter 14
extern unsigned char pyramid_moved_2_4;
// 0 while the pyramid is in move 2 or 3, and 1 in any other move
extern unsigned char pyramid_move_not_2_3;

// the next four need no node. each start stores the piece, whose new kind runs
// the step of the same name. a paused world stops the steps

void piece_boxes_start(StagePiece *pieces, int stage_index, int index);
// show or hide the piece by whether the camera is in one of its boxes
void piece_boxes_step(StagePiece *pieces, int stage_index, int index);
void piece_spans_start(StagePiece *pieces, int stage_index, int index);
// hide the piece in its spans, and show it in the rest of their scenes
void piece_spans_step(StagePiece *pieces, int stage_index, int index);

// all three require a node. store active pieces and process data whenever
// present, even for inactive pieces

// show the node while one of the data's four signals is up, and hide it
// otherwise. the data may ask for the reverse
void piece_store_by_signals(Stage *stage, int stage_index, int index);
// drift toward the offset while the signal is raised and back when clear. a
// pause draws the piece at its original position
void piece_signal_drift_step(Stage *stage, int stage_index, int index);
// hide the node while the piece the data names, by stage and mesh, is shown
void piece_store_unless_mesh_shown(Stage *stage, int stage_index, int index);

// store the piece, and hide its node or show it. the _once forms then make it
// PIECE_STILL
void piece_store_hidden(StagePiece *pieces, int stage_index, int index);
void piece_store_shown(StagePiece *pieces, int stage_index, int index);
void piece_store_hidden_once(StagePiece *pieces, int stage_index, int index);
void piece_store_shown_once(StagePiece *pieces, int stage_index, int index);
// take 0.1 off the piece's alpha, down to 0
void piece_fade_out(StagePiece *pieces, int stage_index, int index);

// the next five each show the node while a condition holds, and hide it
// otherwise. the piece is stored while its node shows, but not in the step that
// shows it

// while pyramid_move_not_6_8 is set
void piece_store_by_pyramid(StagePiece *pieces, int stage_index, int index);
// while pyramid_in_move_b gives 1 (stage/set/pyramid.h). the first of the two
// turns the piece to face the camera. it leaves matrix_current as
// camera_facing_matrix does, even for a piece not in use
void piece_billboard_by_pyramid_in_move_b(StagePiece *pieces, int stage_index,
                                          int index);
void piece_store_by_pyramid_in_move_b(StagePiece *pieces, int stage_index,
                                      int index);
// while pyramid_in_move_b gives 0 and pyramid_move_not_6_8 is set
void piece_store_unless_pyramid_in_move_b(StagePiece *pieces, int stage_index,
                                          int index);
// while pyramid_move_not_6_8 is set and pyramid_moved_2_4 is clear
void piece_store_until_pyramid_moved(StagePiece *pieces, int stage_index,
                                     int index);
// while pyramid_move_not_6_8 is clear, face the camera from one of four map
// points. even an inactive piece leaves the camera-facing matrix current.
// requires data but no node. alpha remains zero, so the piece never appears
void piece_billboard_at_pyramid_point(StagePiece *pieces, int stage_index,
                                      int index);

// store the piece and show its node, but hide it while a unit is CHAR_S_ARU
void piece_store_unless_s_aru(StagePiece *pieces, int stage_index, int index);

#endif
