// billboard matrices face the camera. functions with an int result always
// return 0
#ifndef RENDER_BILLBOARD_H
#define RENDER_BILLBOARD_H

struct Matrix;
struct Vector;

// make a matrix at position that faces the camera, turned only about axis. its
// z axis lies along axis, and is height long. its y axis faces the camera. x
// and y are each width long
int matrix_axis_billboard(Matrix *to, const float *position, const Vector *axis,
                          float width, float height);
// make a matrix turned as the camera is, but for its roll. it lies distance
// from point, on the way to the camera. a scale of 0 is taken as 3.
// matrix_current is left a copy of *to
int matrix_billboard(Matrix *to, const Vector *point, float scale,
                     float distance);
// build a camera-facing matrix at the given distance. x and y offset it across
// the view plane. a scale of 1 equals half the view height measured one unit
// from the camera, regardless of distance
void matrix_camera_plane(Matrix *to, float scale_x, float scale_y, float x,
                         float y, float distance);

#endif
