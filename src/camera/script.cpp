#include "camera/mode.h"
#include "camera/pose.h"
#include "camera/request.h"
#include "camera/rig.h"
#include "camera/script.h"
#include "camera/subject.h"
#include "camera/track.h"
#include "game/world.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "unit/unit.h"

typedef int (*CameraScriptHandler)(CameraRig *rig);

// CAMERA_SCRIPT_COMMAND_SPACE_PLACE's words, which end at angle, and those of
// CAMERA_SCRIPT_COMMAND_SPACE_OFFSET_TURN and
// CAMERA_SCRIPT_COMMAND_SPACE_TURN_OFFSET, whose point is the pivot
struct CameraScriptSpaceCommand {
    short code;
    short length; // in words
    float point[3];
    int angle;
    float offset[3];
};

struct CameraScriptTrackStartAtCommand {
    short code;
    short length; // in words
    int steps;
    int track; // a CameraScriptTrack
    int *program;
};

int script_space_refresh(CameraRig *rig);
int script_space_base(CameraRig *rig);
int script_space_place(CameraRig *rig);
int script_space_offset_turn(CameraRig *rig);
int script_space_turn_offset(CameraRig *rig);
int script_space_unit(CameraRig *rig);
int script_space_live_set(CameraRig *rig);
int script_follow_unit(CameraRig *rig);
int script_skip(CameraRig *rig);
int script_exit_set(CameraRig *rig);
int script_byte_set(CameraRig *rig);
int script_goto(CameraRig *rig);
int script_push_pop(CameraRig *rig);
int script_track_start(CameraRig *rig);
int script_track_start_at(CameraRig *rig);
int script_wait(CameraRig *rig);
int script_tracks_apply(CameraRig *rig);

static inline void script_track_points_set(CameraPointTrack *track,
                                           float *driven, float *driven_before,
                                           CameraRig *rig)
{
    track->driven = driven;
    track->driven_before = driven_before;
    track->point[0] = driven[0];
    track->point[1] = driven[1];
    track->point[2] = driven[2];
    track->rig = rig;
}

// the slack of the pose's target on each axis, while the target track aims
#define AIM_SLACK 0.02F

static inline void float_approach_aim(float *value, float target, float divisor,
                                      float limit)
{
    if (0.0F != divisor) {
        float gap = target - *value;
        if (gap > AIM_SLACK) {
            float step = (gap - AIM_SLACK) / divisor;
            if (0.0F != limit) {
                if (step > limit) {
                    step = limit;
                }
                if (0.0F > step) {
                    step = 0.0F;
                }
            }
            *value += step;
        } else if (-AIM_SLACK > gap) {
            float step = (gap + AIM_SLACK) / divisor;
            if (0.0F != limit) {
                if (step > 0.0F) {
                    step = 0.0F;
                }
                if (-limit > step) {
                    step = -limit;
                }
            }
            *value += step;
        }
    }
}

CameraScriptHandler camera_script_commands[CAMERA_SCRIPT_COMMANDS] = {
    script_space_base,        script_space_place,    script_space_offset_turn,
    script_space_turn_offset, script_space_unit,     script_space_live_set,
    script_follow_unit,       script_skip,           script_exit_set,
    script_byte_set,          script_goto,           script_push_pop,
    script_track_start,       script_track_start_at, script_wait,
};

