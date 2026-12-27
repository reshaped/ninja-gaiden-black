#include <math.h>
#include <string.h>
#include "camera/aim.h"
#include "camera/mode.h"
#include "camera/pose.h"
#include "camera/request.h"
#include "camera/rig.h"
#include "camera/subject.h"
#include "camera/view.h"
#include "collision/probe.h"
#include "game/pad_control.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "unit/part.h"
#include "unit/unit.h"
#include "camera/target/values.inc"

// CAMERA_MODE_FOE's orbit: its tilt, its turn past the way to the foe, and the
// eye's least distance
int foe_tilt = FOE_TILT_INITIAL;
int foe_turn = FOE_TURN_INITIAL;
float foe_distance_least = FOE_DISTANCE_LEAST_INITIAL;

#define FOE_EASE 4.0F
// shares of the distance from the subject's point to the foe's point: how far
// the target lies toward the foe, and how far the eye lies from the target
#define FOE_TARGET_SHARE 0.3F
#define FOE_DISTANCE_SHARE 0.8F

void camera_rig_foe(CameraRig *rig)
{
    CameraSubjectView *view = &rig->system->view;
    rig->starting = 0;
    camera_rig_rates_reset(rig);
    CameraPose *limit = &rig->limit;
    memset(&rig->slack, 0, sizeof(CameraPose));
    memset(limit, 0, sizeof(CameraPose));
    limit->target.w = 1.0F;
    limit->eye.w = 1.0F;
    rig->cut = 0;
    rig->divisor.target.x = rig->divisor.target.y = rig->divisor.target.z =
        FOE_EASE;
    rig->divisor.distance = FOE_EASE;
    rig->approaching = 1;
    rig->divisor.tilt = rig->divisor.turn = FOE_EASE;
    rig->goal.roll = 0.0F;
    rig->pose_solve = CAMERA_POSE_EYE_FROM_ORBIT;
    if (!pad_control.foe) {
        rig->goal_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
        vector_copy(&rig->goal.eye, &view->eye);
        vector_copy(&rig->goal.target, &view->target);
    } else {
        Vector from;
        Vector blend;
        Vector ahead;
        Vector apart;
        float tilt, turn;
        point_set(&ahead, 0.0F, 0.0F, 1.0F);
        rig->goal_solve = CAMERA_POSE_EYE_FROM_ORBIT;
        vector_copy(&from, &rig->system->view.point);
        Vector *foe_point = &rig->modes.foe_point;
        unit_focus_point(foe_point, pad_control.foe);
        vector_blend(&blend, foe_point, &from, FOE_TARGET_SHARE);
        vector_copy3(&rig->goal.target, &blend);
        vector_subtract(&apart, foe_point, &from);
        vector_turn_and_tilt(&ahead, &apart, &tilt, &turn);
        float distance = vector_distance(foe_point, &from) * FOE_DISTANCE_SHARE;
        rig->goal.distance =
            distance > foe_distance_least ? distance : foe_distance_least;
        rig->goal.tilt = foe_tilt;
        rig->goal.turn = angle_from_radians_by_reciprocal(turn) + foe_turn;
    }
    // @bug logic: no input selects PAD_CONTROL_KEEP_ORBIT. after one step
    // in foe view the camera requests the starting view again
    if (rig->system->view.control_action != PAD_CONTROL_KEEP_ORBIT) {
        camera_rig_request(rig->index, 0, CAMERA_MODE_START);
    }
}

// use the model's first point in world space for aim targets and the
// unit's focus point otherwise
void unit_aim_point(Unit *unit, Vector *to)
{
    if (!unit_is_aim_target(unit)) {
        unit_focus_point(to, unit - units);
        return;
    }
    int part = 0;
    Vector point = {0.0F, 0.0F, 0.0F, 1.0F};
    if (unit->model) {
        part = model_file_point(&point.x, unit->model->file, 0);
        // @bug logic: unit_focus_part's part is dropped. for a model with no
        // points, part stays -1 and names the unit's own matrix from two steps
        // before, not the focus part's
        if (part < 0) {
            unit_focus_part(unit - units);
        }
    }
    matrix_stack_push();
    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES + part],
                   &matrix_current);
    matrix_current_transform_point(&to->x, &point.x);
    matrix_pop(1);
}

