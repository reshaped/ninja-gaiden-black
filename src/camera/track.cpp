#include <math.h>
#include "camera/mode.h"
#include "camera/rig.h"
#include "camera/track.h"
#include "map/frame.h"
#include "math/curve.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "unit/unit.h"

#define LEG_STEP_PASSES 1 // the passes a step of a leg takes

typedef int (*PointTrackHandler)(CameraPointTrack *track);
typedef int (*ValueTrackHandler)(CameraValueTrack *track);

// CAMERA_TRACK_COMMAND_HOLD's words. a value track's value is at[0]
struct CameraTrackHoldCommand {
    short code;
    short length; // in words
    float at[3];
};

// an eased point track command stores up to four control points
struct CameraTrackLegCommand {
    short code;
    short length; // in words
    int steps;
    int ease; // a CameraTrackEase
    float points[4][3];
};

// the same for a value track
struct CameraValueLegCommand {
    short code;
    short length; // in words
    int steps;
    int ease; // a CameraTrackEase
    float values[4];
};

int point_track_stop(CameraPointTrack *track);
int point_track_hold(CameraPointTrack *track);
int point_track_line(CameraPointTrack *track);
int point_track_curve(CameraPointTrack *track);
int point_track_follow(CameraPointTrack *track);
int point_track_line_on(CameraPointTrack *track);
int point_track_keys(CameraPointTrack *track);
int point_track_bezier_on(CameraPointTrack *track);
int point_track_skip(CameraPointTrack *track);
int point_track_wait(CameraPointTrack *track);
int point_track_aim(CameraPointTrack *track);
int value_track_stop(CameraValueTrack *track);
int value_track_hold(CameraValueTrack *track);
int value_track_line(CameraValueTrack *track);
int value_track_curve(CameraValueTrack *track);
int value_track_line_on(CameraValueTrack *track);
int value_track_wait(CameraValueTrack *track);
int value_track_skip(CameraValueTrack *track);
int value_track_keys(CameraValueTrack *track);
float ease_progress(int step, int steps, int substep, int substeps, int ease);
int point_track_key_point(CameraPointTrack *track, float *out, float t);
int point_track_curve_point(CameraPointTrack *track, float *out, float t);
int point_track_bezier_point(CameraPointTrack *track, float *out, float t);

static inline void point_track_line_point(CameraPointTrack *track, float *out,
                                          float t)
{
    out[0] = (track->to[0] - track->from[0]) * t + track->from[0];
    out[1] = (track->to[1] - track->from[1]) * t + track->from[1];
    out[2] = (track->to[2] - track->from[2]) * t + track->from[2];
}

// how far key lies from the leg's start
static inline float point_track_key_length(const CameraPointTrack *track,
                                           const CameraTrackKey *key)
{
    Vector apart;
    Vector to;
    to.x = key->position[0];
    to.y = key->position[1];
    to.z = key->position[2];
    apart.x = track->start[0] - to.x;
    apart.y = track->start[1] - to.y;
    apart.z = track->start[2] - to.z;
    return sqrt(vector_dot_inline(&apart, &apart));
}

PointTrackHandler point_track_commands[CAMERA_TRACK_COMMANDS] = {
    point_track_stop,  point_track_hold,      point_track_line,
    point_track_curve, point_track_follow,    point_track_line_on,
    point_track_keys,  point_track_bezier_on, point_track_skip,
    point_track_wait,  point_track_aim,
};

ValueTrackHandler value_track_commands[CAMERA_TRACK_COMMANDS] = {
    value_track_stop, value_track_hold,    value_track_line, value_track_curve,
    value_track_skip, value_track_line_on, value_track_keys, value_track_skip,
    value_track_skip, value_track_wait,    value_track_skip,
};

