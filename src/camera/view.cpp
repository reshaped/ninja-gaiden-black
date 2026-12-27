#include <d3d8types.h>
#include <math.h>
#include "camera/view.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "render/graphics.h"
#include "render/state_cache.h"

struct CameraProjectionShift {
    Vector move;
    Vector scale;
};

// scale the projection at the screen aspect ratio, then apply the screen offset
//
// @hack link: camera_projection_update inlines this twice
static __forceinline void camera_perspective(Matrix *to, const Camera *camera,
                                             const Vector *scale,
                                             const Vector *move)
{
    float aspect = (present_parameters.Flags / D3DPRESENTFLAG_WIDESCREEN) & 1
                       ? ASPECT_WIDE
                       : ASPECT_NARROW;
    float near = camera->view_near;
    float far = camera->view_far;
    float cotangent = 1.0F / tan(camera->view_angle * 0.5F);
    float q = far / (far - near);
    to->_11 = scale->x * (cotangent / aspect);
    to->_12 = 0.0F;
    to->_13 = 0.0F;
    to->_14 = 0.0F;
    to->_21 = 0.0F;
    to->_22 = cotangent * scale->y;
    to->_23 = 0.0F;
    to->_24 = 0.0F;
    to->_31 = move->x;
    to->_32 = -move->y;
    to->_33 = q * scale->z;
    to->_34 = 1.0F;
    to->_41 = 0.0F;
    to->_42 = 0.0F;
    to->_43 = -q * near;
    to->_44 = 0.0F;
}

CameraMatrices camera_matrices;
CameraProjectionShift camera_projection_shift; // always none
Camera camera;
int camera_was_reset; // 1 once camera_reset has run. nothing reads it

void camera_facing(const Vector *from, Vector *to, int *tilt, int *turn)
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
    // @bug logic: a point directly above or below needs a quarter turn
    if (0.0F == flat) {
        *tilt = 0;
    } else {
        *tilt = (int)(atan2(dy, flat) * RADIANS_TO_ANGLE);
    }
}

#define START_DISTANCE 10.0F
#define START_VIEW_DEGREES 35.5F
#define START_NEAR 0.1F
#define START_FAR 16000.0F

void camera_reset(void)
{
    CameraMatrices *matrices = &camera_matrices;
    camera.position.x = 0.0F;
    camera.position.y = 0.0F;
    camera.position.z = START_DISTANCE;
    camera.position.w = 1.0F;
    camera.target.x = 0.0F;
    camera.target.y = 0.0F;
    camera.target.z = 0.0F;
    camera.target.w = 1.0F;
    camera.angle_x = 0;
    camera.angle_y = 0;
    camera.roll = 0.0F;
    camera.view_angle = radians_from_degrees(START_VIEW_DEGREES);
    camera.view_near = START_NEAR;
    camera.view_far = START_FAR;
    camera_projection_shift.move.x = 0.0F;
    camera_projection_shift.move.y = 0.0F;
    camera_projection_shift.move.z = 0.0F;
    camera_projection_shift.scale.x = 1.0F;
    camera_projection_shift.scale.y = 1.0F;
    camera_projection_shift.scale.z = 1.0F;
    matrix_copy_inline(&matrices->view, &matrix_base);
    matrix_copy_inline(&matrices->projection, &matrix_base);
    matrix_copy_inline(&matrices->rotation, &matrix_base);
    matrix_copy_inline(&matrices->plain_projection, &matrix_base);
    camera_was_reset = 1;
}

void camera_projection_update(void)
{
    Matrix *projection = &camera_matrices.projection;
    Camera *camera = &::camera;
    Vector unscaled = {1.0F, 1.0F, 1.0F, 1.0F};
    Vector unmoved = {0.0F, 0.0F, 0.0F, 0.0F};
    camera_perspective(projection, camera, &camera_projection_shift.scale,
                       &camera_projection_shift.move);
    camera_perspective(&camera_matrices.plain_projection, camera, &unscaled,
                       &unmoved);
    // @bug logic: the cache keys projections by address. rebuilding this one in
    // place twice in a frame skips the second device update unless another
    // projection was bound between calls
    projection_set_cached(projection);
}

#define LOOK_AT_ROLL_LEAST 1e-30
#define LOOK_AT_NEAR_SQUARED 1e-08