void camera_rig_script_step(CameraRig *rig)
{
    CameraScript *script = &rig->modes.script;
    unsigned int commands = 0;
    if (rig->starting) {
        rig->starting = 0;
        camera_rig_rates_reset(rig);
        // @hack redundant: goal_solve, unk_8fa, approaching, cut, unwall,
        // unk_8fe and unk_8ff set again, as camera_rig_rates_reset has just
        // set them
        rig->pose_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
        rig->goal_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
        rig->unk_8fa = 1;
        rig->approaching = 0;
        rig->cut = 0;
        rig->begin_from = CAMERA_BEGIN_SUBJECT;
        rig->unwall = rig->unk_8fe = rig->unk_8ff = 0;
        script->wait = -1;
        script->wait_count = 1;
        script->target_track.pc = 0;
        script->target_track.program_by_address = 0;
        script->target_track.kind = CAMERA_TRACK_NONE;
        script->target_track.wait = -1;
        script->eye_track.pc = 0;
        script->eye_track.program_by_address = 0;
        script->eye_track.kind = CAMERA_TRACK_NONE;
        script->eye_track.wait = -1;
        script->target_track.kind_before = CAMERA_TRACK_NONE;
        script->eye_track.kind_before = CAMERA_TRACK_NONE;
        script->roll_track.pc = 0;
        script->roll_track.program_by_address = 0;
        script->roll_track.kind = CAMERA_TRACK_NONE;
        script->roll_track.wait = -1;
        script->fov_track.pc = 0;
        script->fov_track.program_by_address = 0;
        script->fov_track.kind = CAMERA_TRACK_NONE;
        script->fov_track.wait = -1;
        script->unk_312 = -1;
        script->space_live = 0;
        script_space_refresh(rig);
    }
    if (script->space_live) {
        script_space_refresh(rig);
    }
    for (int pass = 0; pass < rig->script_passes; pass++) {
        for (commands = 0; commands < CAMERA_SCRIPT_PASS_COMMANDS; commands++) {
            if (!script->pc) {
                break;
            }
            short code = *(short *)script->pc;
            if (code >= CAMERA_SCRIPT_COMMANDS || script->wait > 0) {
                break;
            }
            camera_script_commands[code](rig);
        }
        if (script->wait >= 0) {
            script_tracks_apply(rig);
            script->wait_count--;
            if (script->wait_count <= 0) {
                script->wait--;
                script->wait_count = 1;
            }
        }
        if (commands >= CAMERA_SCRIPT_PASS_COMMANDS) {
            break;
        }
    }
    if (script->wait < 0 && script->exit != CAMERA_SCRIPT_EXIT_NEVER) {
        camera_rig_resume(rig->script_exit_rig);
        rig->starting = 1;
        switch (script->exit) {
        case CAMERA_SCRIPT_EXIT_POSE:
            rig->begin_from = CAMERA_BEGIN_POSE;
            break;
        case CAMERA_SCRIPT_EXIT_GOAL_CUT:
            rig->begin_from = CAMERA_BEGIN_GOAL;
            rig->cut = 1;
            break;
        case CAMERA_SCRIPT_EXIT_GOAL:
            rig->begin_from = CAMERA_BEGIN_GOAL;
            break;
        case CAMERA_SCRIPT_EXIT_SUBJECT:
            rig->begin_from = CAMERA_BEGIN_SUBJECT;
            break;
        case CAMERA_SCRIPT_EXIT_SUBJECT_CUT:
            rig->begin_from = CAMERA_BEGIN_SUBJECT;
            rig->cut = 1;
            break;
        case CAMERA_SCRIPT_EXIT_AIM_TARGET:
            rig->begin_from = CAMERA_BEGIN_AIM_TARGET;
            break;
        case CAMERA_SCRIPT_EXIT_AIM_TARGET_CUT:
            rig->begin_from = CAMERA_BEGIN_AIM_TARGET;
            rig->cut = 1;
            break;
        }
        camera_subject_reset();
        if (rig->unwall) {
            vector_copy3(&rig->pose.eye, &rig->shown.eye);
        }
    }
    if (commands >= CAMERA_SCRIPT_PASS_COMMANDS) {
        camera_rig_request(rig->script_exit_rig, 0, rig->fallback_mode);
    }
}

int script_space_refresh(CameraRig *rig)
{
    matrix_stack_push();
    rig->modes.script.carry_points = 0;
    matrix_load(&rig->modes.script.space);
    matrix_copy_inline(&rig->modes.script.space_before, &matrix_current);
    if (rig->modes.script.follows_unit) {
        unsigned char index = unit_find(
            rig->followed.family, rig->followed.kind, rig->followed.number);
        if (index < UNITS) {
            // @hack redundant: matrix_load_base, which matrix_load_at undoes
            matrix_load_base();
            matrix_load_at(&units[index].matrices[0], units[index].position);
            matrix_copy_inline(&rig->modes.script.space, &matrix_current);
        }
    }
    matrix_pop(1);
    return 1;
}

int script_space_base(CameraRig *rig)
{
    CameraScript *script = &rig->modes.script;
    int *pc = script->pc;
    matrix_stack_push();
    matrix_load_base();
    matrix_copy_inline(&script->space, &matrix_current);
    script->target_track.space = &script->space;
    script->eye_track.space = &script->space;
    matrix_pop(1);
    script->follows_unit = 0;
    script->pc += ((short *)pc)[1];
    return 1;
}

