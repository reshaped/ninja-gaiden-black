// the current move's drive runs before setup commands and features.
// drive_kinds.cpp handles steering, tilts and crossfades

#include <math.h>
#include <stdlib.h>
#include "file/pointer_word.h"
#include "camera/view.h"
#include "collision/probe.h"
#include "effect/effect.h"
#include "effect/request.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/node.h"
#include "object/command.h"
#include "object/drive.h"
#include "object/object.h"
#include "object/part.h"
#include "object/state.h"
#include "sound/play.h"
#include "unit/kinds.h"
#ifdef NGB_ARM64
#include "unit/none.h"
#endif
#include "unit/unit.h"
#include "object/drive/values.inc"

#define GLOW_SLOTS 8
// height of the three camera-facing parts above the object
#define GLOW_RAISE 0.35F
#define GLOW_MOST 0.995F // upper bound for glow and fade_level
#define GLOW_TURN_SPEED_MOST DEGREES_RADIANS(6.0F)
#define PENDULUM_SPOTS 6
// the player's carrier only needs to match this kind, regardless of family
#define PENDULUM_HANG_KIND 0x16
// the three GAREK or ARMA2 objects
#define MADE_OBJECTS 3
#define MADE_FIRST_MOVE 2
#define MADE_MOVES_APART 6 // gap between their starting moves

// one glow uses four parts. one rotates around local y and the other three face
// the camera. the two side parts follow an axis rotating with the first part.
// the glow occupies ObjectState.taken[0]
struct GlowSlot {
    char tag[2]; // release checks for 'R' and 'P'
    unsigned char used;
    char pad_3;
    short turned_part;
    short facing_part;
    short unk_8; // nothing reads it
    short front_part;
    short back_part;
    char pad_e[2];
    float turn; // radians, below a half turn
    float turn_speed; // radians per step
    float glow; // 0 to GLOW_MOST
    Unit *unit; // nothing reads it
};

// sample each effect inside a box aligned to the world axes. transform point
// and point + extent from object space to get the opposite corners
struct ThrowSpot {
    float point[4];
    float extent[4];
    unsigned int count; // minimum effects per throw
    int spread; // exclusive limit on extra effects
    char unk_28[8];
};

// a DRIVE_SWING's state, at offset words[0] of the object file's section 1
struct Swing {
    float angle; // about z, in degrees
    float speed; // degrees per step
};

// @hack spelling: this expansion of matrix_rotate_y_angle_in reads the z row's
// x component before the sine and cosine
static inline void matrix_rotate_y_angle_in_x_first(Matrix *matrix, int angle)
{
    float x = matrix->m[8];
    float s, c;
    sin_cos_single(ANGLE_RADIANS(angle), &s, &c);
    float y = matrix->m[9];
    float z = matrix->m[10];
    matrix->m[8] = matrix->m[0] * s + (x * c);
    matrix->m[9] = matrix->m[1] * s + (y * c);
    matrix->m[10] = matrix->m[2] * s + (z * c);
    float negative = -s;
    x = negative * x;
    y = negative * y;
    z = negative * z;
    matrix->m[0] = x + matrix->m[0] * c;
    matrix->m[1] = y + matrix->m[1] * c;
    matrix->m[2] = z + matrix->m[2] * c;
}

// local y rotation in 65536ths of a turn
int pendulum_turn_y = PENDULUM_TURN_Y_INITIAL;
// maximum speed change per step from the pull toward zero
float pendulum_pull = PENDULUM_PULL_INITIAL;
// speed change when the player grabs or releases the pendulum at
// pendulum_kick_height below the object. scale by actual height and apply
// pendulum_kick_sign
float pendulum_kick_scale = PENDULUM_KICK_SCALE_INITIAL;
float pendulum_release_scale = PENDULUM_RELEASE_SCALE_INITIAL;
float pendulum_keep = PENDULUM_KEEP_INITIAL; // speed retained per step
float pendulum_kick_height = PENDULUM_KICK_HEIGHT_INITIAL;

ThrowSpot pendulum_spots[PENDULUM_SPOTS] = {
#include "object/drive/pendulum_spots.inc"
};

// kick direction at grab time, reused on release
float pendulum_kick_sign;

PartDrive part_drives[PART_DRIVES];

// all objects share one pendulum. measure its angle in 65536ths of a turn and
// speed in the same units per step
int pendulum_angle = 0;
float pendulum_speed = 0;
enum PendulumGrip { PENDULUM_NO_GRIP, PENDULUM_GRIP };

// shared by all pendulums. only the kind of the player's carrier matters
int pendulum_player_hangs = PENDULUM_NO_GRIP;

GlowSlot glow_slots[GLOW_SLOTS] = {0};

ObjectState object_states[OBJECTS] = {0};

ObjectPoint object_points[OBJECT_POINTS] = {0};