void matrix_look_at(Matrix *to, const Vector *eye, const Vector *target,
                    float roll)
{
    // build with z reversed, then negate the third row after applying roll
    Vector from = *eye;
    Vector y;
    y.x = 0.0F;
    y.y = 1.0F;
    y.z = 0.0F;
    y.w = 1.0F;
    Vector at = *target;
    at.z = -at.z;
    from.z = -from.z;
    roll = -roll;
    if (ABS(roll) < LOOK_AT_ROLL_LEAST) {
        roll = 0.0F;
    }
    Vector z;
    z.x = at.x - from.x;
    z.y = at.y - from.y;
    z.z = at.z - from.z;
    z.w = 1.0F;
    if (vector_dot_inline(&z, &z) < LOOK_AT_NEAR_SQUARED) {
        z.z = -1.0F;
    }
    vector_normalize(&z, &z);
    Vector x;
    vector_cross_inline(&x, &y, &z);
    vector_normalize(&x, &x);
    x.w = 1.0F;
    vector_cross_inline(&y, &z, &x);
    to->_11 = x.x;
    to->_21 = x.y;
    to->_31 = x.z;
    to->_41 = -vector_dot_inline(&x, &from);
    to->_12 = y.x;
    to->_22 = y.y;
    to->_32 = y.z;
    to->_42 = -vector_dot_inline(&y, &from);
    to->_13 = z.x;
    to->_23 = z.y;
    to->_33 = z.z;
    to->_43 = -vector_dot_inline(&z, &from);
    to->_14 = 0.0F;
    to->_24 = 0.0F;
    to->_34 = 0.0F;
    to->_44 = 1.0F;
    matrix_push_base();
    matrix_rotate_z_radians(roll);
    matrix_product(&matrix_current, to, &matrix_current);
    matrix_copy_inline(to, &matrix_current);
    matrix_pop(1);
    to->_31 = -to->_31;
    to->_32 = -to->_32;
    to->_33 = -to->_33;
    to->_34 = -to->_34;
}

bool camera_sphere_visible(const Vector *sphere)
{
    Vector view;
    matrix_transform_point(&camera_matrices.view, &view.x, &sphere->x);
    float z = view.z;
    if (-z - sphere->w > -camera.view_near) {
        return false;
    }
    if (sphere->w - z < -camera.view_far) {
        return false;
    }
    float half = camera.view_angle * 0.5F;
    float s = sin(half) * sphere->w;
    float c = cos(half) * sphere->w;
    if (s + z < 0.0F) {
        float radius_squared = sphere->w * sphere->w;
        float z_squared = z * z;
        if (view.x * view.x + z_squared > radius_squared) {
            return false;
        }
        if (view.y * view.y + z_squared > radius_squared) {
            return false;
        }
        return true;
    }
    // the square has half-width c and sits s units behind the center along the
    // view direction
    view.z = s + z;
    Vector low;
    vector_copy(&low, &view);
    Vector high;
    vector_copy(&high, &view);
    low.x -= c;
    low.y -= c;
    high.x += c;
    high.y += c;
    point_transform(&low.x, &low.x, &camera_matrices.projection);
    point_transform(&high.x, &high.x, &camera_matrices.projection);
    float inverse = 1.0F / low.w;
    low.x *= inverse;
    low.y *= inverse;
    high.x *= inverse;
    high.y *= inverse;
    if (high.x < -1.0F || low.x > 1.0F || high.y < -1.0F || low.y > 1.0F) {
        return false;
    }
    return true;
}

bool camera_sphere_visible_within(const Vector *sphere, float limit)
{
    Vector view;
    matrix_transform_point(&camera_matrices.view, &view.x, &sphere->x);
    float z = view.z;
    if (-z - sphere->w > -camera.view_near) {
        return false;
    }
    if (sphere->w - z < -camera.view_far) {
        return false;
    }
    float half = camera.view_angle * 0.5F;
    float s = sin(half) * sphere->w;
    float c = cos(half) * sphere->w;
    if (s + z < 0.0F) {
        float radius_squared = sphere->w * sphere->w;
        float z_squared = z * z;
        if (view.x * view.x + z_squared > radius_squared) {
            return false;
        }
        if (view.y * view.y + z_squared > radius_squared) {
            return false;
        }
        return true;
    }
    view.z = s + z;
    Vector low;
    vector_copy(&low, &view);
    Vector high;
    vector_copy(&high, &view);
    low.x -= c;
    low.y -= c;
    high.x += c;
    high.y += c;
    point_transform(&low.x, &low.x, &camera_matrices.projection);
    point_transform(&high.x, &high.x, &camera_matrices.projection);
    float inverse = 1.0F / low.w;
    low.x *= inverse;
    low.y *= inverse;
    high.x *= inverse;
    high.y *= inverse;
    if (high.x < -limit || low.x > limit || high.y < -limit || low.y > limit) {
        return false;
    }
    return true;
}
