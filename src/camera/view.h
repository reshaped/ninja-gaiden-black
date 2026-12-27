#ifndef CAMERA_VIEW_H
#define CAMERA_VIEW_H

#include <math.h>

#include "math/angle.h"
#include "math/matrix.h"
#include "math/vector.h"

// camera_rig_view_take copies the current rig's final pose each step.
// camera_reset sets the near and far planes separately
struct Camera {
    Vector position;
    Vector target;
    int angle_x; // tilt and turn in 16-bit turns
    int angle_y;
    float distance; // from target to position
    float roll; // in radians
    float view_angle; // the vertical field of view, in radians
    float view_near;
    float view_far;
};

extern Camera camera;

// @hack type: also expose the four matrices as an array
struct CameraMatrices {
    union {
        struct {
            Matrix view;
            Matrix projection; // bound to the device
            Matrix rotation; // billboard orientation
            Matrix plain_projection; // always the same as projection
        };
        Matrix matrices[4];
    };
};

extern CameraMatrices camera_matrices;

// after a cut or camera collision, pad_control_step briefly uses the old view
// so stick input keeps its direction
struct KeptViewMatrix {
    Matrix matrix;
    int kept; // set on the step the camera jumps
};

extern KeptViewMatrix kept_view_matrix;

// look at the origin from (0, 0, 10). keep distance unchanged and use the base
// matrix until the first update
void camera_reset(void);
// rebuild both projections and bind projection. the device cache can miss a
// second update in one frame unless another projection was bound in between
void camera_projection_update(void);
// roll is in radians. use +z if eye and target are within 0.0001 units of
// each other. a vertical view leaves the X and Y axes zero
void matrix_look_at(Matrix *to, const Vector *eye, const Vector *target,
                    float roll);
// write the unit vector toward the camera, tilt down from level and turn from
// +z toward +x. tilt incorrectly reads zero directly above or below the camera
void camera_facing(const Vector *from, Vector *to, int *tilt, int *turn);
// @hack link: __forceinline keeps this inline in effect_hit_debris_draw
__forceinline void camera_facing_inline(const Vector *from, Vector *to,
                                        int *tilt, int *turn)
{
    float dx = from->x - camera.position.x;
    float dy = from->y - camera.position.y;
    float dz = from->z - camera.position.z;
    float flat = length_xz(dx, dz);
    vector_subtract(to, &camera.position, from);
    vector_normalize(to, to);
    if (0.0F == dx) {
        if (-dz >= 0.0F) {
            *turn = ANGLE_QUARTER_TURN;
        } else {
            *turn = 3 * ANGLE_QUARTER_TURN;
        }
    } else {
        *turn = (int)(atan2(-dz, dx) * RADIANS_TO_ANGLE);
    }
    *turn -= ANGLE_QUARTER_TURN;
    if (0.0F == flat) {
        *tilt = 0;
    } else {
        *tilt = (int)(atan2(dy, flat) * RADIANS_TO_ANGLE);
    }
}

// test a world-space sphere with radius w. approximate near screen edges
bool camera_sphere_visible(const Vector *sphere);
// scale both screen dimensions by limit
bool camera_sphere_visible_within(const Vector *sphere, float limit);

#endif