void object_drive_fall(int index);
void object_drive_bob(int index);
void object_drive_spin(int index);
void object_drive_move_axis(int index);
void object_drive_follow_carrier(int index);
void object_drive_reset_matrix(int index);
void object_drive_snap_ahead(int index);
void object_drive_pendulum_start(int index);
void object_drive_pendulum(int index);
void object_drive_swing(int index, Swing *swing);
void object_drive_warp_effect(int index);
void object_drive_glow_dim(int index, const unsigned short *words);
void object_drive_glow_brighten(int index, const unsigned short *words);
void object_drive_onto_part(int index, int part);
void object_drive_make_three_garek(int index);
void object_drive_face_camera_scaled(int index, const int *words);
void object_drive_centre_on_manto(int index);
void object_drive_make_three_arma2(int index);

void object_drive_run(int index)
{
    ObjectState *state = &object_states[units[index].record];
    DriveBlock *drive = state->drive;
    switch (drive->kind) {
    case DRIVE_STILL:
    case DRIVE_STILL_0E:
    case DRIVE_STILL_BOX_EDGES_0:
    case DRIVE_STILL_BOX_EDGES_1:
    case DRIVE_STILL_BOX_EDGES_2:
    case DRIVE_STILL_SKINNED:
        units[index].velocity[0] = 0.0F;
        units[index].velocity[1] = 0.0F;
        units[index].velocity[2] = 0.0F;
        // @hack redundant: this case, DRIVE_SPIN and DRIVE_MOVE_AXIS all set
        // velocity_w to 1. object_drive_run clears it before the transform
        units[index].velocity_w = 1.0F;
        break;
    case DRIVE_FALL:
        object_drive_fall(index);
        break;
    case DRIVE_BOB:
        object_drive_bob(index);
        break;
    case DRIVE_SPIN:
        object_drive_spin(index);
        break;
    case DRIVE_MOVE_AXIS:
        object_drive_move_axis(index);
        break;
    case DRIVE_FOLLOW_CARRIER:
        object_drive_follow_carrier(index);
        break;
    case DRIVE_RESET_MATRIX:
        object_drive_reset_matrix(index);
        break;
    case DRIVE_SNAP_AHEAD:
        object_drive_snap_ahead(index);
        break;
    case DRIVE_RANGES: {
        char *section = model_file_section_1(units[index].file);
        if (section) {
            object_drive_ranges(index,
                                (ObjectCommand *)(section + drive->words[0]));
        } else {
            object_drive_ranges(
                index, WORD_AS_POINTER(ObjectCommand *, drive->words[0]));
        }
        break;
    }
    case DRIVE_PENDULUM_START:
        object_drive_pendulum_start(index);
        break;
    case DRIVE_PENDULUM:
        object_drive_pendulum(index);
        break;
    case DRIVE_SWING: {
        char *section = model_file_section_1(units[index].file);
        if (section) {
            object_drive_swing(index, (Swing *)(section + drive->words[0]));
        } else {
            object_drive_swing(index,
                               WORD_AS_POINTER(Swing *, drive->words[0]));
        }
        break;
    }
    case DRIVE_CROSSFADE_SLOW:
        object_drive_crossfade_slow(index);
        break;
    case DRIVE_WARP_EFFECT:
        object_drive_warp_effect(index);
        break;
    case DRIVE_SEEK_KOTEI:
        object_drive_seek_kotei(index);
        break;
    case DRIVE_ORBIT_KOTEI:
        object_drive_orbit_kotei(index);
        break;
    case DRIVE_FOLLOW_PLAYER:
        object_drive_follow_player(index);
        break;
    case DRIVE_GLOW_DIM:
        object_drive_glow_dim(index, (const unsigned short *)drive->words);
        break;
    case DRIVE_GLOW_BRIGHTEN:
        object_drive_glow_brighten(index, (const unsigned short *)drive->words);
        break;
    case DRIVE_WANDER:
        object_drive_wander(index);
        break;
    case DRIVE_ONTO_PART:
        object_drive_onto_part(index, drive->words[0]);
        break;
    case DRIVE_MAKE_THREE_GAREK:
        object_drive_make_three_garek(index);
        break;
    case DRIVE_TILT_EASE_IN:
        object_drive_tilt_ease_in(index, drive->words[0], drive->words[1],
                                  drive->words[2]);
        break;
    case DRIVE_TILT:
        object_drive_tilt(index, drive->words[0]);
        break;
    case DRIVE_COUNTER:
        object_drive_counter(index, drive->words[0], drive->words[1]);
        break;
    case DRIVE_FACE_CAMERA_SCALED:
        object_drive_face_camera_scaled(index, drive->words);
        break;
    case DRIVE_CENTRE_ON_MANTO:
        object_drive_centre_on_manto(index);
        break;
    case DRIVE_TILT_SPRING:
        object_drive_tilt_spring(index, drive->words);
        break;
    case DRIVE_TILT_EASE:
        object_drive_tilt_ease(index, (const TiltEase *)drive->words);
        break;
    case DRIVE_MAKE_THREE_ARMA2:
        object_drive_make_three_arma2(index);
        break;
    case DRIVE_CROSSFADE_FAST:
        object_drive_crossfade_fast(index);
        break;
    }
    // w = 0 excludes map translation from the velocity transform
    units[index].velocity_w = 0.0F;
    floats4_transform(units[index].velocity, units[index].velocity,
                      &map_frames[map_frame_current].to_world);
    floats3_add(units[index].position, units[index].position,
                units[index].velocity);
    if (state->shift_steps > 0) {
        Vector step;
        floats4_transform(&step.x, &state->shift.x,
                          &map_frames[map_frame_current].to_world);
        floats3_add(units[index].position, units[index].position, &step.x);
        state->shift_steps--;
    }
}