int point_track_step(CameraPointTrack *track)
{
    int placed = 0;
    while (track->pc) {
        short code = *(short *)track->pc;
        if (code >= CAMERA_TRACK_COMMANDS || track->wait > 0) {
            break;
        }
        point_track_commands[code](track);
    }
    switch (track->kind) {
    case CAMERA_TRACK_HOLD:
        floats3_copy(track->point, track->from);
        track->point[3] = 1.0F;
        placed = 1;
        break;
    case CAMERA_TRACK_LINE: {
        float t = ease_progress(track->step, track->steps, track->substep,
                                LEG_STEP_PASSES, track->ease);
        point_track_line_point(track, track->point, t);
        track->point[3] = 1.0F;
        placed = 1;
        break;
    }
    case CAMERA_TRACK_KEYS:
        // a t of 1 is at to_key, so the point jumps from key to key
        point_track_key_point(track, track->point, 1.0F);
        track->point[3] = 1.0F;
        if (track->step >= track->to_key->step) {
            track->keys_passed++;
            track->length += track->to_key->length;
            track->from_key++;
            track->to_key++;
        }
        // @bug logic: a key without CAMERA_TRACK_KEY_PLACES leaves the point in
        // world space but reports success. each step applies the script
        // transform again, so the pose drifts outside the base space
        placed = 1;
        break;
    case CAMERA_TRACK_CURVE: {
        float t = ease_progress(track->step, track->steps, track->substep,
                                LEG_STEP_PASSES, track->ease);
        point_track_curve_point(track, track->point, t);
        track->point[3] = 1.0F;
        placed = 1;
        break;
    }
    case CAMERA_TRACK_BEZIER: {
        float t = ease_progress(track->step, track->steps, track->substep,
                                LEG_STEP_PASSES, track->ease);
        point_track_bezier_point(track, track->point, t);
        track->point[3] = 1.0F;
        placed = 1;
        break;
    }
    case CAMERA_TRACK_UNIT:
        if (!track->space) {
            floats3_copy(track->point, &track->unit_point->x);
        } else {
            matrix_push(0);
            matrix_load(track->space);
            matrix_invert_rigid();
            matrix_current_transform_point(track->point, &track->unit_point->x);
            matrix_pop(1);
        }
        track->point[3] = 1.0F;
        placed = 1;
        break;
    }
    if (track->wait > 0) {
        track->wait_count--;
        if (track->wait_count <= 0) {
            track->wait--;
            track->wait_count = 1;
        }
    }
    if (track->step <= track->steps) {
        track->substep++;
        if (track->substep >= LEG_STEP_PASSES) {
            track->step++;
            track->substep = 0;
        }
    }
    if (track->aim_steps > 0) {
        track->aim_count--;
        if (track->aim_count <= 0) {
            track->aim_steps--;
            track->aim_count = 1;
        }
    }
    if (track->step > track->steps) {
        track->kind_before = track->kind;
        track->kind = CAMERA_TRACK_NONE;
    } else if (track->step >= track->steps && track->substep > 0) {
        track->kind_before = track->kind;
        track->kind = CAMERA_TRACK_NONE;
    }
    return placed;
}

void point_track_place(CameraPointTrack *track, float *to, const float *from)
{
    if (!track->rig->modes.script.follows_unit) {
        matrix_push(&map_frames[map_frame_current].to_world);
        matrix_current_transform_point(to, from);
        to[3] = 1.0F;
        matrix_pop(1);
    } else {
        floats3_copy(to, from);
        to[3] = 1.0F;
    }
}

int point_track_stop(CameraPointTrack *track)
{
    track->kind = CAMERA_TRACK_NONE;
    track->steps = 0;
    track->step = 0;
    track->substep = 0;
    track->pc += ((short *)track->pc)[1];
    return 1;
}

int point_track_hold(CameraPointTrack *track)
{
    CameraTrackHoldCommand *command = (CameraTrackHoldCommand *)track->pc;
    track->steps = 0;
    track->step = 0;
    track->substep = 0;
    track->kind = CAMERA_TRACK_HOLD;
    point_track_place(track, track->start, command->at);
    track->from = track->start;
    track->pc += command->length;
    return 1;
}

