// pieces turn to face the camera and fade as they turn away. each step sets the
// matrix and alpha if the piece is in use and has data. the data gives points
// and directions in the coordinate space of the stage's MapFrame (map/frame.h)
#ifndef STAGE_PIECE_FACING_H
#define STAGE_PIECE_FACING_H

struct Stage;

// turn a ribbon, which runs from one point to another, about its length. it
// fades out as the camera comes round to its up side or looks along it
void piece_ribbon_step(Stage *stage, int stage_index, int index);
// match the camera heading and pitch. brightest head-on, invisible from the
// side or behind
void piece_facing_flare_step(Stage *stage, int stage_index, int index);
// turn a quad about its axis. it fades as the camera looks along the axis
void piece_axis_quad_step(Stage *stage, int stage_index, int index);

#endif