#define FALL_ACCELERATION 0.01F // speed gained per step

void object_drive_fall(int index)
{
    units[index].velocity[1] =
        (float)object_states[units[index].record].move_steps *
        -FALL_ACCELERATION;
}

// bob along local y over a period of words[0] steps with travel set by
// words[1]. integer quarters leave extra upward steps if the period isn't
// divisible by four
void object_drive_bob(int index)
{
    Unit *unit = &units[index];
    ObjectState *state = &object_states[units[index].record];
    DriveBlock *drive = state->drive;
    int period = drive->words[0];
    int phase = state->move_steps % period;
    float speed = (float)drive->words[1] * 2.0F / (float)period;
    int quarter = period / 4;
    unit->velocity[1] =
        phase >= quarter && quarter * 3 > phase ? -speed : speed;
    unit->velocity[2] = 0.0F;
    unit->velocity[0] = 0.0F;
    matrix_push(&unit->matrices[0]);
    matrix_current_transform_direction_in_place(unit->velocity);
    matrix_pop(1);
}

// DRIVE_SPIN uses the low bit to reverse the turn
#define SPIN_X 0
#define SPIN_X_BACK 1
#define SPIN_Y 2
#define SPIN_Y_BACK 3
#define SPIN_Z 4
#define SPIN_Z_BACK 5

// one full turn every words[0] steps around the local axis in words[1]
void object_drive_spin(int index)
{
    Unit *unit = &units[index];
    DriveBlock *drive = object_states[units[index].record].drive;
    int axis = drive->words[1];
    float turn = TURN_RADIANS / (float)drive->words[0];
    float sign = axis % 2 == 0 ? 1.0F : -1.0F;
    float radians = sign * turn;
    matrix_push(&unit->matrices[0]);
    switch (axis) {
    case SPIN_X:
    case SPIN_X_BACK:
        matrix_rotate_x_radians(radians);
        break;
    case SPIN_Y:
    case SPIN_Y_BACK:
        matrix_rotate_y_radians(radians);
        break;
    case SPIN_Z:
    case SPIN_Z_BACK:
        matrix_rotate_z_radians(radians);
        break;
    }
    matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
    matrix_pop(1);
    unit->velocity[0] = 0.0F;
    unit->velocity[1] = 0.0F;
    unit->velocity[2] = 0.0F;
    unit->velocity_w = 1.0F;
}

#define MOVE_AXIS_X 0
#define MOVE_AXIS_Y 1
#define MOVE_AXIS_Z 2

// words[0] is speed in 16.16 per step and words[1] selects the axis
void object_drive_move_axis(int index)
{
    DriveBlock *drive = object_states[units[index].record].drive;
    float speed = FIXED_FLOAT(drive->words[0]);
    switch (drive->words[1]) {
    case MOVE_AXIS_X:
        units[index].velocity[0] = speed;
        units[index].velocity[1] = 0.0F;
        units[index].velocity[2] = 0.0F;
        units[index].velocity_w = 1.0F;
        break;
    case MOVE_AXIS_Y:
        units[index].velocity[0] = 0.0F;
        units[index].velocity[1] = speed;
        units[index].velocity[2] = 0.0F;
        units[index].velocity_w = 1.0F;
        break;
    case MOVE_AXIS_Z:
        units[index].velocity[0] = 0.0F;
        units[index].velocity[1] = 0.0F;
        units[index].velocity[2] = speed;
        units[index].velocity_w = 1.0F;
        break;
    }
}

// copy the carrier's pose if attached
void object_drive_follow_carrier(int index)
{
    Unit *unit = &units[index];
    if (unit->carrier == UNIT_NONE) {
        return;
    }
    Unit *carrier = &units[unit->carrier];
    vector_copy(&unit->positions[0], &carrier->positions[0]);
    matrix_copy(&unit->matrices[0], &carrier->matrices[0]);
}

void object_drive_reset_matrix(int index)
{
    matrix_copy_inline(&units[index].matrices[0], &matrix_base);
}

#define SNAP_AHEAD_DISTANCE 3.0F

// follow the direction of travel over the last two steps to the first stage hit
// within SNAP_AHEAD_DISTANCE. a miss leaves the position unchanged
void object_drive_snap_ahead(int index)
{
    Unit *unit = &units[index];
    Vector from;
    vector_copy3(&from, &unit->positions[0]);
    Vector ahead;
    vector_subtract(&ahead, &unit->positions[0], &unit->positions[2]);
    vector_set_length(&ahead, &ahead, SNAP_AHEAD_DISTANCE);
    vector_add(&ahead, &ahead, &from);
    Vector hit;
    if (probe_segment_stage_piece(unit, &from.x, &ahead.x, 0, 0, &hit, 0, 0,
                                  0)) {
        vector_copy3(&unit->positions[0], &hit);
    }
}