#define CROWD_EASE 8.0F
// maximum distance from the subject for inclusion in the crowd average.
// aim targets use the larger radius
#define CROWD_REACH 6.0F
#define CROWD_REACH_AIM 100.0F
// an eye or an aim this near the subject leaves the aim on the subject
#define CROWD_LENGTH_LEAST 0.01F
// measure aim and frame edge from this far behind the subject
#define CROWD_BEHIND 1.0F

// aim halfway between the subject and the mean position of nearby foes.
// without foes, aim at the subject. pull the aim back if the subject would
// leave the frame. a point directly beyond the subject stays in place
void target_toward_crowd(CameraRig *rig)
{
    CameraPose *goal = &rig->goal;
    CameraSubjectView *view = &rig->system->view;
    int subject = camera_system.subject.unit;
    Vector aim;
    point_set(&aim, 0.0F, 0.0F, 0.0F);
    int count;
    Vector apart;
    Vector point;
    int i;
    for (i = 0, count = 0; i < UNITS; i++) {
        if (i == subject) {
            continue;
        }
        if (unit_is_live_foe(i)) {
            float reach =
                !unit_is_aim_target(&units[i]) ? CROWD_REACH : CROWD_REACH_AIM;
            unit_aim_point(&units[i], &point);
            vector_subtract(&apart, &view->point, &point);
            if (sqrt(vector_dot_inline(&apart, &apart)) > reach) {
                continue;
            }
            vector_add(&aim, &point, &aim);
            count++;
        }
    }
    if (!count) {
        vector_copy(&aim, &view->point);
    } else {
        vector_scale(&aim, &aim, 1.0F / count);
        vector_add(&aim, &view->point, &aim);
        vector_scale(&aim, &aim, 0.5F);
        {
            Vector to_eye;
            Vector to_aim;
            Vector turned;
            Vector axis;
            vector_subtract(&apart, &aim, &goal->eye);
            float distance_squared = vector_dot_inline(&apart, &apart);
            CameraPose cone;
            vector_copy3(&cone.target, &aim);
            vector_copy(&cone.eye, &goal->eye);
            cone.fov = goal->fov;
            if (!(view_cone_fit_distance(&cone, &view->point, true) <
                  sqrt(distance_squared))) {
                vector_subtract(&to_eye, &goal->eye, &view->point);
                vector_subtract(&to_aim, &aim, &view->point);
                float eye_length = sqrt(vector_dot_inline(&to_eye, &to_eye));
                float aim_length = sqrt(vector_dot_inline(&to_aim, &to_aim));
                if (eye_length < CROWD_LENGTH_LEAST ||
                    aim_length < CROWD_LENGTH_LEAST) {
                    vector_copy(&aim, &view->point);
                } else {
                    vector_set_length(&to_aim, &to_aim,
                                      aim_length + CROWD_BEHIND);
                    Vector behind;
                    vector_subtract(&behind, &aim, &to_aim);
                    // a half turn comes out as -pi, and fails the test for an
                    // aim straight beyond the subject. length is then below 0,
                    // so the aim stays all the same
                    float between;
                    {
                        Vector eye_direction;
                        Vector aim_direction;
                        vector_normalize(&eye_direction, &to_eye);
                        vector_normalize(&aim_direction, &to_aim);
                        between = angle_radians((short)vector_angle_units(
                            &aim_direction, &eye_direction));
                    }
                    float half = goal->fov * 0.5F;
                    if (!(between >= HALF_TURN_RADIANS - half &&
                          between <= HALF_TURN_RADIANS + half)) {
                        vector_cross_inline(&axis, &to_aim, &to_eye);
                        vector_normalize(&axis, &axis);
                        matrix_push_base();
                        float cone_half = goal->fov * 0.5F;
                        matrix_rotate_axis_in(&matrix_current, &axis.x,
                                              sin(cone_half), cos(cone_half));
                        matrix_current_transform_direction(&turned.x,
                                                           &to_eye.x);
                        matrix_pop(1);
                        float length = sin(between) /
                                       sin(goal->fov * 0.5F + between) *
                                       eye_length;
                        if (!(length < 0.0F)) {
                            vector_set_length(&turned, &turned, length);
                            Vector edge;
                            vector_subtract(&edge, &goal->eye, &turned);
                            Vector from_aim;
                            vector_subtract(&from_aim, &aim, &behind);
                            {
                                Vector from_edge;
                                vector_subtract(&from_edge, &edge, &behind);
                                if (!(vector_length(&from_aim) <=
                                      vector_length(&from_edge))) {
                                    vector_copy3(&aim, &edge);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    float_approach(&goal->target.x, aim.x, 0.0F, CROWD_EASE, 0.0F);
    float_approach(&goal->target.y, aim.y, 0.0F, CROWD_EASE, 0.0F);
    float_approach(&goal->target.z, aim.z, 0.0F, CROWD_EASE, 0.0F);
}

// fall back to point 0 if no path point is closer than this to the subject
#define PATH_FAR 10000.0F
// how goal_along_path updates the target as the eye moves
#define PATH_TARGET_KEEP 0 // target_toward_crowd eases from the previous target
#define PATH_TARGET_SUBJECT 1 // aim at the subject
#define PATH_TARGET_POINTS 2 // blend path points with the eye weights

// blend the eye positions at the nearest path point and its neighbour.
// advance the pair when the subject passes the neighbour's projection onto
// the line between its own neighbours
//
// the nearest eye has full weight beyond its endpoint. the weight decreases
// to half at the midpoint and stays there past it
void goal_along_path(CameraRig *rig, char target_by)
{
    unsigned char unit = camera_system.subject.unit;
    CameraPathPoint *points = rig->modes.target.path;
    if (!points) {
        return;
    }
    unsigned short count = rig->modes.target.path_count;
    Vector subject;
    matrix_push(&map_frames[map_frame_current].from_world);
    point_transform_inline(&subject.x, units[unit].position, &matrix_current);
    matrix_pop(1);
    float best = PATH_FAR;
    unsigned short nearest = 0;
    for (unsigned short i = 0; i < count; i++) {
        Vector delta;
        vector_subtract(&delta, &subject, &points->point);
        float distance = sqrt(vector_dot_inline(&delta, &delta));
        if (best > distance) {
            nearest = i;
            best = distance;
        }
        points++;
    }
    points = rig->modes.target.path;
    Vector nearest_point = points[nearest].point;
    unsigned short prev;
    if (nearest == 0) {
        if (rig->modes.target.path_loops) {
            prev = count - 1;
        } else {
            prev = 0;
        }
    } else {
        prev = nearest - 1;
    }
    int last = count - 1;
    unsigned short next;
    if (last <= nearest) {
        if (rig->modes.target.path_loops) {
            next = 0;
        } else {
            next = nearest;
        }
    } else {
        next = nearest + 1;
    }
    // nearest's foot on the line through its neighbours, or nearest itself at
    // an end of the path
    float foot_x, foot_y, foot_z;
    unsigned short other;
    {
        Vector seg;
        Vector v;
        if (prev == nearest || next == nearest) {
            foot_x = nearest_point.x;
            foot_y = nearest_point.y;
            foot_z = nearest_point.z;
        } else {
            Vector n;
            vector_subtract(&seg, &points[next].point, &points[prev].point);
            v.x = nearest_point.x - points[prev].point.x;
            v.y = nearest_point.y - points[prev].point.y;
            v.z = nearest_point.z - points[prev].point.z;
            vector_reject(&n, &seg, &v);
            vector_normalize(&n, &n);
            vector_scale(&v, &n, vector_offset_along(&v, &seg, &n));
            foot_x = nearest_point.x - v.x;
            foot_y = nearest_point.y - v.y;
            foot_z = nearest_point.z - v.z;
        }
        if (prev == nearest) {
            other = next;
        } else if (next == nearest) {
            other = prev;
        } else {
            float along =
                vector_offset_along(&subject, &points[prev].point, &seg);
            other = prev;
            if (!(along < 0.0F)) {
                v.x = foot_x - points[prev].point.x;
                v.y = foot_y - points[prev].point.y;
                v.z = foot_z - points[prev].point.z;
                float length = sqrt(vector_dot_inline(&v, &v));
                other = along > length ? next : prev;
            }
        }
    }
    // an endpoint on an open path lacks a second neighbour. keep the
    // current pair there
    //
    // @hack spelling: all four index order tests use the sign of the
    // difference. the test past the projection reverses the operands
    unsigned short before, middle, after;
    if (other == 0 && nearest == 1) {
        if (!rig->modes.target.path_loops) {
            goto blend;
        }
        before = count - 1;
        after = 1;
        middle = 0;
    } else if (last == other && nearest == 0) {
        // @bug logic: this arm doesn't test path_loops. on a path of two points
        // that doesn't loop, it turns the pair round for a subject nearer point
        // 0, and the eye then stays halfway between the two eyes
        //
        // @bug memory: on a path of one point, before is 0xffff, and the reads
        // below lie past the path's end. the eye comes out the same whatever
        // they hold
        before = other - 1;
        middle = other;
        after = 0;
    } else if (last == other && count - 2 == nearest) {
        if (!rig->modes.target.path_loops) {
            goto blend;
        }
        before = nearest;
        middle = other;
        after = 0;
    } else if (other == 0 && last == nearest) {
        before = nearest;
        after = 1;
        middle = 0;
    } else if (other - nearest < 0) {
        before = other - 1;
        middle = other;
        after = nearest;
    } else {
        before = nearest;
        after = other + 1;
        middle = other;
    }
    {
        Vector seg;
        Vector v;
        Vector n;
        vector_subtract(&seg, &points[after].point, &points[before].point);
        v.x = points[middle].point.x - points[before].point.x;
        v.y = points[middle].point.y - points[before].point.y;
        v.z = points[middle].point.z - points[before].point.z;
        vector_reject(&n, &seg, &v);
        vector_normalize(&n, &n);
        vector_scale(&v, &n, vector_offset_along(&v, &seg, &n));
        // other's foot on the line through its neighbours
        float x = points[middle].point.x - v.x;
        float y = points[middle].point.y - v.y;
        float z = points[middle].point.z - v.z;
        float along =
            vector_offset_along(&subject, &points[before].point, &seg);
        if (along < 0.0F) {
            if ((other == 0 && last == nearest) || other - nearest >= 0) {
                goto blend;
            }
            nearest = middle;
            other = before;
            next = after;
            prev = before;
            foot_x = x;
            foot_y = y;
            foot_z = z;
            vector_copy(&nearest_point, &points[middle].point);
        } else {
            v.x = x - points[before].point.x;
            v.y = y - points[before].point.y;
            v.z = z - points[before].point.z;
            float length = sqrt(vector_dot_inline(&v, &v));
            if (along > length) {
                if (last == other && nearest == 0) {
                    goto blend;
                }
                if (!(other == 0 && last == nearest) && nearest - other >= 0) {
                    goto blend;
                }
                nearest = middle;
                other = after;
                prev = before;
                next = after;
                foot_x = x;
                foot_y = y;
                foot_z = z;
                vector_copy(&nearest_point, &points[middle].point);
            } else {
                if (other == 0 && last == nearest) {
                    goto blend;
                }
                if (!(last == other && nearest == 0) && other - nearest >= 0) {
                    goto blend;
                }
                nearest = middle;
                other = before;
                prev = before;
                next = after;
                foot_x = x;
                foot_y = y;
                foot_z = z;
                vector_copy(&nearest_point, &points[middle].point);
            }
        }
    }
blend:
    float weight;
    {
        Vector seg;
        Vector v;
        if (prev == nearest || next == nearest) {
            vector_subtract(&seg, &points[other].point, &nearest_point);
        } else {
            seg.x = points[other].point.x - foot_x;
            seg.y = points[other].point.y - foot_y;
            seg.z = points[other].point.z - foot_z;
        }
        float to_nearest = vector_offset_along(&subject, &nearest_point, &seg);
        vector_add(&v, &nearest_point, &points[other].point);
        vector_scale(&v, &v, 0.5F);
        vector_subtract(&seg, &nearest_point, &v);
        float to_middle = vector_offset_along(&subject, &v, &seg);
        if (to_nearest <= 0.0F) {
            weight = 1.0F;
        } else if (to_middle <= 0.0F) {
            weight = 0.5F;
        } else {
            weight = to_middle * 0.5F / (to_middle + to_nearest) + 0.5F;
        }
    }
    {
        Vector from_nearest;
        Vector from_other;
        vector_copy(&from_nearest, &points[nearest].eye);
        vector_copy(&from_other, &points[other].eye);
        vector_scale(&from_nearest, &from_nearest, weight);
        vector_scale(&from_other, &from_other, 1.0F - weight);
        vector_add(&from_nearest, &from_nearest, &from_other);
        matrix_push(&map_frames[map_frame_current].to_world);
        matrix_current_transform_point(&rig->goal.eye.x, &from_nearest.x);
        matrix_pop(1);
        if (target_by == PATH_TARGET_SUBJECT) {
            vector_copy(&rig->goal.target, &rig->system->view.point);
        } else if (target_by == PATH_TARGET_POINTS) {
            vector_copy(&from_nearest, &points[nearest].point);
            vector_copy(&from_other, &points[other].point);
            vector_scale(&from_nearest, &from_nearest, weight);
            vector_scale(&from_other, &from_other, 1.0F - weight);
            vector_add(&from_nearest, &from_nearest, &from_other);
            matrix_push(&map_frames[map_frame_current].to_world);
            matrix_current_transform_point(&rig->goal.target.x,
                                           &from_nearest.x);
            matrix_pop(1);
        }
    }
    rig->goal_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
    rig->pose_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
}

void camera_rig_target(CameraRig *rig)
{
    CameraPose *goal = &rig->goal;
    CameraSubjectView *view = &rig->system->view;
    if (rig->starting) {
        rig->cut = rig->modes.target.cut;
        rig->starting = 0;
        rig->modes.target.cut = 0;
        vector_copy(&rig->modes.target.kept_target, &rig->pose.target);
        vector_copy(&rig->modes.target.kept_eye, &rig->pose.eye);
        if (rig->cut) {
            kept_view_matrix.kept = 1;
            kept_view_matrix.matrix = camera_matrices.view;
        }
        rig->unk_8ff = 0;
        rig->unk_8fe = 0;
        rig->unwall = 0;
        rig->approaching = rig->modes.target.kind != CAMERA_TARGET_NONE;
    } else {
        rig->cut = 0;
    }
    switch (rig->modes.target.kind) {
    case CAMERA_TARGET_EYE:
        vector_copy(&goal->eye, &rig->modes.target.point);
        vector_copy(&goal->target, &view->point);
        rig->goal_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
        rig->pose_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
        goal->fov = CAMERA_FOV_DEFAULT;
        break;
    case CAMERA_TARGET_EYE_TARGET: {
        CameraPose *pose = &rig->pose;
        vector_copy(&goal->eye, &rig->modes.target.point);
        vector_copy(&goal->target, &rig->modes.target.look_at);
        vector_copy(&pose->eye, &goal->eye);
        vector_copy(&pose->target, &goal->target);
        rig->goal_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
        rig->pose_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
        goal->fov = CAMERA_FOV_DEFAULT;
        break;
    }
    case CAMERA_TARGET_EYE_ORBIT:
        vector_copy(&goal->eye, &rig->modes.target.point);
        vector_copy(&goal->target, &rig->modes.target.look_at);
        camera_pose_solve(goal, CAMERA_POSE_ORBIT_FROM_POINTS);
        vector_copy(&goal->target, &view->point);
        rig->goal_solve = CAMERA_POSE_EYE_FROM_ORBIT;
        rig->pose_solve = CAMERA_POSE_EYE_FROM_ORBIT;
        goal->fov = CAMERA_FOV_DEFAULT;
        break;
    case CAMERA_TARGET_EYE_WIDTH:
        vector_copy(&goal->eye, &rig->modes.target.point);
        vector_copy(&goal->target, &view->point);
        camera_pose_solve(goal, CAMERA_POSE_ORBIT_FROM_POINTS);
        if (0.0F != goal->distance) {
            // @bug logic: the tangent of the ratio, where an arctangent would
            // give an angle. an eye nearer than 0.79 of width can get a field
            // of view over a half turn, or below 0
            goal->fov = tan(rig->modes.target.width / goal->distance);
        } else {
            goal->fov = HALF_TURN_RADIANS;
        }
        rig->goal_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
        rig->pose_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
        break;
    case CAMERA_TARGET_ORBIT:
        goal->tilt = rig->modes.target.orbit_tilt;
        goal->turn = rig->modes.target.orbit_turn;
        goal->distance = rig->modes.target.orbit_distance;
        vector_copy(&goal->target, &view->point);
        rig->goal_solve = CAMERA_POSE_EYE_FROM_ORBIT;
        rig->pose_solve = CAMERA_POSE_EYE_FROM_ORBIT;
        goal->fov = CAMERA_FOV_DEFAULT;
        break;
    case CAMERA_TARGET_PATH:
        goal_along_path(rig, PATH_TARGET_SUBJECT);
        goal->fov = CAMERA_FOV_DEFAULT;
        break;
    case CAMERA_TARGET_PATH_POINTS:
        goal_along_path(rig, PATH_TARGET_POINTS);
        goal->fov = CAMERA_FOV_DEFAULT;
        break;
    case CAMERA_TARGET_PATH_WIDTH:
        goal_along_path(rig, PATH_TARGET_SUBJECT);
        camera_pose_solve(goal, CAMERA_POSE_ORBIT_FROM_POINTS);
        if (0.0F != goal->distance) {
            // @bug logic: a tangent again, as for CAMERA_TARGET_EYE_WIDTH
            goal->fov = tan(rig->modes.target.width / goal->distance);
        } else {
            goal->fov = HALF_TURN_RADIANS;
        }
        rig->goal_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
        rig->pose_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
        break;
    case CAMERA_TARGET_SUBJECT_SPACE: {
        Matrix *view_matrix = &rig->system->view.unit_matrix;
        unsigned char subject = camera_system.subject.unit;
        Vector at;
        Vector from;
        vector_copy(&at, &rig->modes.target.look_at);
        vector_copy(&from, &rig->modes.target.point);
        matrix_push(0);
        matrix_load_at(view_matrix, units[subject].position);
        matrix_current_transform_point_in_place(&at.x);
        matrix_current_transform_point_in_place(&from.x);
        matrix_pop(1);
        vector_copy3(&goal->target, &at);
        vector_copy3(&goal->eye, &from);
        vector_copy3(&rig->pose.target, &at);
        vector_copy3(&rig->pose.eye, &from);
        rig->goal_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
        rig->pose_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
        goal->fov = CAMERA_FOV_DEFAULT;
        break;
    }
    case CAMERA_TARGET_UNIT_SPACE: {
        unsigned char unit = rig->modes.target.unit;
        unsigned char subject = camera_system.subject.unit;
        if (unit == CAMERA_REQUEST_SUBJECT ||
            units[unit].family == UNIT_NO_FAMILY) {
            unit = subject;
        }
        Vector from;
        vector_copy(&from, &rig->modes.target.point);
        matrix_push(0);
        matrix_load_at(&units[unit].matrices[0], units[unit].position);
        matrix_current_transform_point(&goal->eye.x, &from.x);
        matrix_pop(1);
        vector_copy(&goal->target, &view->point);
        rig->goal_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
        rig->pose_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
        goal->fov = CAMERA_FOV_DEFAULT;
        break;
    }
    case CAMERA_TARGET_CROWD:
        goal->fov = CAMERA_FOV_DEFAULT;
        vector_copy(&goal->eye, &rig->modes.target.point);
        target_toward_crowd(rig);
        rig->goal_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
        rig->pose_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
        break;
    case CAMERA_TARGET_PATH_CROWD:
        goal_along_path(rig, PATH_TARGET_KEEP);
        goal->fov = CAMERA_FOV_DEFAULT;
        target_toward_crowd(rig);
        break;
    // @hack redundant: the default case is empty and the switch needs none
    default:;
    }
    rig->unk_8fa = 0;
    memset(&rig->slack, 0, sizeof(CameraPose));
    rig->slack.target.x = rig->slack.target.y = rig->slack.target.z =
        rig->modes.target.target_slack;
    rig->slack.eye.x = rig->slack.eye.y = rig->slack.eye.z =
        rig->modes.target.eye_slack;
    camera_rig_eye_unwall(rig);
}

#define VOLUME_MARGIN 0.3F

void camera_rig_eye_settle(CameraRig *rig)
{
    Vector raised;
    Vector hit;
    Vector *eye = &rig->goal.eye;
    if (rig->system->view.underwater == 1) {
        if (point_raise_to_volume_top(&raised, eye)) {
            return;
        }
        if (!point_raise_to_volume_top(&raised, &eye[1])) {
            return;
        }
        raised.x = eye->x;
        raised.y -= VOLUME_MARGIN;
    } else {
        if (!point_raise_to_volume_top(&raised, eye)) {
            return;
        }
        raised.x = eye->x;
        raised.y += VOLUME_MARGIN;
    }
    raised.z = eye->z;
    if (probe_segment_sight(&eye[1].x, &raised.x, &hit, 0, 0, 0)) {
        // @bug logic: subtracting the vector back toward the target moves
        // the eye past the hit. the surface then hides the target
        vector_subtract(&raised, &eye[1], &hit);
        vector_scale(&raised, &raised, FOLLOW_STOP_SHORT);
        vector_subtract(&raised, &hit, &raised);
    }
    vector_copy(eye, &raised);
}