int script_space_place(CameraRig *rig)
{
    CameraScript *script = &rig->modes.script;
    CameraScriptSpaceCommand *command = (CameraScriptSpaceCommand *)script->pc;
    matrix_stack_push();
    matrix_load_base();
    matrix_translate_inline(command->point);
    matrix_rotate_y(command->angle);
    matrix_copy_inline(&script->space, &matrix_current);
    script->target_track.space = &script->space;
    script->eye_track.space = &script->space;
    matrix_pop(1);
    script->follows_unit = 0;
    script->pc += command->length;
    return 1;
}

int script_space_offset_turn(CameraRig *rig)
{
    CameraScript *script = &rig->modes.script;
    CameraScriptSpaceCommand *command = (CameraScriptSpaceCommand *)script->pc;
    matrix_stack_push();
    Vector back;
    back.x = 0.0F - command->point[0];
    back.y = 0.0F - command->point[1];
    back.z = 0.0F - command->point[2];
    matrix_load_base();
    matrix_translate_xyz_products(command->offset[0], command->offset[1],
                                  command->offset[2]);
    matrix_translate_xyz_inline(command->point[0], command->point[1],
                                command->point[2]);
    matrix_rotate_y(command->angle);
    matrix_translate_xyz_inline(back.x, back.y, back.z);
    matrix_copy_inline(&script->space, &matrix_current);
    script->target_track.space = &script->space;
    script->eye_track.space = &script->space;
    matrix_pop(1);
    script->follows_unit = 0;
    script->pc += command->length;
    return 1;
}

int script_space_turn_offset(CameraRig *rig)
{
    CameraScript *script = &rig->modes.script;
    CameraScriptSpaceCommand *command = (CameraScriptSpaceCommand *)script->pc;
    matrix_stack_push();
    Vector back;
    back.x = 0.0F - command->point[0];
    back.y = 0.0F - command->point[1];
    back.z = 0.0F - command->point[2];
    matrix_load_base();
    matrix_translate_xyz_products(command->point[0], command->point[1],
                                  command->point[2]);
    matrix_rotate_y(command->angle);
    matrix_translate_xyz_inline(back.x, back.y, back.z);
    matrix_translate_xyz_inline(command->offset[0], command->offset[1],
                                command->offset[2]);
    matrix_copy_inline(&script->space, &matrix_current);
    script->target_track.space = &script->space;
    script->eye_track.space = &script->space;
    matrix_pop(1);
    script->follows_unit = 0;
    script->pc += command->length;
    return 1;
}

int script_space_unit(CameraRig *rig)
{
    CameraScript *script = &rig->modes.script;
    int *pc = script->pc;
    unsigned char family;
    unsigned short kind;
    unsigned char number;
    if (pc[1] != CAMERA_SCRIPT_FOLLOWED) {
        family = pc[1];
        kind = pc[2];
        number = pc[3];
    } else {
        family = rig->followed.family;
        kind = rig->followed.kind;
        number = rig->followed.number;
    }
    unsigned char index = unit_find(family, kind, number);
    script->pc = pc + ((short *)pc)[1];
    if (index != UNITS) {
        matrix_stack_push();
        // @hack redundant: matrix_load_base, which matrix_load_at undoes
        matrix_load_base();
        matrix_load_at(&units[index].matrices[0], units[index].position);
        matrix_copy_inline(&script->space, &matrix_current);
        script->target_track.space = &script->space;
        script->eye_track.space = &script->space;
        matrix_pop(1);
        rig->followed.family = family;
        rig->followed.kind = kind;
        rig->followed.number = number;
        script->follows_unit = 1;
    }
    return 1;
}

int script_space_live_set(CameraRig *rig)
{
    CameraScript *script = &rig->modes.script;
    int *pc = script->pc;
    script->space_live = pc[1];
    script->pc = pc + ((short *)pc)[1];
    return 1;
}

int script_follow_unit(CameraRig *rig)
{
    CameraScript *script = &rig->modes.script;
    int *pc = script->pc;
    if (pc[1] != CAMERA_SCRIPT_FOLLOWED) {
        UnitKey *followed = &rig->followed;
        followed->family = pc[1];
        followed->kind = pc[2];
        followed->number = pc[3];
    }
    script->pc += ((short *)pc)[1];
    script->follows_unit = 1;
    return 1;
}

int script_skip(CameraRig *rig)
{
    CameraScript *script = &rig->modes.script;
    script->pc += ((short *)script->pc)[1];
    return 1;
}