// emit EFFECT_PUFF_PAIR at each sampled position
void pendulum_effects_throw(int index)
{
    Unit *unit = &units[index];
    __declspec(align(16)) Matrix kept;
    matrix_copy_inline(&kept, &matrix_current);
    matrix_load_at(&unit->matrices[0], unit->position);
    Vector at;
    Vector along;
    Vector place;
    ThrowSpot *spot = pendulum_spots;
    for (int i = 0; i < PENDULUM_SPOTS; i++, spot++) {
        matrix_transform_point(&matrix_current, &at.x, spot->point);
        matrix_transform_direction(&matrix_current, &along.x, spot->extent);
        unsigned int count = spot->count;
        if (spot->spread > 0) {
            count += rand() % spot->spread;
        }
        for (unsigned int j = 0; j < count; j++) {
            place.x = random_fraction() * along.x + at.x;
            place.y = random_fraction() * along.y + at.y;
            place.z = random_fraction() * along.z + at.z;
            effect_request(EFFECT_PUFF_PAIR, 0, &place, 1);
        }
    }
    matrix_copy_inline(&matrix_current, &kept);
}

// use -1 if the player moved along +x in map space over the last two steps,
// +1 for negative or zero displacement
float pendulum_kick(int index)
{
    Unit *unit = &units[index];
    Vector way;
    vector_subtract(&way, &units[0].positions[0], &units[0].positions[2]);
    way.w = 0.0F;
    floats4_transform(&way.x, &way.x,
                      &map_frames[map_frame_current].from_world);
    float sign = way.x > 0.0F ? -1.0F : 1.0F;
    pendulum_kick_sign = sign;
    return (unit->position[1] - units[0].position[1]) / pendulum_kick_height *
           pendulum_kick_scale * sign;
}

#define PENDULUM_START_SPEED -16.0F

// clearing pendulum_player_hangs gives an attached player another kick on the
// next pendulum update
void object_drive_pendulum_start(int index)
{
    pendulum_angle = 0;
    pendulum_speed = PENDULUM_START_SPEED;
    pendulum_player_hangs = PENDULUM_NO_GRIP;
    pendulum_effects_throw(index);
}

