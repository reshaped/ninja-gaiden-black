// the weather: meshes that fall, streaks that rush by in the wind, and
// lightning. each start stores a piece in use, and makes it the kind that the
// step after it runs. each step runs for a piece in use
#ifndef STAGE_PIECE_WEATHER_H
#define STAGE_PIECE_WEATHER_H

struct Matrix;
struct Stage;
struct StagePiece;

// the first start to take a piece's data also ends the flash and the bolts
void piece_lightning_start(StagePiece *pieces, int stage_index, int index);
// scene 0x42 uses scripted strikes in place of random lightning. flashes can
// blend map lighting and fog only outside scenes. pausing freezes the bolts.
//
// the first piece requesting lightning runs it once per frame. the chapter
// screen and ITEM_DA_STAMP both suppress it
void piece_lightning_step(StagePiece *pieces, int stage_index, int index);

// optional weather settings also run lightning. startup can reset all mesh or
// streak positions and stop the flash. pausing freezes the meshes and streaks

// meshes that fall from the source in the piece's data. they move and draw only
// while the data's sphere is in view
void piece_fall_set_start(Stage *stage, int stage_index, int index);
void piece_fall_set_step(Stage *stage, int stage_index, int index);
// meshes that fall about the camera
void piece_camera_fall_start(Stage *stage, int stage_index, int index);
void piece_camera_fall_step(Stage *stage, int stage_index, int index);
// meshes that sway as they fall about the camera
void piece_camera_sway_start(Stage *stage, int stage_index, int index);
void piece_camera_sway_step(Stage *stage, int stage_index, int index);

// the streaks come from the stage model, and a model without them draws none.
// by a shipped bug, a streak step scales the wind for whatever weather steps
// after it in the frame

// streaks in the box in the piece's data. they move and draw only while the
// data's sphere is in view
void piece_streak_box_start(Stage *stage, int stage_index, int index);
void piece_streak_box_step(Stage *stage, int stage_index, int index);
// streaks about the camera. in scene 4 they take eight settings in turn by
// scene_clock, in place of the data's. after the last, no streak moves or
// draws
void piece_streaks_start(Stage *stage, int stage_index, int index);
void piece_streaks_step(Stage *stage, int stage_index, int index);

// wrap the point into a box from zero to size. into maps world to box space and
// back is its inverse. align both matrices to 16 bytes. each extent must be a
// positive integer
void point_wrap_in_box(float *point, const Matrix *into, const Matrix *back,
                       const float *size);

#endif