int script_exit_set(CameraRig *rig)
{
    CameraScript *script = &rig->modes.script;
    int *pc = script->pc;
    char *script_exit = &script->exit;
    *script_exit = pc[1];
    script->pc += ((short *)pc)[1];
    return 1;
}

int script_byte_set(CameraRig *rig)
{
    CameraScript *script = &rig->modes.script;
    int *pc = script->pc;
    switch (pc[1]) {
    case CAMERA_SCRIPT_BYTE_UNWALL:
        rig->script_bytes[CAMERA_SCRIPT_BYTE_UNWALL] = pc[2];
        break;
    case CAMERA_SCRIPT_BYTE_1:
        rig->script_bytes[CAMERA_SCRIPT_BYTE_1] = pc[2];
        break;
    case CAMERA_SCRIPT_BYTE_2:
        rig->script_bytes[CAMERA_SCRIPT_BYTE_2] = pc[2];
        break;
    }
    script->pc += ((short *)pc)[1];
    return 1;
}

int script_goto(CameraRig *rig)
{
    CameraScript *script = &rig->modes.script;
    int *pc = script->pc;
    // a negative label leaves pc on this command. it repeats until the
    // script hits CAMERA_SCRIPT_PASS_COMMANDS
    if (pc[1] >= 0) {
        script->pc = script->program->labels[pc[1]];
    }
    return 1;
}

int script_push_pop(CameraRig *rig)
{
    matrix_stack_push();
    rig->modes.script.pc += ((short *)rig->modes.script.pc)[1];
    matrix_pop(1);
    return 1;
}

int script_track_start(CameraRig *rig)
{
    CameraScript *script = &rig->modes.script;
    int *pc = script->pc;
    int track_number = pc[1];
    int index = pc[2];
    script->pc = pc + ((short *)pc)[1];
    switch (track_number) {
    case CAMERA_SCRIPT_TRACK_TARGET: {
        CameraPointTrack *point_track = &script->target_track;
        point_track->program_by_address = 0;
        point_track->pc = script->program->target_programs[index];
        point_track->wait = 0;
        point_track->aim_steps = 0;
        point_track->wait_count = 1;
        point_track->aim_count = 1;
        break;
    }
    case CAMERA_SCRIPT_TRACK_EYE: {
        CameraPointTrack *point_track = &script->eye_track;
        point_track->program_by_address = 0;
        point_track->pc = script->program->eye_programs[index];
        point_track->wait = 0;
        point_track->aim_steps = 0;
        point_track->wait_count = 1;
        point_track->aim_count = 1;
        break;
    }
    case CAMERA_SCRIPT_TRACK_ROLL: {
        CameraValueTrack *value_track = &script->roll_track;
        value_track->program_by_address = 0;
        value_track->pc = script->program->roll_programs[index];
        value_track->wait = 0;
        value_track->wait_count = 1;
        break;
    }
    case CAMERA_SCRIPT_TRACK_FOV: {
        CameraValueTrack *value_track = &script->fov_track;
        value_track->program_by_address = 0;
        value_track->pc = script->program->fov_programs[index];
        value_track->wait = 0;
        value_track->wait_count = 1;
        break;
    }
    }
    return 1;
}

int script_track_start_at(CameraRig *rig)
{
    CameraScript *script = &rig->modes.script;
    CameraScriptTrackStartAtCommand *command =
        (CameraScriptTrackStartAtCommand *)script->pc;
    int steps = command->steps;
    int track_number = command->track;
    int *program = command->program;
    script->pc += command->length;
    switch (track_number) {
    case CAMERA_SCRIPT_TRACK_TARGET: {
        CameraPointTrack *point_track = &script->target_track;
        point_track->pc = program;
        point_track->program_by_address = 1;
        point_track->steps = steps;
        point_track->step = 0;
        point_track->wait_count = 1;
        point_track->aim_count = 1;
        break;
    }
    case CAMERA_SCRIPT_TRACK_EYE: {
        CameraPointTrack *point_track = &script->eye_track;
        point_track->pc = program;
        point_track->program_by_address = 1;
        point_track->steps = steps;
        point_track->step = 0;
        point_track->wait_count = 1;
        point_track->aim_count = 1;
        break;
    }
    case CAMERA_SCRIPT_TRACK_ROLL: {
        CameraValueTrack *value_track = &script->roll_track;
        value_track->pc = program;
        value_track->program_by_address = 1;
        value_track->steps = steps;
        value_track->step = 0;
        value_track->wait_count = 1;
        break;
    }
    case CAMERA_SCRIPT_TRACK_FOV: {
        CameraValueTrack *value_track = &script->fov_track;
        value_track->program_by_address = 1;
        value_track->steps = steps;
        value_track->step = 0;
        value_track->wait_count = 1;
        value_track->pc = program;
        break;
    }
    }
    return 1;
}