// swing about map z. grabbing or releasing a PENDULUM_HANG_KIND unit kicks the
// pendulum and emits effects
void object_drive_pendulum(int index)
{
    Unit *unit = &units[index];
    // @bug memory: an unattached player reads units[UNIT_NONE].kind. on the
    // xbox that is half of an address in trails, which never matches
    // PENDULUM_HANG_KIND
    unsigned char carrier = units[0].carrier;
#ifdef NGB_ARM64
    unsigned short carrier_kind =
        carrier == UNIT_NONE ? unit_none_kind() : units[carrier].kind;
#endif
    switch (pendulum_player_hangs) {
    case PENDULUM_NO_GRIP:
#ifdef NGB_ARM64
        if (carrier_kind == PENDULUM_HANG_KIND) {
#else
        if (units[carrier].kind == PENDULUM_HANG_KIND) {
#endif
            pendulum_player_hangs = PENDULUM_GRIP;
            pendulum_speed += pendulum_kick(index);
            pendulum_effects_throw(index);
        }
        break;
    case PENDULUM_GRIP:
#ifdef NGB_ARM64
        if (carrier_kind != PENDULUM_HANG_KIND) {
#else
        if (units[carrier].kind != PENDULUM_HANG_KIND) {
#endif
            float release = (units[index].position[1] - units[0].position[1]) /
                            pendulum_kick_height * pendulum_release_scale;
            pendulum_player_hangs = PENDULUM_NO_GRIP;
            pendulum_speed += release * pendulum_kick_sign;
            pendulum_effects_throw(index);
        }
        break;
    }
    pendulum_angle += (int)pendulum_speed;
    pendulum_speed = pendulum_keep * pendulum_speed -
                     sinf(angle_radians(pendulum_angle)) * pendulum_pull;
    Vector place;
    floats3_copy(&place.x, &unit->matrices[0].m[12]);
    matrix_copy(&unit->matrices[0], &map_frames[map_frame_current].to_world);
    matrix_rotate_z_radians_in(&unit->matrices[0],
                               angle_radians(pendulum_angle));
    matrix_rotate_y_angle_in_x_first(&unit->matrices[0], pendulum_turn_y);
    floats3_copy(&unit->matrices[0].m[12], &place.x);
}

#define SWING_START_SOUND BANK_SOUND_NUMBER(SOUND_BANK_OBJECT, SOBJ_CV_SESAW, 0)
#define SWING_LIMIT_SOUND BANK_SOUND_NUMBER(SOUND_BANK_OBJECT, SOBJ_CV_SESAW, 1)
#define SWING_LIMIT_RUMBLE 0x198
// angles use degrees and time uses steps. outside SWING_PUSH_DEAD, subtract
// SWING_PUSH times the player's local x offset from the angular speed. without
// a rider, SWING_PULL draws the swing back toward level whenever the angle
// reaches or exceeds SWING_SLACK in either direction
#define SWING_PUSH 0.03125F
#define SWING_PUSH_DEAD 0.5F
#define SWING_SLACK 5.0F
#define SWING_PULL 0.01F
#define SWING_STILL 0.0001F // a slower swing counts as still
#define SWING_SPEED_MOST 0.3F
#define SWING_ANGLE_MOST 30.0F
#define SWING_KEEP 0.95F // speed retained per step

// the player's weight drives the swing around z. play a sound when it starts
// moving and another with rumble at SWING_ANGLE_MOST
void object_drive_swing(int index, Swing *swing)
{
    Unit *unit = &units[index];
    float push = 0.0F;
    unsigned char carrier = units[0].carrier;
    if (carrier != UNIT_NONE && unit == &units[carrier]) {
        matrix_push_base();
        matrix_rotate_z_radians(DEGREES_RADIANS(swing->angle));
        matrix_current.m[12] += unit->positions[0].x;
        matrix_current.m[13] += unit->positions[0].y;
        matrix_current.m[14] += unit->positions[0].z;
        matrix_invert_rigid();
        Vector player;
        Unit *player_unit = &units[0];
        player.x = player_unit->positions[0].x;
        player.y = player_unit->positions[0].y;
        player.z = player_unit->positions[0].z;
        matrix_transform_point(&matrix_current, &player.x, &player.x);
        matrix_pop(1);
        // @hack spelling: compute push before zeroing it within SWING_PUSH_DEAD
        push = player.x * -SWING_PUSH;
        if (float_abs(player.x) < SWING_PUSH_DEAD) {
            push = 0.0F;
        }
    }
    // @hack spelling: negating the less-than test also accepts NaN
    else if (!(float_abs(swing->angle) < SWING_SLACK)) {
        push = swing->angle < 0.0F ? SWING_PULL : -SWING_PULL;
    }
    bool still = float_abs(swing->speed) < SWING_STILL;
    bool at_limit =
        -SWING_ANGLE_MOST == swing->angle || SWING_ANGLE_MOST == swing->angle;
    swing->speed += push;
    swing->speed =
        swing->speed > SWING_SPEED_MOST ? SWING_SPEED_MOST : swing->speed;
    swing->speed =
        swing->speed < -SWING_SPEED_MOST ? -SWING_SPEED_MOST : swing->speed;
    float last = swing->angle;
    swing->angle = last + swing->speed;
    swing->angle =
        swing->angle > SWING_ANGLE_MOST ? SWING_ANGLE_MOST : swing->angle;
    swing->angle =
        swing->angle < -SWING_ANGLE_MOST ? -SWING_ANGLE_MOST : swing->angle;
    swing->speed = (swing->angle - last) * SWING_KEEP;
    if (still && float_abs(swing->speed) >= SWING_STILL) {
        sound_start(SWING_START_SOUND, index, 0, &unit->positions[0]);
    }
    if ((-SWING_ANGLE_MOST == swing->angle ||
         SWING_ANGLE_MOST == swing->angle) &&
        !at_limit) {
        sound_start(SWING_LIMIT_SOUND, index, 0, &unit->positions[0]);
        rumble_request_set(player_pads[0], SWING_LIMIT_RUMBLE,
                           RUMBLE_PRIORITY_HIGHEST, RUMBLE_NO_OWNER, 0);
    }
    matrix_push_base();
    matrix_rotate_z_radians(DEGREES_RADIANS(swing->angle));
    matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
    matrix_pop(1);
}

#define WARP_MOVE_DEFAULT 2
#define WARP_MOVE_OPEN_3 3
#define WARP_MOVE_OPEN_6 6
#define WARP_MOVE_SURGE 7
#define WARP_MOVE_CLOSE_ALL 8

// start the effect on entry. closing affects every active warp
//
// @hack spelling: case order is 2, 7, 3, 6, 8 rather than move order
//
// @hack spelling: exit case 2 with return in place of break
void object_drive_warp_effect(int index)
{
    unsigned char record = units[index].record;
    Unit *unit = &units[index];
    if (object_states[record].move_steps != 0) {
        return;
    }
    int variant;
    switch (unit->move) {
    case WARP_MOVE_DEFAULT:
        effect_start_at(EFFECT_WARP, unit->position, 0, unit, 1);
        return;
    case WARP_MOVE_SURGE:
        variant = EFFECT_WARP_SURGING;
        effect_start_at(EFFECT_WARP, unit->position, &variant, unit, 1);
        break;
    case WARP_MOVE_OPEN_3:
        variant = EFFECT_WARP_OPEN;
        effect_start_at(EFFECT_WARP, unit->position, &variant, unit, 1);
        break;
    case WARP_MOVE_OPEN_6:
        variant = EFFECT_WARP_OPEN;
        effect_start_at(EFFECT_WARP, unit->position, &variant, unit, 1);
        break;
    case WARP_MOVE_CLOSE_ALL:
        variant = EFFECT_WARP_OPEN;
        effect_start_at(EFFECT_WARP, unit->position, &variant, unit, 1);
        effect_warp_variant_set(EFFECT_WARP, EFFECT_WARP_CLOSING);
        break;
    }
}

// return a free glow, tagged but not marked used, or null for none
GlowSlot *glow_slot_tag_free(void)
{
    GlowSlot *slot = 0;
    for (unsigned int i = 0; i < GLOW_SLOTS; i++) {
        if (glow_slots[i].used != 1) {
            slot = &glow_slots[i];
            break;
        }
    }
    if (slot) {
        slot->tag[0] = 'R';
        slot->tag[1] = 'P';
        slot->used = 0;
    }
    return slot;
}

// free taken, if it is a glow
void glow_slot_release(void *taken)
{
    GlowSlot *slot = (GlowSlot *)taken;
    if (slot && slot->tag[0] == 'R' && slot->tag[1] == 'P') {
        slot->used = 0;
    }
}

// take a glow into state's taken[0], still and dark, unless that holds a record
// already. words name its parts. it returns 0 where no glow is free
int glow_slot_take(Unit *unit, ObjectState *state, const unsigned short *words)
{
    if (state->taken[0].taken) {
        return 1;
    }
    GlowSlot *slot = glow_slot_tag_free();
    state->taken[0].taken = slot;
    if (slot) {
        state->taken[0].release = glow_slot_release;
        slot->used = 1;
        slot->unit = unit;
        slot->turn = 0.0F;
        slot->turn_speed = 0.0F;
        slot->glow = 0.0F;
        slot->turned_part = words[0];
        slot->facing_part = words[2];
        slot->unk_8 = words[3];
        slot->front_part = words[4];
        slot->back_part = words[5];
        return 1;
    }
    return 0;
}

// how far a side part stands back along its axis
#define GLOW_SIDE_BACK 0.3F
#define GLOW_SIDE_WIDTH 0.5F // its scale across

// align the side part's z with axis. rotate around it until y faces the camera
// from position
void matrix_face_camera_about(Matrix *matrix, const Vector *axis,
                              const Vector *position)
{
    Vector toward;
    toward.x = camera.position.x - position->x;
    toward.y = camera.position.y - position->y;
    toward.z = camera.position.z - position->z;
    Vector rows[3];
    rows[2] = *axis;
    vector_cross_inline(&rows[0], &toward, &rows[2]);
    vector_cross_inline(&rows[1], &rows[2], &rows[0]);
    vector_normalize(&rows[0], &rows[0]);
    vector_normalize(&rows[1], &rows[1]);
    vector_normalize(&rows[2], &rows[2]);
    vector_scale(&rows[0], &rows[0], GLOW_SIDE_WIDTH);
    matrix_copy_inline(matrix, &matrix_base);
    matrix->m[0] = rows[0].x;
    matrix->m[1] = rows[0].y;
    matrix->m[2] = rows[0].z;
    matrix->m[4] = rows[1].x;
    matrix->m[5] = rows[1].y;
    matrix->m[6] = rows[1].z;
    matrix->m[8] = rows[2].x;
    matrix->m[9] = rows[2].y;
    matrix->m[10] = rows[2].z;
    Vector offset;
    vector_scale(&offset, axis, -GLOW_SIDE_BACK);
    offset.y += GLOW_RAISE;
    matrix->m[12] = offset.x;
    matrix->m[13] = offset.y;
    matrix->m[14] = offset.z;
}

// face the camera. offset the part from the object's origin by GLOW_RAISE
// along y and by length along the line from point to the camera. copy the
// result to out and leave it current
void matrix_toward_camera(Matrix *out, const Vector *point, float length)
{
    matrix_load_base();
    matrix_rotate_y(camera.angle_y);
    matrix_rotate_x(-camera.angle_x);
    Vector toward;
    vector_subtract(&toward, &camera.position, point);
    vector_set_length(&toward, &toward, length);
    toward.y += GLOW_RAISE;
    matrix_move(&toward.x);
    matrix_current_get(out);
}

#define GLOW_SIDE_MOST 0.3F // maximum alpha of the side parts
#define GLOW_FACING_TOWARD 0.4F // distance toward the camera

// align the side parts in opposite directions along an axis perpendicular to
// the rotating part's axis. viewed side-on they show most strongly. viewed
// end-on the central part dominates
//
// @hack redundant: facing already holds the dot product
void glow_parts_face_camera(Unit *unit, GlowSlot *slot)
{
    matrix_push_base();
    Vector front = {0.0F, 0.0F, 1.0F};
    matrix_rotate_y_radians(slot->turn);
    matrix_copy_rotation(
        unit->matrices[UNIT_OWN_MATRICES + slot->turned_part].m,
        matrix_current.m);
    float *position = unit->position;
    matrix_load_at(&unit->matrices[0], position);
    matrix_rotate_y_radians(slot->turn + QUARTER_TURN_RADIANS);
    matrix_transform_direction(&matrix_current, &front.x, &front.x);
    Vector back;
    vector_scale(&back, &front, -1.0F);
    Vector point;
    point.x = position[0];
    point.y = position[1] + GLOW_RAISE;
    point.z = position[2];
    Vector toward;
    vector_subtract(&toward, &camera.position, &point);
    vector_normalize(&toward, &toward);
    float facing = vector_dot_inline(&toward, &front);
    float glow = (1.0F - float_abs(facing)) * slot->glow;
    if (glow > GLOW_SIDE_MOST) {
        glow = GLOW_SIDE_MOST;
    } else if (glow < 0.0F) {
        glow = 0.0F;
    }
    unit->part_nodes[slot->back_part]->fade_level = glow;
    unit->part_nodes[slot->front_part]->fade_level = glow;
    facing = vector_dot_inline(&toward, &front);
    glow = facing * facing * slot->glow;
    if (glow > GLOW_MOST) {
        glow = GLOW_MOST;
    } else if (glow < 0.0F) {
        glow = 0.0F;
    }
    unit->part_nodes[slot->facing_part]->fade_level = glow;
    matrix_toward_camera(&unit->matrices[UNIT_OWN_MATRICES + slot->facing_part],
                         &point, GLOW_FACING_TOWARD);
    matrix_face_camera_about(
        &unit->matrices[UNIT_OWN_MATRICES + slot->front_part], &front, &point);
    matrix_face_camera_about(
        &unit->matrices[UNIT_OWN_MATRICES + slot->back_part], &back, &point);
    matrix_load_at(&unit->matrices[0], unit->position);
    __declspec(align(16)) Matrix turn_back;
    matrix_copy_inline(&turn_back, &matrix_current);
    matrix_load_inverse(&turn_back);
    matrix_current.m[12] = 0.0F;
    matrix_current.m[13] = 0.0F;
    matrix_current.m[14] = 0.0F;
    matrix_copy_inline(&turn_back, &matrix_current);
    matrix_product(&unit->matrices[UNIT_OWN_MATRICES + slot->facing_part],
                   &unit->matrices[UNIT_OWN_MATRICES + slot->facing_part],
                   &turn_back);
    matrix_product(&unit->matrices[UNIT_OWN_MATRICES + slot->front_part],
                   &unit->matrices[UNIT_OWN_MATRICES + slot->front_part],
                   &turn_back);
    matrix_product(&unit->matrices[UNIT_OWN_MATRICES + slot->back_part],
                   &unit->matrices[UNIT_OWN_MATRICES + slot->back_part],
                   &turn_back);
    matrix_pop(1);
}

// glow and angular speed lost per step
#define GLOW_DIM 0.1F
#define GLOW_DIM_TURN_SPEED DEGREES_RADIANS(0.1F)

// slow the glow and dim it, down to still and dark
void object_drive_glow_dim(int index, const unsigned short *words)
{
    Unit *unit = &units[index];
    ObjectState *state = &object_states[unit->record];
    if (!glow_slot_take(unit, state, words)) {
        return;
    }
    GlowSlot *slot = (GlowSlot *)state->taken[0].taken;
    slot->turn_speed -= GLOW_DIM_TURN_SPEED;
    slot->turn_speed = slot->turn_speed > GLOW_TURN_SPEED_MOST
                           ? GLOW_TURN_SPEED_MOST
                           : slot->turn_speed;
    slot->turn_speed = slot->turn_speed < 0.0F ? 0.0F : slot->turn_speed;
    slot->turn += slot->turn_speed;
    if (slot->turn >= HALF_TURN_RADIANS) {
        slot->turn -= HALF_TURN_RADIANS;
    }
    slot->glow -= GLOW_DIM;
    slot->glow = slot->glow > GLOW_MOST ? GLOW_MOST : slot->glow;
    slot->glow = slot->glow < 0.0F ? 0.0F : slot->glow;
    glow_parts_face_camera(unit, slot);
}

// glow and angular speed gained per step
#define GLOW_BRIGHTEN 0.2F
#define GLOW_BRIGHTEN_TURN_SPEED DEGREES_RADIANS(0.2F)

// speed the glow and brighten it, up to GLOW_TURN_SPEED_MOST and GLOW_MOST
void object_drive_glow_brighten(int index, const unsigned short *words)
{
    Unit *unit = &units[index];
    ObjectState *state = &object_states[unit->record];
    if (!glow_slot_take(unit, state, words)) {
        return;
    }
    GlowSlot *slot = (GlowSlot *)state->taken[0].taken;
    slot->turn_speed += GLOW_BRIGHTEN_TURN_SPEED;
    slot->turn_speed = slot->turn_speed > GLOW_TURN_SPEED_MOST
                           ? GLOW_TURN_SPEED_MOST
                           : slot->turn_speed;
    slot->turn_speed = slot->turn_speed < 0.0F ? 0.0F : slot->turn_speed;
    slot->turn += slot->turn_speed;
    if (slot->turn >= HALF_TURN_RADIANS) {
        slot->turn -= HALF_TURN_RADIANS;
    }
    slot->glow += GLOW_BRIGHTEN;
    slot->glow = slot->glow > GLOW_MOST ? GLOW_MOST : slot->glow;
    slot->glow = slot->glow < 0.0F ? 0.0F : slot->glow;
    glow_parts_face_camera(unit, slot);
}

// move the object to where part stands, and part back to the object's origin
void object_drive_onto_part(int index, int part)
{
    Unit *unit = &units[index];
    matrix_stack_push();
    float *position = unit->position;
    matrix_load_at(&unit->matrices[0], position);
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES + part],
                   &matrix_current);
    matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
    position[0] = matrix_current.m[12];
    position[1] = matrix_current.m[13];
    position[2] = matrix_current.m[14];
    matrix_pop(1);
    matrix_copy_inline(&unit->matrices[UNIT_OWN_MATRICES + part], &matrix_base);
}