int point_track_line(CameraPointTrack *track)
{
    CameraTrackLegCommand *command = (CameraTrackLegCommand *)track->pc;
    track->kind = CAMERA_TRACK_LINE;
    track->steps = command->steps;
    track->step = 0;
    track->substep = 0;
    track->ease = command->ease;
    point_track_place(track, track->start, command->points[0]);
    track->from = track->start;
    point_track_place(track, track->end, command->points[1]);
    track->to = track->end;
    track->pc += command->length;
    return 1;
}

int point_track_curve(CameraPointTrack *track)
{
    CameraTrackLegCommand *command = (CameraTrackLegCommand *)track->pc;
    track->kind = CAMERA_TRACK_CURVE;
    track->steps = command->steps;
    track->step = 0;
    track->substep = 0;
    track->ease = command->ease;
    point_track_place(track, track->start, command->points[0]);
    track->from = track->start;
    point_track_place(track, track->control_1, command->points[1]);
    track->control_1_at = track->control_1;
    point_track_place(track, track->control_2, command->points[2]);
    track->control_2_at = track->control_2;
    point_track_place(track, track->end, command->points[3]);
    track->to = track->end;
    track->pc += command->length;
    return 1;
}

int point_track_follow(CameraPointTrack *track)
{
    int *pc = track->pc;
    track->kind = CAMERA_TRACK_UNIT;
    track->steps = pc[1];
    track->step = 0;
    track->substep = 0;
    track->unit_point = &units[pc[2]].points[pc[3]];
    track->pc = pc + ((short *)pc)[1];
    return 1;
}

// a leg that goes on from the pose starts at step 1, so its first step moves
int point_track_line_on(CameraPointTrack *track)
{
    CameraTrackLegCommand *command = (CameraTrackLegCommand *)track->pc;
    track->kind = CAMERA_TRACK_LINE;
    track->steps = command->steps + 1;
    track->step = 1;
    track->substep = 0;
    track->ease = command->ease;
    track->from = track->start;
    if (!track->space) {
        floats3_copy(track->start, track->driven);
        track->start[3] = 1.0F;
    } else {
        matrix_stack_push();
        matrix_load(track->space);
        matrix_invert_rigid();
        Vector point;
        point.x = track->driven[0];
        point.y = track->driven[1];
        point.z = track->driven[2];
        point.w = 1.0F;
        matrix_current_transform_point(track->start, &point.x);
        track->start[3] = 1.0F;
        matrix_pop(1);
    }
    point_track_place(track, track->end, command->points[0]);
    track->to = track->end;
    track->pc += command->length;
    return 1;
}

#define KEY_LENGTH_SCALE 128.0F

int point_track_keys(CameraPointTrack *track)
{
    CameraTrackKeysCommand *command = (CameraTrackKeysCommand *)track->pc;
    CameraTrackKey *keys = command->keys;
    // @bug memory: with one key, to_key points into the next command. its
    // opcode becomes the step and words 4 through 6 become the position.
    // from_driven also overwrites the low 22 bits of that next command's
    // first argument when storing the length
    track->to_key = keys + 1;
    track->keys_command = command;
    track->keys = keys;
    track->from_key = keys;
    track->length = 0.0F;
    track->kind = CAMERA_TRACK_KEYS;
    track->steps = command->steps;
    track->step = 1;
    track->substep = 0;
    track->keys_passed = 0;
    track->ease = CAMERA_TRACK_EASE_LINEAR;
    if (!command->prepared) {
        // @hack redundant: from_key walked over the keys, then set back
        for (int i = 0; i < command->count; i++) {
            track->from_key++;
        }
        command->prepared = 1;
        track->from_key = keys;
    }
    track->pc += command->length;
    if (command->from_driven) {
        Vector point;
        if (!track->space) {
            floats3_copy(track->start, track->driven);
            track->start[3] = 1.0F;
        } else {
            matrix_stack_push();
            matrix_load(track->space);
            matrix_invert_rigid();
            point.x = track->driven[0];
            point.y = track->driven[1];
            point.z = track->driven[2];
            point.w = 1.0F;
            matrix_current_transform_point(track->start, &point.x);
            track->start[3] = 1.0F;
            matrix_pop(1);
        }
        track->from_key->position[0] = track->start[0];
        track->from_key->position[1] = track->start[1];
        track->from_key->position[2] = track->start[2];
        track->to_key->length = FLOAT_WORD(
            point_track_key_length(track, track->to_key) * KEY_LENGTH_SCALE);
    }
    return 1;
}