int script_wait(CameraRig *rig)
{
    CameraScript *script = &rig->modes.script;
    int *pc = script->pc;
    script->wait = pc[1];
    script->wait_count = 1;
    script->pc = pc + ((short *)pc)[1];
    return 1;
}

// while aiming, ease the pose target toward the follow goal.
// camera_follow_step_set_up clears script_bytes before tracking
int script_tracks_apply(CameraRig *rig)
{
    CameraScript *script = &rig->modes.script;
    CameraPointTrack *track = &script->target_track;
    Vector to;
    Vector local;
    script_track_points_set(track, rig->pose.target_floats,
                            rig->pose_before.target_floats, rig);
    int placed = point_track_step(track);
    if (track->aim_steps > 0) {
        camera_follow_step_set_up(rig);
        camera_follow_target_track(rig);
        float_approach_aim(&rig->pose.target.x, rig->goal.target.x,
                           rig->divisor.target.x, rig->limit.target.x);
        float_approach_aim(&rig->pose.target.y, rig->goal.target.y,
                           rig->divisor.target.y, rig->limit.target.y);
        float_approach_aim(&rig->pose.target.z, rig->goal.target.z,
                           rig->divisor.target.z, rig->limit.target.z);
    } else if (placed) {
        matrix_stack_push();
        if (!track->space) {
            matrix_load_base();
        } else {
            matrix_load(track->space);
        }
        matrix_current_transform_point(&to.x, track->point);
        track->driven[0] = to.x;
        track->driven[1] = to.y;
        track->driven[2] = to.z;
        matrix_pop(1);
    } else if (script->carry_points) {
        matrix_stack_push();
        matrix_load(&script->space_before);
        matrix_invert_rigid();
        matrix_current_transform_point(&local.x, track->driven);
        matrix_load(&script->space);
        matrix_current_transform_point(&to.x, &local.x);
        track->driven[0] = to.x;
        track->driven[1] = to.y;
        track->driven[2] = to.z;
        matrix_pop(1);
    }
    track = &script->eye_track;
    script_track_points_set(track, rig->pose.eye_floats,
                            rig->pose_before.eye_floats, rig);
    if (point_track_step(track)) {
        matrix_stack_push();
        if (!track->space) {
            matrix_load_base();
        } else {
            matrix_load(track->space);
        }
        matrix_current_transform_point(&to.x, track->point);
        track->driven[0] = to.x;
        track->driven[1] = to.y;
        track->driven[2] = to.z;
        matrix_pop(1);
    } else if (script->carry_points) {
        matrix_stack_push();
        matrix_load(&script->space_before);
        matrix_invert_rigid();
        matrix_current_transform_point(&local.x, track->driven);
        matrix_load(&script->space);
        matrix_current_transform_point(&to.x, &local.x);
        track->driven[0] = to.x;
        track->driven[1] = to.y;
        track->driven[2] = to.z;
        matrix_pop(1);
    }
    CameraValueTrack *value_track = &script->roll_track;
    value_track->pose_value = rig->pose.roll * RADIANS_TO_DEGREES;
    value_track->driven = &value_track->pose_value;
    value_track->pose_value_before = rig->pose_before.roll * RADIANS_TO_DEGREES;
    value_track->driven_before = &value_track->pose_value_before;
    value_track->value = *value_track->driven;
    if (value_track_step(value_track)) {
        *value_track->driven = value_track->value;
        rig->pose.roll = *value_track->driven * DEGREES_TO_RADIANS;
    }
    // convert the field of view through degrees even when the track set no
    // value
    value_track = &script->fov_track;
    value_track->pose_value = rig->pose.fov * RADIANS_TO_DEGREES;
    value_track->driven = &value_track->pose_value;
    value_track->pose_value_before = rig->pose_before.fov * RADIANS_TO_DEGREES;
    value_track->driven_before = &value_track->pose_value_before;
    value_track->value = *value_track->driven;
    value_track_step(value_track);
    *value_track->driven = value_track->value;
    rig->pose.fov = *value_track->driven * DEGREES_TO_RADIANS;
    return 1;
}
