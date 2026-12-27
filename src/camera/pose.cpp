#include <math.h>
#include "camera/pose.h"
#include "math/angle.h"
#include "math/vector.h"

void float_approach(float *value, float target, float slack, float divisor,
                    float limit)
{
    if (0.0F == divisor) {
        return;
    }
    float gap = target - *value;
    if (gap > slack) {
        float step = (gap - slack) / divisor;
        if (0.0F != limit) {
            if (step > limit) {
                step = limit;
            }
            if (step < 0.0F) {
                step = 0.0F;
            }
        }
        *value += step;
    } else if (gap < -slack) {
        float step = (gap + slack) / divisor;
        if (0.0F != limit) {
            if (step > 0.0F) {
                step = 0.0F;
            }
            if (step < -limit) {
                step = -limit;
            }
        }
        *value += step;
    }
}

void angle_approach(int *value, int target, int slack, float divisor, int limit)
{
    if (0.0F == divisor) {
        return;
    }
    int gap = (target - *value) & (ANGLE_TURN - 1);
    if (gap != 0 && slack < gap && ANGLE_TURN - slack > gap) {
        if (gap <= ANGLE_HALF_TURN) {
            int step = (int)((gap - slack) / divisor);
            if (0 != limit) {
                if (step > limit) {
                    step = limit;
                }
                step = step < 0 ? 0 : step;
            }
            *value += step;
        } else {
            int step = (int)((ANGLE_TURN - gap - slack) / divisor);
            if (0 != limit) {
                if (step > limit) {
                    step = limit;
                }
                step = step < 0 ? 0 : step;
            }
            *value -= step;
        }
    }
    *value &= ANGLE_TURN - 1;
}

void camera_pose_solve(CameraPose *pose, int how)
{
    switch (how) {
    case CAMERA_POSE_EYE_FROM_ORBIT: {
        float tilt = angle_radians(pose->tilt);
        float ground = cos(tilt) * pose->distance;
        float turn = angle_radians(pose->turn);
        pose->eye.x = pose->target.x + sin(turn) * ground;
        pose->eye.y = pose->target.y + sin(tilt) * pose->distance;
        pose->eye.z = pose->target.z + cos(turn) * ground;
        break;
    }
    case CAMERA_POSE_ORBIT_FROM_POINTS: {
        float x = pose->eye.x - pose->target.x;
        float z = pose->eye.z - pose->target.z;
        pose->turn = (int)(atan2(x, z) * RADIANS_TO_ANGLE);
        x = x * x + z * z;
        if (0.0F == x) {
            // @bug logic: directly above or below the target, the eye should
            // tilt a quarter turn. substituting a horizontal distance of 1
            // makes the tilt too shallow
            x = 1.0F;
        }
        pose->tilt = (int)(atan2(pose->eye.y - pose->target.y, sqrt(x)) *
                           RADIANS_TO_ANGLE);
        // @hack redundant: the tilt wrapped into one signed turn, which atan2
        // over a ground distance never leaves
        pose->tilt &= ANGLE_TURN - 1;
        if (pose->tilt > ANGLE_HALF_TURN) {
            pose->tilt -= ANGLE_TURN;
        }
        pose->distance = vector_distance(&pose->target, &pose->eye);
        break;
    }
    case CAMERA_POSE_TARGET_FROM_ORBIT: {
        // @hack link: switching sinf and cosf to sin and cos, as used above,
        // changes the code of camera_follow_eye_settle
        float tilt = angle_radians(pose->tilt);
        float ground = cosf(tilt) * pose->distance;
        pose->target.y = pose->eye.y - sinf(tilt) * pose->distance;
        float turn = angle_radians(pose->turn);
        pose->target.x = pose->eye.x - sinf(turn) * ground;
        pose->target.z = pose->eye.z - cosf(turn) * ground;
        break;
    }
    }
}

float distance_xz(float x0, float z0, float x1, float z1)
{
    float x = x1 - x0;
    float z = z1 - z0;
    // @hack link: camera_follow_eye_settle inlines this function. removing the
    // parentheses around the squares changes the generated code there
    return sqrt((x * x) + (z * z));
}

void vector_angles_and_length(int *tilt, int *turn, float *length,
                              const Vector *v)
{
    *turn = (int)(atan2(v->x, v->z) * RADIANS_TO_ANGLE);
    *tilt = (int)(atan2(v->y, length_xz(v->x, v->z)) * RADIANS_TO_ANGLE);
    *length = vector_length(v);
}