// scale small movements past the 1e-8 cutoff in vector_set_length
#define MOVE_SCALE 10000.0F

// extend the first control point along the previous movement direction.
// match the distance from the second control point to the endpoint.
// with no movement, start the curve at the driven point with zero tangent
int point_track_bezier_on(CameraPointTrack *track)
{
    CameraTrackLegCommand *command = (CameraTrackLegCommand *)track->pc;
    track->kind = CAMERA_TRACK_BEZIER;
    track->steps = command->steps + 1;
    track->step = 1;
    track->substep = 0;
    track->ease = command->ease;
    track->from = track->start;
    track->control_1_at = track->control_1;
    floats3_copy(track->start, track->driven);
    track->start[3] = 1.0F;
    track->control_1[0] =
        (track->driven[0] - track->driven_before[0]) * MOVE_SCALE;
    track->control_1[1] =
        (track->driven[1] - track->driven_before[1]) * MOVE_SCALE;
    track->control_1[2] =
        (track->driven[2] - track->driven_before[2]) * MOVE_SCALE;
    track->control_1[3] = 1.0F;
    Vector arrival[3];
    point_track_place(track, &arrival[0].x, command->points[0]);
    point_track_place(track, &arrival[1].x, command->points[1]);
    arrival[2].x = arrival[0].x - arrival[1].x;
    arrival[2].y = arrival[0].y - arrival[1].y;
    arrival[2].z = arrival[0].z - arrival[1].z;
    float reach_squared = vector_dot_inline(&arrival[2], &arrival[2]);
    // control_1 is a float[4], as a Vector would align CameraPointTrack on 16
    // bytes and move CameraScript's members
    if (vector_length((Vector *)track->control_1) != 0.0F) {
        vector_set_length((Vector *)track->control_1,
                          (Vector *)track->control_1, sqrt(reach_squared));
    }
    track->control_1[0] += track->driven[0];
    track->control_1[1] += track->driven[1];
    track->control_1[2] += track->driven[2];
    if (track->space) {
        matrix_stack_push();
        matrix_load(track->space);
        matrix_invert_rigid();
        matrix_current_transform_point_in_place(track->start);
        matrix_current_transform_point_in_place(track->control_1);
        matrix_pop(1);
    }
    point_track_place(track, track->control_2, command->points[0]);
    track->control_2_at = track->control_2;
    point_track_place(track, track->end, command->points[1]);
    track->to = track->end;
    track->pc += command->length;
    return 1;
}

int point_track_skip(CameraPointTrack *track)
{
    track->pc += ((short *)track->pc)[1];
    return 1;
}

int point_track_wait(CameraPointTrack *track)
{
    int *pc = track->pc;
    track->wait = pc[1];
    track->wait_count = 1;
    track->pc = pc + ((short *)pc)[1];
    return 1;
}

int point_track_aim(CameraPointTrack *track)
{
    int *pc = track->pc;
    track->aim_steps = pc[1];
    track->aim_count = 1;
    track->pc = pc + ((short *)pc)[1];
    return 1;
}

