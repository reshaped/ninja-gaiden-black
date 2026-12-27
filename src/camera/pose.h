// rigs ease each field independently. tilt and turn use math/angle.h units.
// roll and field of view use radians
#ifndef CAMERA_POSE_H
#define CAMERA_POSE_H

#include "math/matrix.h"
#include "math/vector.h"

struct Angles;

// CameraPose's members from tilt to distance
struct CameraPoseOrbit {
    int tilt;
    int turn;
    float unk_08; // 0 in every pose of a rig
    float distance;
};

struct CameraPose {
    union {
        Vector eye;
        float eye_floats[4];
    };
    union {
        Vector target;
        float target_floats[4];
    };
    // camera position relative to the target. tilt and turn are signed after
    // camera_pose_solve and range from 0 to 0xffff after angle_approach
    //
    // @hack type: the union exposes tilt, turn, unk_28 and distance twice,
    // directly on the pose and through orbit
    union {
        struct {
            int tilt; // up from level
            int turn; // from +z toward +x
            float unk_28;
            float distance;
        };
        CameraPoseOrbit orbit;
    };
    float fov; // the vertical field of view
    float roll;
    char pad_38[8];
};

// initial vertical field of view for every rig. most modes use the same 50
// degrees, expressed here in radians
#define CAMERA_FOV_DEFAULT 0.87266463F

// the part of a pose that camera_pose_solve works out from the other two
enum CameraPoseSolve {
    CAMERA_POSE_EYE_FROM_ORBIT, // the eye from the target and the orbit
    CAMERA_POSE_ORBIT_FROM_POINTS, // the orbit from the eye and the target
    CAMERA_POSE_TARGET_FROM_ORBIT // the target from the eye and the orbit
};

// move *value toward target by (distance - slack) / divisor when outside the
// slack range. a nonzero limit caps the step. divisor 0 leaves *value unchanged
void float_approach(float *value, float target, float slack, float divisor,
                    float limit);
// float_approach for an angle, the shorter way round. unless divisor is 0,
// *value ends from 0 to 0xffff
void angle_approach(int *value, int target, int slack, float divisor,
                    int limit);
// bring pose's eye, target and orbit into agreement by how, a CameraPoseSolve.
// CAMERA_POSE_ORBIT_FROM_POINTS gives too little tilt for an eye straight above
// or below the target: it takes the eye to be 1 away across the ground
void camera_pose_solve(CameraPose *pose, int how);
float distance_xz(float x0, float z0, float x1, float z1);
// give v's tilt up from level, its turn from +z toward +x, each signed, and
// its length
void vector_angles_and_length(int *tilt, int *turn, float *length,
                              const Vector *v);
// the way matrix turns +z, as angles from 0 to 0xffff: in x the tilt down from
// level, and in y the turn from +z toward +x. z and pad_c are left unset. a way
// straight up or down gives a tilt of an eighth of a turn, not a quarter
struct Angles matrix_forward_angles(const Matrix *matrix);

#endif
