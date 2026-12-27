// the matrices that effects place their meshes with
#ifndef EFFECT_MATRIX_H
#define EFFECT_MATRIX_H

#include "math/matrix.h"
#include "math/vector.h"

// screen alignment is accurate only near this distance from the camera
#define SCREEN_POINT_DISTANCE 0.4F

// align axis with direction, then rotate around it to align other with
// other_direction. use perpendicular directions and two distinct AXIS_ values.
// if the first rotation carries other through the plane of both directions, the
// second rotation can face it away from other_direction. the output keeps the
// base matrix translation
void matrix_aim(Matrix *to, int axis, const Vector *direction, int other,
                const Vector *other_direction);
// point axis along the vector (to - from). the preceding axis (z for AXIS_X)
// faces the camera. the result mirrors the mesh and keeps the base translation
void matrix_along_facing_camera(const float *from, const float *to,
                                Matrix *matrix, int axis);
// place a camera-facing mesh at screen pixel (x, y), distance ahead of the
// camera. alignment drifts away from SCREEN_POINT_DISTANCE. scale controls
// apparent size across view angles
void matrix_screen_point(Matrix *to, float distance, float scale, int x, int y);

#endif