int value_track_step(CameraValueTrack *track)
{
    int placed = 0;
    while (track->pc) {
        short code = *(short *)track->pc;
        if (code >= CAMERA_TRACK_COMMANDS || track->wait > 0) {
            break;
        }
        value_track_commands[code](track);
    }
    switch (track->kind) {
    case CAMERA_TRACK_HOLD:
        track->value = *track->from;
        placed = 1;
        break;
    case CAMERA_TRACK_LINE: {
        float t = ease_progress(track->step, track->steps, track->substep,
                                LEG_STEP_PASSES, track->ease);
        track->value = (*track->to - *track->from) * t + *track->from;
        placed = 1;
        break;
    }
    case CAMERA_TRACK_CURVE: {
        Curve curve;
        curve.x1 = 1.0F / 3.0F;
        curve.x2 = 2.0F / 3.0F;
        curve.y[0] = *track->from;
        curve.y[1] = *track->control_1_at;
        curve.y[2] = *track->control_2_at;
        curve.y[3] = *track->to;
        curve.t = ease_progress(track->step, track->steps, track->substep,
                                LEG_STEP_PASSES, track->ease);
        track->value = curve_value(&curve);
        placed = 1;
        break;
    }
    }
    if (track->wait > 0) {
        track->wait_count--;
        if (track->wait_count <= 0) {
            track->wait--;
            track->wait_count = 1;
        }
    }
    if (track->step <= track->steps) {
        track->substep++;
        if (track->substep >= LEG_STEP_PASSES) {
            track->step++;
            track->substep = 0;
        }
    }
    if (track->step > track->steps ||
        (track->step >= track->steps && track->substep > 0)) {
        track->kind = CAMERA_TRACK_NONE;
    }
    return placed;
}

int value_track_stop(CameraValueTrack *track)
{
    track->kind = CAMERA_TRACK_NONE;
    track->steps = 0;
    track->step = 0;
    track->substep = 0;
    track->pc += ((short *)track->pc)[1];
    return 1;
}

int value_track_hold(CameraValueTrack *track)
{
    CameraTrackHoldCommand *command = (CameraTrackHoldCommand *)track->pc;
    track->steps = 0;
    track->step = 0;
    track->substep = 0;
    track->kind = CAMERA_TRACK_HOLD;
    track->from = command->at;
    track->pc += command->length;
    return 1;
}

int value_track_line(CameraValueTrack *track)
{
    CameraValueLegCommand *command = (CameraValueLegCommand *)track->pc;
    track->kind = CAMERA_TRACK_LINE;
    track->steps = command->steps;
    track->step = 0;
    track->substep = 0;
    track->ease = command->ease;
    track->from = &command->values[0];
    track->to = &command->values[1];
    track->pc += command->length;
    return 1;
}

int value_track_curve(CameraValueTrack *track)
{
    CameraValueLegCommand *command = (CameraValueLegCommand *)track->pc;
    track->kind = CAMERA_TRACK_CURVE;
    track->steps = command->steps;
    track->step = 0;
    track->substep = 0;
    track->ease = command->ease;
    track->from = &command->values[0];
    track->control_1_at = &command->values[1];
    track->control_2_at = &command->values[2];
    track->to = &command->values[3];
    track->pc += command->length;
    return 1;
}

int value_track_line_on(CameraValueTrack *track)
{
    CameraValueLegCommand *command = (CameraValueLegCommand *)track->pc;
    track->kind = CAMERA_TRACK_LINE;
    track->steps = command->steps + 1;
    track->step = 1;
    track->substep = 0;
    track->ease = command->ease;
    track->from = &track->start;
    track->start = *track->driven;
    track->to = &command->values[0];
    track->pc += command->length;
    return 1;
}

int value_track_wait(CameraValueTrack *track)
{
    int *pc = track->pc;
    track->wait = pc[1];
    track->wait_count = 1;
    track->pc = pc + ((short *)pc)[1];
    return 1;
}

int value_track_skip(CameraValueTrack *track)
{
    track->pc += ((short *)track->pc)[1];
    return 1;
}

int value_track_keys(CameraValueTrack *track)
{
    // @bug logic: pc stays, so value_track_step runs the command without end
    return 1;
}

