// points and cones add individual lights. boxes blend whole lighting sets
#ifndef LIGHTING_LIGHT_KINDS_H
#define LIGHTING_LIGHT_KINDS_H

#include "lighting/light_group.h"
#include "math/matrix.h"
#include "math/vector.h"

// start with the node's lighting set. each lighting box redirects these
// pointers to the blended result. directions are unit vectors in map space
extern float *lit_ambient;
extern Vector *lit_directions[LIGHTING_SET_LIGHTS];
extern float *lit_colors[LIGHTING_SET_LIGHTS];
// weight of the last lighting box, never read back
extern float lighting_box_share;
// weights fall from 1 near each point light to 0 at its reach. the last two
// slots stay zero. no draw reads these weights
#define POINT_LIGHT_WEIGHTS 5
extern float point_light_weights[POINT_LIGHT_WEIGHTS];

// point.xyz is the node centre and point.w is its radius. return 1 if the light
// gets a slot. skip black lights and those that miss the node
//
// increment *count for each new slot up to NODE_LIGHT_POINTS. once full,
// replace the farthest light only if the new one is closer
//
// scale multiplies the light colour. ignore_distance uses zero distance for the
// fade but still tests whether the light reaches the node

// the device handles attenuation
int light_point_add(const Vector *point, LightSource *source,
                    int ignore_distance, int *count, float scale);
// fade the entire node by the distance to its centre. if only its edge falls
// within reach, the colour can go negative
int light_attenuated_add(const Vector *point, LightSource *source,
                         int ignore_distance, int *count, float scale);
// same fade as light_attenuated_add. the direction is off by a quarter turn
// about y
int light_aimed_add(const Vector *point, LightSource *source,
                    int ignore_distance, int *count, float scale);
// skip the light while it blinks off. a zero span faults unless paused
int light_pulsing_add(const Vector *point, LightSource *source,
                      int ignore_distance, int *count, float scale);
// the test uses theta as a half-angle. the device uses it as the full inner
// angle. nodes behind the light can pass, and theta above 90 degrees rejects
// every node. ignore_distance leaves the test point uninitialized
int light_cone_add(const Vector *point, LightSource *source,
                   int ignore_distance, int *count, float scale);
// fade by distance from the cone axis. colour reaches zero at source->reach and
// goes negative beyond it
int light_cone_faded_add(const Vector *point, LightSource *source,
                         int ignore_distance, int *count, float scale);
// same cone test, with the flicker of light_pulsing_add
int light_cone_flickering_add(const Vector *point, LightSource *source,
                              int ignore_distance, int *count, float scale);

// blend the box's set into the current lighting by distance and redirect the
// lit_ pointers to the result. both functions return 0
//
// rotating the map frame distorts both distance tests and leaves LIGHT_BOX
// unrotated. translating the frame also breaks the LIGHT_BOX distance test

// light the interior and all points within reach of the box
int lighting_box_add(const Vector *point, LightSource *source);
// extend the box only along the normals of its open faces
int lighting_box_open_add(const Vector *point, LightSource *source);

// one bit per face. _ABOVE marks the high end of an axis, _BELOW the low end
#define CLIP_X_ABOVE 0x1
#define CLIP_X_BELOW 0x2
#define CLIP_Y_ABOVE 0x4
#define CLIP_Y_BELOW 0x8
#define CLIP_Z_ABOVE 0x10
#define CLIP_Z_BELOW 0x20

// transform point by the current matrix and test against the cube from -1 to 1.
// point_clip_code returns a mask of crossed faces, point_outside_unit_cube a
// single flag
void point_clip_code(const float *point, unsigned int *code);
void point_outside_unit_cube(const float *point, int *outside);
// rotate about local x, y and z in order, in degrees. copy the result to a
// 16-byte aligned matrix
void matrix_rotate_degrees_copy(Matrix *to, const float *angles);

#endif