void object_drive_make_three_garek(int index)
{
    Unit *unit = &units[index];
    for (int i = 0; i < MADE_OBJECTS; i++) {
        ObjectPlacement placement;
        object_placement_reset(&placement);
        vector_copy3(&placement.position, &unit->positions[0]);
        matrix_copy_inline(&placement.matrix, &unit->matrices[0]);
        placement.kind = SOBJ_CH_GAREK;
        placement.number = unit->number * MADE_OBJECTS + i;
        placement.move = MADE_FIRST_MOVE + i * MADE_MOVES_APART;
        placement.stage = unit->stage;
        placement.room = unit->room;
        object_make(&placement);
    }
    object_drive_onto_part(index, 0);
}

// DRIVE_FACE_CAMERA_SCALED reads the scale mode from words[0]
#define FACE_CAMERA_FULL 0
#define FACE_CAMERA_TINY 1 // TINY_SCALE
#define FACE_CAMERA_POP 2 // from TINY_SCALE up to POP_PEAK, and down to 1

#define TINY_SCALE 0.001F
#define POP_PEAK 1.5F
#define POP_GROW_STEPS 16
#define POP_SHRINK_STEPS 68

// match the camera's rotation around y and use the scale mode in words[0]
void object_drive_face_camera_scaled(int index, const int *words)
{
    float scale = 1.0F;
    Unit *unit = &units[index];
    ObjectState *state = &object_states[unit->record];
    // @hack redundant: FACE_CAMERA_FULL's case and FACE_CAMERA_POP's last
    // arm set scale to the 1 it holds
    switch (words[0]) {
    case FACE_CAMERA_FULL:
        scale = 1.0F;
        break;
    case FACE_CAMERA_TINY:
        scale = TINY_SCALE;
        break;
    case FACE_CAMERA_POP:
        if (state->move_steps < POP_GROW_STEPS) {
            scale = (float)state->move_steps *
                        ((POP_PEAK - TINY_SCALE) / POP_GROW_STEPS) +
                    TINY_SCALE;
        } else if (state->move_steps < POP_GROW_STEPS + POP_SHRINK_STEPS) {
            scale = (1.0F - (float)(state->move_steps - POP_GROW_STEPS) *
                                (1.0F / POP_SHRINK_STEPS)) *
                        (POP_PEAK - 1.0F) +
                    1.0F;
        } else {
            scale = 1.0F;
        }
        break;
    }
    matrix_push_base_inline();
    matrix_rotate_y(camera.angle_y);
    matrix_scale(scale, scale, scale);
    matrix_copy_inline(&unit->matrices[0], &matrix_current);
    matrix_pop(1);
}