// 3t^2 - 2t^3 for t from 0 to 1, mirrored from 1 to 2, and 0 outside
float ease_in_out(float t)
{
    float x = t - 1.0F;
    if (x < -1.0F) {
        return 0.0F;
    }
    if (x < 0.0F) {
        return -2.0F * x * x * x - 3.0F * x * x + 1.0F;
    }
    if (x < 1.0F) {
        return 2.0F * x * x * x - 3.0F * x * x + 1.0F;
    }
    return 0.0F;
}

// how far along a leg is at step of steps, from 0 to 1, by a CameraTrackEase
float ease_progress(int step, int steps, int substep, int substeps, int ease)
{
    float result = 1.0F;
    steps = steps < 1 ? 1 : steps;
    step = step > steps ? steps : step;
    step = step < 0 ? 0 : step;
    substeps = substeps < 1 ? 1 : substeps;
    substep = substep > substeps ? substeps : substep;
    substep = substep < 0 ? 0 : substep;
    float part;
    if (substeps == 1) {
        part = substep;
    } else {
        part = (substep - 1.0F) / substeps;
    }
    float t = (step + part) / steps;
    switch (ease) {
    case CAMERA_TRACK_EASE_LINEAR:
        result = t;
        break;
    case CAMERA_TRACK_EASE_IN:
        result = t * t;
        break;
    case CAMERA_TRACK_EASE_OUT:
        result = 1.0F - (1.0F - t) * (1.0F - t);
        break;
    case CAMERA_TRACK_EASE_IN_OUT:
        result = ease_in_out(t);
        break;
    }
    return result;
}

// interpolate from_key to to_key at t, using the first position alone for a
// single key. leave out untouched if from_key lacks CAMERA_TRACK_KEY_PLACES
int point_track_key_point(CameraPointTrack *track, float *out, float t)
{
    CameraTrackKey *from = track->from_key;
    CameraTrackKey *to = track->to_key;
    if (track->keys_command->count == 1) {
        floats3_copy(out, from->position);
    } else if (track->keys_command->count >= 2 &&
               (from->flags & CAMERA_TRACK_KEY_PLACES)) {
        out[0] = (to->position[0] - from->position[0]) * t + from->position[0];
        out[1] = (to->position[1] - from->position[1]) * t + from->position[1];
        out[2] = (to->position[2] - from->position[2]) * t + from->position[2];
    }
    return 1;
}

// set out to the point t of the way along the leg's cubic, which passes the
// controls at a third and two thirds
int point_track_curve_point(CameraPointTrack *track, float *out, float t)
{
    PointCurve curve;
    curve.x1 = 1.0F / 3.0F;
    curve.x2 = 2.0F / 3.0F;
    curve.t = t;
    vector_set_xyz(&curve.points[0], track->from[0], track->from[1],
                   track->from[2]);
    vector_set_xyz(&curve.points[1], track->control_1_at[0],
                   track->control_1_at[1], track->control_1_at[2]);
    vector_set_xyz(&curve.points[2], track->control_2_at[0],
                   track->control_2_at[1], track->control_2_at[2]);
    vector_set_xyz(&curve.points[3], track->to[0], track->to[1], track->to[2]);
    point_curve_evaluate(&curve);
    floats3_copy(out, &curve.point.x);
    return 1;
}

// set out to the point t of the way along the leg's Bezier
int point_track_bezier_point(CameraPointTrack *track, float *out, float t)
{
    CurveSpan span;
    span.t = t;
    vector_set_xyz(&span.points[0], track->from[0], track->from[1],
                   track->from[2]);
    vector_set_xyz(&span.points[1], track->control_1_at[0],
                   track->control_1_at[1], track->control_1_at[2]);
    vector_set_xyz(&span.points[2], track->control_2_at[0],
                   track->control_2_at[1], track->control_2_at[2]);
    vector_set_xyz(&span.points[3], track->to[0], track->to[1], track->to[2]);
    bezier_point(&span);
    floats3_copy(out, &span.point.x);
    return 1;
}