#define MANTO_BELOW -5.0F // only an item lower than this counts
#define MANTO_SINK 0.2F // distance to sink per step without a matching item
#define MANTO_SINK_FLOOR -25.0F

// put the object at the mean of one point from each item, with the rotation of
// the first item
//
// @hack spelling: !(units[i].position[1] >= MANTO_BELOW) rather than <
//
// @hack spelling: the move tests run 6, 2, 3, out of move order
void object_drive_centre_on_manto(int index)
{
    Unit *unit = &units[index];
    Vector sum;
    vector_set(&sum, 0.0F, 0.0F, 0.0F, 1.0F);
    __declspec(align(16)) Matrix first;
    int count = 0;
    matrix_stack_push();
    for (int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_ITEM && units[i].kind == ITEM_SK_MANTO &&
            !(units[i].position[1] >= MANTO_BELOW) &&
            (units[i].move == 6 || units[i].move == 2 || units[i].move == 3)) {
            Vector point = {0.5F, 5.0F, 5.0F, 1.0F};
            if (count == 0) {
                matrix_copy_inline(&first, &units[i].matrices[0]);
            }
            matrix_load_at(&units[i].matrices[0], units[i].position);
            matrix_transform_point(&matrix_current, &point.x, &point.x);
            vector_add(&sum, &sum, &point);
            count++;
        }
    }
    matrix_stack_pop();
    unit->velocity[0] = 0.0F;
    unit->velocity[1] = 0.0F;
    unit->velocity[2] = 0.0F;
    unit->velocity_w = 0.0F;
    if (count > 0) {
        vector_scale(&sum, &sum, 1.0F / count);
        floats3_copy(unit->position, &sum.x);
        matrix_copy_inline(&unit->matrices[0], &first);
    } else if (unit->position[1] > MANTO_SINK_FLOOR) {
        unit->velocity[1] = -MANTO_SINK;
    }
}

void object_drive_make_three_arma2(int index)
{
    Unit *unit = &units[index];
    for (int i = 0; i < MADE_OBJECTS; i++) {
        ObjectPlacement placement;
        object_placement_reset(&placement);
        vector_copy3(&placement.position, &unit->positions[0]);
        matrix_copy_inline(&placement.matrix, &unit->matrices[0]);
        placement.kind = SOBJ_PY_ARMA2;
        placement.number = unit->number * MADE_OBJECTS + i;
        placement.move = MADE_FIRST_MOVE + i * MADE_MOVES_APART;
        placement.stage = unit->stage;
        placement.room = unit->room;
        object_make(&placement);
    }
}
