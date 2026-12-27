// steering drives control the moving rocks. the player's carrier takes priority
// when several rocks compete to stay in reach

#include <d3d8.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "camera/rig.h"
#include "camera/view.h"
#include "character/actions.h"
#include "character/file.h"
#include "character/move.h"
#include "character/query.h"
#include "character/state.h"
#include "game/pad_control.h"
#include "game/pads.h"
#include "game/play.h"
#include "input/pad.h"
#include "math/angle.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/node.h"
#include "object/command.h"
#include "object/drive.h"
#include "object/object.h"
#include "object/part.h"
#include "object/state.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "save/system_save.h"
#include "system/compiler.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/place.h"
#include "unit/unit.h"

#define STEERINGS 12

// steering state occupies ObjectState.taken[0]
struct Steering {
    char tag[2]; // release checks for 'M' and 'R'
    unsigned char used; // 1 while a state holds it
    // set when this steering sends its rock to move 6 or the steering object
    // itself enters move 5, 6 or 7
    unsigned char rock_raised;
    Unit *unit; // steering object
    int heading; // unwrapped angle in 65536ths of a turn
    float reach; // minimum orbit radius
    // follow_player sets this after a fall. seek_kotei and orbit_kotei set
    // it on entry, so a later follow_player skips the fall check
    unsigned char follow_height;
    char pad_11;
    short push_steps; // remaining hard push duration
    char pad_14[12];
    // the orbit and follow drives aim here. seek and follow also use this
    // storage for the object's next position
    union {
        float target[3];
        Vector target_point;
    };
};

struct Pull {
    float keep; // fraction of velocity retained
    float reach; // stop pulling within this radius
    float gain; // fraction of the gap added to velocity
    float step_max; // maximum change per step
    float speed_max; // halve excess speed while pulling
};

#define WANDER_PARTS 4
#define WANDERERS 2

// tilt leaves part 0 at the origin
#define TILT_PARTS 10

#define KOTEI_POINTS 1

// a point that wanders inside an ellipsoid, updated once per frame
struct Wanderer {
    Vector position;
    Vector velocity;
    Vector push; // added to the velocity each frame
    float radius; // vertical radius before the push reverses
    unsigned int frame; // choose a new push every period frames
    float scale; // horizontal radius relative to vertical
    unsigned int period;
    unsigned int frame_back; // reset frame to this on reversal
};

// linear and squared crossfade weights
struct __declspec(align(16)) CrossfadeWeights {
    float first_squared;
    float second_squared;
    float first;
    float second;
};

// rank steering objects by distance to select one rock
struct SteeringCandidate {
    float distance;
    Steering *steering;
};

// callback for STATE_CALL during the part's draw
#ifdef NGB_ARM64
typedef StateCommandCall PartCall;
#define PART_CALLBACK(function) STATE_CALLBACK(function)
#else
typedef void (*PartCall)(float *value);
#define PART_CALLBACK(function) function
#endif

// local anchors for parts 0 through 3
Vector wander_part_offsets[WANDER_PARTS] = {
#include "object/drive_kinds/wander_part_offsets.inc"
};

// shared offsets for parts 2 and 0 respectively
Wanderer wanderers[WANDERERS] = {
#include "object/drive_kinds/wanderers.inc"
};

Vector kotei_points[KOTEI_POINTS] = {
#include "object/drive_kinds/kotei_points.inc"
};

// local anchor for billboard part 0
Vector billboard_point = {
#include "object/drive_kinds/billboard_point.inc"
};

// local part offsets before tilting. entry 0 is unused
Vector tilt_part_offsets[TILT_PARTS] = {
#include "object/drive_kinds/tilt_part_offsets.inc"
};

// spring angle and speed in degrees and degrees per step
float tilt_spring_speed;
float tilt_spring_angle;

// indexed by Unit.number
CrossfadeWeights crossfade_weights[CROSSFADE_NUMBERS];

// system_state.frame_count when the wanderers last stepped
int wanderers_frame = 0;

Steering steerings[STEERINGS] = {0};

unsigned int object_counters[OBJECT_COUNTERS] = {0};

unsigned int object_counter_limits[OBJECT_COUNTERS] = {0};

void wanderer_step(Wanderer *wanderer);
void tilt_matrices_place(Matrix *matrices, float degrees);
void matrix_place_tilted(Matrix *matrix, const float *offset, float degrees);
void matrix_place_turned(Matrix *matrix, const float *offset, float yaw,
                         float degrees);
void crossfade_weights_slow(int index, CrossfadeWeights *weights);
void crossfade_weights_fast(int index, CrossfadeWeights *weights);
void part_call_queue(int index, int part, PartCall function, float *value);
void part_matrix_face_camera(Unit *unit, Matrix *out, const float *point,
                             const Matrix *frame);
void part_states_set_factor_alpha(float *value);
void part_states_set_blend_grey(float *value);

void object_drive_wander(int index)
{
    Unit *unit = &units[index];
    vector_set(&unit->velocities[0], 0.0F, 0.0F, 0.0F, 1.0F);
    for (int i = 0; i < WANDER_PARTS; i++) {
        unit->matrices[UNIT_OWN_MATRICES + i].m[12] = wander_part_offsets[i].x;
        unit->matrices[UNIT_OWN_MATRICES + i].m[13] = wander_part_offsets[i].y;
        unit->matrices[UNIT_OWN_MATRICES + i].m[14] = wander_part_offsets[i].z;
    }
    if (wanderers_frame != system_state.frame_count) {
        Wanderer *wanderer = wanderers;
        for (int i = 0; i < WANDERERS; i++, wanderer++) {
            wanderer_step(wanderer);
        }
        wanderers_frame = system_state.frame_count;
    }
    unit->matrices[UNIT_OWN_MATRICES + 2].m[12] += wanderers[0].position.x;
    unit->matrices[UNIT_OWN_MATRICES + 2].m[13] += wanderers[0].position.y;
    unit->matrices[UNIT_OWN_MATRICES + 2].m[14] += wanderers[0].position.z;
    unit->matrices[UNIT_OWN_MATRICES].m[12] += wanderers[1].position.x;
    unit->matrices[UNIT_OWN_MATRICES].m[13] += wanderers[1].position.y;
    unit->matrices[UNIT_OWN_MATRICES].m[14] += wanderers[1].position.z;
}

// maximum acceleration and speed per frame
#define WANDERER_PUSH_MOST 0.0001F
#define WANDERER_SPEED_MOST 0.003F

void wanderer_step(Wanderer *wanderer)
{
    if (wanderer->frame % wanderer->period == 0) {
        float y = rand() / (RAND_MAX + 1.0F);
        float x = rand() / (RAND_MAX + 1.0F);
        float z = rand() / (RAND_MAX + 1.0F);
        vector_set_xyz(&wanderer->push, (x - 0.5F) * wanderer->scale, y - 0.5F,
                       (z - 0.5F) * wanderer->scale);
        vector_set_length(&wanderer->push, &wanderer->push,
                          (rand() / (RAND_MAX + 1.0F)) * WANDERER_PUSH_MOST);
    }
    Vector scaled;
    scaled.x = wanderer->position.x / wanderer->scale;
    scaled.y = wanderer->position.y;
    scaled.z = wanderer->position.z / wanderer->scale;
    if (vector_length_squared(&scaled) > wanderer->radius * wanderer->radius) {
        vector_copy3(&wanderer->push, &wanderer->position);
        vector_set_length(&wanderer->push, &wanderer->push,
                          -((rand() / (RAND_MAX + 1.0F)) * WANDERER_PUSH_MOST));
        wanderer->frame = wanderer->frame_back;
    }
    vector_add(&wanderer->velocity, &wanderer->velocity, &wanderer->push);
    if (vector_length_squared(&wanderer->velocity) >
        WANDERER_SPEED_MOST * WANDERER_SPEED_MOST) {
        vector_set_length(&wanderer->velocity, &wanderer->velocity,
                          WANDERER_SPEED_MOST);
    }
    vector_add(&wanderer->position, &wanderer->position, &wanderer->velocity);
    wanderer->frame++;
}

// offset kotei_points[index] by the x and z coordinates of CHAR_KOTEI's part 0
// when present. return 0 on success or 1 without writing for an invalid index
int kotei_point(Vector *out, unsigned int index)
{
    if (index >= KOTEI_POINTS) {
        return 1;
    }
    int found = -1;
    for (int i = 0; i < UNITS; i++) {
        if ((units[i].kind == CHAR_KOTEI) &
            (units[i].family == UNIT_CHARACTER)) {
            found = i;
            break;
        }
    }
    if (found >= 0) {
        Vector place;
        matrix_stack_push();
        matrix_load_at(units[found].matrices, units[found].position);
        matrix_product(&matrix_current,
                       &units[found].matrices[UNIT_OWN_MATRICES],
                       &matrix_current);
        place.x = matrix_current.m[12];
        place.y = 0.0F;
        place.z = matrix_current.m[14];
        matrix_copy_inline(&matrix_current, &matrix_base);
        matrix_current.m[12] = place.x;
        matrix_current.m[13] = place.y;
        matrix_current.m[14] = place.z;
        matrix_transform_point(&matrix_current, &out->x,
                               &kotei_points[index].x);
        matrix_stack_pop();
        return 0;
    }
    vector_copy3(out, &kotei_points[index]);
    return 0;
}

// tag a free steering record without marking it used. return null if full
Steering *steering_new(void)
{
    Steering *steering = 0;
    for (unsigned int i = 0; i < STEERINGS; i++) {
        if (steerings[i].used != 1) {
            steering = &steerings[i];
            break;
        }
    }
    if (steering) {
        steering->tag[0] = 'M';
        steering->tag[1] = 'R';
        steering->used = 0;
        steering->follow_height = 0;
        steering->push_steps = 0;
    }
    return steering;
}

// release only records tagged as steering
void steering_release(void *taken)
{
    Steering *steering = (Steering *)taken;
    if (steering && steering->tag[0] == 'M' && steering->tag[1] == 'R') {
        steering->used = 0;
    }
}

// reuse taken[0] or allocate a steering record with a random heading and the
// object's position as its target. return null if the pool is full
Steering *steering_take(Unit *unit, ObjectState *state)
{
    if (!state->taken[0].taken) {
        Steering *steering = steering_new();
        state->taken[0].taken = steering;
        if (steering) {
            state->taken[0].release = steering_release;
            steering->used = 1;
            steering->unit = unit;
            steering->rock_raised = 0;
            steering->heading = (rand() * 2) & (ANGLE_TURN - 1);
            floats3_copy(steering->target, unit->position);
        }
    }
    return (Steering *)state->taken[0].taken;
}

// damp velocity every step. outside reach, accelerate toward target and halve
// excess speed. a null pull uses the defaults below
void velocity_pull(Vector *velocity, const Vector *target,
                   const Vector *position, const Pull *pull)
{
    Pull applied;
    Vector way;
    Vector step;
    if (!pull) {
        applied.keep = 0.85F;
        applied.reach = 0.5F;
        applied.gain = 1.0F / 128;
        applied.step_max = 0.02F;
        applied.speed_max = 0.3F;
    } else {
        applied = *pull;
    }
    vector_scale(velocity, velocity, applied.keep);
    vector_subtract(&way, target, position);
    if (vector_distance(target, position) > applied.reach) {
        vector_scale(&step, &way, applied.gain);
        float length = sqrt(vector_dot_inline(&step, &step));
        if (length > applied.step_max) {
            vector_set_length(&step, &step, applied.step_max);
        }
        const Vector *added = &step;
        velocity->x += added->x;
        velocity->y = (velocity->y + added->y);
        velocity->z += added->z;
        length = sqrt(vector_dot_inline(velocity, velocity));
        if (length > applied.speed_max) {
            vector_set_length(velocity, velocity,
                              (length - applied.speed_max) * 0.5F +
                                  applied.speed_max);
        }
    }
}

#define LEAN_SCALE 1.5F

// rotate about y by angle and tip the up axis toward lean in the xz plane
void matrix_heading_lean(Matrix *out, const float *lean, int angle)
{
    Vector x;
    Vector y;
    Vector z;
    float s;
    float c;
    angle_sin_cos(angle, &s, &c);
    vector_set_xyz(&x, c, 0.0F, -s);
    vector_set_xyz(&y, lean[0] * LEAN_SCALE, 1.0F, lean[2] * LEAN_SCALE);
    // @hack redundant: the cross product overwrites z
    vector_set_xyz(&z, 0.0F, 0.0F, 1.0F);
    vector_cross_inline(&z, &x, &y);
    vector_cross_inline(&x, &y, &z);
    vector_normalize(&x, &x);
    vector_normalize(&y, &y);
    vector_normalize(&z, &z);
    matrix_copy_inline(out, &matrix_base);
    matrix_set_axes(out, &x, &y, &z);
}

void object_drive_seek_kotei(int index)
{
    Unit *unit = &units[index];
    ObjectState *state = &object_states[unit->record];
    Steering *steering = steering_take(unit, state);
    if (!steering) {
        return;
    }
    Vector point;
    steering->follow_height = 1;
    steering->push_steps = 0;
    kotei_point(&point, 0);
    float *target = steering->target;
    Vector *position = &unit->positions[0];
    Vector *velocity = &unit->velocities[0];
    velocity_pull(velocity, &point, position, 0);
    matrix_heading_lean(&unit->matrices[0], &velocity->x, steering->heading);
    target[0] = position->x + velocity->x;
    target[1] = position->y + velocity->y;
    target[2] = position->z + velocity->z;
}

// horizontal limits on the target's distance from the centre. the minimum grows
// over ORBIT_REACH_STEPS during CHAR_KOTEI's strike
#define ORBIT_REACH_LEAST 5.7F
#define ORBIT_REACH_MOST 8.0F
#define ORBIT_REACH_STEPS 60
#define ORBIT_REACH_ALONE 0.5F // with no CHAR_KOTEI in play
#define ORBIT_DISTANCE_MOST 13.0F
// target height limits
#define ORBIT_HEIGHT_LEAST (-2.5F)
#define ORBIT_HEIGHT_MOST 1.0F
#define STICK_SHARE (1.0F / 128) // scale a stick reading to full deflection
// target movement per step at full deflection
#define ORBIT_PUSH 0.12F
#define ORBIT_PUSH_UP (ORBIT_PUSH * 1.3F)
// push multiplier and duration for ACTION_TURN_TO_PUSH
#define ORBIT_HARD 3.0F
#define ORBIT_HARD_STEPS 24
// turn by ORBIT_TURN_SHARE of the angle beyond ORBIT_TURN_SLACK, capped at
// ORBIT_TURN_MOST per step
#define ORBIT_TURN_SLACK DEGREES_RADIANS(10.0F)
#define ORBIT_TURN_SHARE (1.0F / 32)
#define ORBIT_TURN_MOST DEGREES_RADIANS(4.0F)

static inline void steering_push_point(float *to, const Vector *push,
                                       const float *target)
{
    to[0] = target[0] + push->x;
    to[1] = target[1] + push->y;
    to[2] = target[2] + push->z;
}

void object_drive_orbit_kotei(int index)
{
    Unit *unit = &units[index];
    ObjectState *state = &object_states[unit->record];
    void *taken = state->taken[0].taken;
    Steering *steering = steering_take(unit, state);
    if (!steering) {
        return;
    }
    if (!taken) {
        steering->heading = 0;
    }
    steering->follow_height = 1;
    // centre the orbit on CHAR_KOTEI's part 0 in x and z, or the origin
    Vector centre = {0.0F, 0.0F, 0.0F};
    for (int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER && units[i].kind == CHAR_KOTEI) {
            matrix_stack_push();
            matrix_load_at(units[i].matrices, units[i].position);
            matrix_product(&matrix_current,
                           &units[i].matrices[UNIT_OWN_MATRICES],
                           &matrix_current);
            centre.x = matrix_current.m[12];
            centre.z = matrix_current.m[14];
            matrix_pop(1);
            if (units[i].move_subclass == MOVE_SUBCLASS_STRIKE) {
                steering->reach +=
                    (ORBIT_REACH_MOST - ORBIT_REACH_LEAST) / ORBIT_REACH_STEPS;
            } else {
                steering->reach = ORBIT_REACH_LEAST;
            }
            steering->reach = steering->reach > ORBIT_REACH_MOST
                                  ? ORBIT_REACH_MOST
                                  : steering->reach;
            steering->reach = steering->reach < ORBIT_REACH_LEAST
                                  ? ORBIT_REACH_LEAST
                                  : steering->reach;
            // @hack spelling: goto centred could become a test after the loop
            goto centred;
        }
    }
    steering->reach = ORBIT_REACH_ALONE;
centred:
    // disable stick input while set
    int locked = 0;
    if (units[0].family != UNIT_CHARACTER || units[0].record >= CHARACTERS ||
        !character_states[units[0].record].enabled) {
        locked = 1;
    } else if (units[0].kind == CHAR_RYU &&
               unit_move_listed(&units[0], units[0].move, 0x44)) {
        locked = 1;
    } else if (pad_control_in_move()) {
        locked = 1;
    } else if (camera_rig_is_looking_inline(camera_system.current)) {
        locked = 1;
    } else if (units[0].move_class != MOVE_CLASS_GROUND &&
               units[0].move_class != MOVE_CLASS_ALOFT) {
        locked = 1;
    } else if (units[0].move_subclass != 0 &&
               units[0].move_subclass != MOVE_SUBCLASS_STRIKE) {
        locked = 1;
    }
    Vector push = {0.0F, 0.0F, 0.0F};
    if (!locked) {
        int slot_buttons[BUTTON_SLOTS] = {PAD_A,
                                          PAD_B,
                                          PAD_X,
                                          PAD_Y,
                                          PAD_BLACK,
                                          PAD_WHITE,
                                          PAD_LEFT_TRIGGER,
                                          PAD_RIGHT_TRIGGER,
                                          PAD_A | PAD_X,
                                          PAD_B | PAD_Y};
        // holding guard maps the stick to orbit and elevation
        int buttons = 0;
        for (int n = 0; n < BUTTON_SLOTS; n++) {
            if (system_save.button_actions[n] == PAD_ACTION_GUARD) {
                buttons = slot_buttons[n];
                break;
            }
        }
        if (pads[player_pads[0]].held & buttons) {
            float speed =
                (pads[player_pads[0]].sticks[PAD_LEFT_STICK_X] * STICK_SHARE) *
                ORBIT_PUSH;
            Vector inward;
            inward.x = centre.x - unit->position[0];
            inward.y = 0.0F;
            inward.z = centre.z - unit->position[2];
            Vector up = {0.0F, 1.0F, 0.0F};
            Vector across;
            vector_cross_inline(&across, &inward, &up);
            if (vector_dot_inline(&across, &across) > 0.0F) {
                vector_set_length(&push, &across, speed);
            }
            push.y =
                (pads[player_pads[0]].sticks[PAD_LEFT_STICK_Y] * STICK_SHARE) *
                ORBIT_PUSH_UP;
        } else {
            int stick = unit_stick_direction(&push, &units[0]);
            if (stick) {
                vector_set_length(&push, &push,
                                  stick * (ORBIT_PUSH / PAD_STICK_FULL));
            }
            push.y = 0.0F;
        }
    }
    unsigned char action = unit_move_action(&units[0], units[0].move);
    int hard = 0;
    if (action == ACTION_TURN_TO_PUSH && units[0].family == UNIT_CHARACTER &&
        units[0].record < CHARACTERS) {
        const int &steps = character_states[units[0].record].move_steps;
        if (steps == 1) {
            steering->push_steps = ORBIT_HARD_STEPS;
        }
    }
    if (steering->push_steps > 0) {
        hard = 1;
        vector_scale(&push, &push, ORBIT_HARD);
        steering->push_steps--;
    }
    float *target = steering->target;
    steering_push_point(target, &push, steering->target);
    // @hack redundant: unnecessary compiler barrier
    _ReadWriteBarrier();
    // @hack redundant: target aliases steering->target, so subtracting height
    // from target[1] gives zero
    float height = steering->target[1];
    {
        Vector out;
        out.x = target[0] - centre.x;
        out.y = target[1] - height;
        out.z = target[2] - centre.z;
        float distance = sqrt(vector_dot_inline(&out, &out));
        if (distance > ORBIT_DISTANCE_MOST) {
            vector_set_length(&out, &out, ORBIT_DISTANCE_MOST);
            target[0] = out.x + centre.x;
            target[1] = out.y + height;
            target[2] = out.z + centre.z;
        }
        // @hack spelling: compare with zero on the left
        else if (distance < steering->reach && 0.0F != distance) {
            vector_set_length(&out, &out, steering->reach);
            target[0] = out.x + centre.x;
            target[1] = out.y + height;
            target[2] = out.z + centre.z;
        }
    }
    steering->target[1] = steering->target[1] > ORBIT_HEIGHT_MOST
                              ? ORBIT_HEIGHT_MOST
                              : steering->target[1];
    steering->target[1] = steering->target[1] < ORBIT_HEIGHT_LEAST
                              ? ORBIT_HEIGHT_LEAST
                              : steering->target[1];
    Pull pull;
    pull.reach = 0.25F;
    pull.keep = 0.9F;
    pull.gain = 1.0F / 96;
    pull.step_max = 0.02F;
    pull.speed_max = 0.2F;
    if (hard) {
        pull.keep = 0.9F;
        pull.reach = 0.25F;
        pull.gain = 1.0F / 64;
        pull.step_max = 0.04F;
        pull.speed_max = 0.4F;
    }
    velocity_pull(&unit->velocities[0], &steering->target_point,
                  &unit->positions[0], &pull);
    if (units[0].carrier != UNIT_NONE) {
        const int &facing =
            (int)(atan2(units[0].matrices[0].m[8], units[0].matrices[0].m[10]) *
                  RADIANS_TO_ANGLE);
        const float &dx = units[0].position[0] - centre.x;
        const float &dz = units[0].position[2] - centre.z;
        int toward = (int)(atan2(dz, dx) * RADIANS_TO_ANGLE);
        // shortest turn from the player's facing to the centre
        float turn =
            angle_radians((short)(-(ANGLE_TURN / 4) - toward - facing));
        // @hack redundant: a signed 16-bit angle cannot exceed half a turn
        if (turn > HALF_TURN_RADIANS) {
            turn -= TURN_RADIANS;
        }
        if (float_abs(turn) > ORBIT_TURN_SLACK) {
            if (turn > 0.0F) {
                turn -= ORBIT_TURN_SLACK;
            } else {
                turn += ORBIT_TURN_SLACK;
            }
            turn *= ORBIT_TURN_SHARE;
            if (turn > ORBIT_TURN_MOST) {
                turn = ORBIT_TURN_MOST;
            } else if (turn < -ORBIT_TURN_MOST) {
                turn = -ORBIT_TURN_MOST;
            }
            float turns = turn * ANGLE_TURN;
            turns *= 1.0F / TURN_RADIANS;
            // @bug arithmetic: the mask wraps each turn before adding it to the
            // unbounded heading. negative turns add almost a full revolution
            // each. the growing heading loses precision when converted to float
            // for the lean
            steering->heading += (int)turns & (ANGLE_TURN - 1);
        }
    }
    matrix_heading_lean(&unit->matrices[0], unit->velocity, steering->heading);
}

#define FOLLOW_FALL (-3.0F) // a player below this has fallen
#define FOLLOW_BELOW 1.0F // distance below the player when tracking height

void object_drive_follow_player(int index)
{
    Unit *unit = &units[index];
    Steering *steering = steering_take(unit, &object_states[unit->record]);
    if (!steering) {
        return;
    }
    if (unit->fresh) {
        unit->positions[0].x = units[0].positions[0].x;
        unit->positions[0].z = units[0].positions[0].z;
    }
    if (!steering->follow_height) {
        Move *move = unit_move(&units[0], units[0].move);
        // @hack spelling: the negated comparison also accepts NaN
        if ((!move || move->action != ACTION_HOLD_HIT_OWNER) &&
            !(units[0].positions[0].y >= FOLLOW_FALL)) {
            steering->follow_height = 1;
        }
    }
    steering->target[0] = units[0].positions[0].x;
    steering->target[1] = units[0].positions[0].y - FOLLOW_BELOW;
    steering->target[2] = units[0].positions[0].z;
    if (!steering->follow_height) {
        steering->target[1] = unit->positions[0].y;
    }
    Pull pull;
    pull.keep = 0.9F;
    pull.reach = 0.25F;
    pull.gain = 1.0F / 16;
    pull.step_max = 0.1F;
    pull.speed_max = 0.5F;
    Vector *target = &steering->target_point;
    Vector *position = &unit->positions[0];
    Vector *velocity = &unit->velocities[0];
    velocity_pull(velocity, target, position, &pull);
    matrix_heading_lean(&unit->matrices[0], &velocity->x, steering->heading);
    target->x = velocity->x + position->x;
    target->y = velocity->y + position->y;
    target->z = velocity->z + position->z;
}

// moves shared by rocks and their steering objects
#define ROCK_HELD_MOVE 3 // player attached
#define ROCK_CANDIDATE_MOVE 4 // eligible for selection or attachment
#define ROCK_LEFT_MOVE 2 // another rock won selection
#define ROCK_ABOVE_MOVE 6 // higher than the player

Unit *rock_below_player(void)
{
    Unit *rock = 0;
    for (int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_OBJECT && units[i].kind == SOBJ_ME_ROCK1 &&
            units[i].move == ROCK_HELD_MOVE) {
            rock = &units[i];
            break;
        }
    }
    if (rock && rock->position[1] > units[0].position[1]) {
        rock = 0;
    }
    return rock;
}

static inline int steering_is_used(int i)
{
    return steerings[i].tag[0] == 'M' && steerings[i].tag[1] == 'R' &&
           steerings[i].used == 1;
}

#define ROCK_HUNG (-10000.0F) // rank the player's carrier first
#define ROCK_HELD_FURTHER 100.0F // distance penalty in move 3
#define ROCK_FAR 10000.0F // farther than any rock
// maximum horizontal distance from the player's unit_offset_point
#define ROCK_PULL_REACH 0.7F

void rocks_step(void)
{
    unsigned int i;
    for (i = 0; i < STEERINGS; i++) {
        if (steering_is_used(i) && steerings[i].unit) {
            unsigned short move = steerings[i].unit->move;
            // @hack spelling: test move 6 before moves 5 and 7
            if (move == ROCK_ABOVE_MOVE || move == 5 || move == 7) {
                steerings[i].rock_raised = 1;
            }
        }
    }
    // restart the SOBJ_ME_ROCK1 with the steering object's number. the steering
    // object itself can be any kind
    for (i = 0; i < STEERINGS; i++) {
        if (steering_is_used(i) && !steerings[i].rock_raised &&
            steerings[i].unit->position[1] > units[0].position[1]) {
            ObjectPlacement restart;
            memset(&restart, 0, sizeof(restart));
            restart.kind = SOBJ_ME_ROCK1;
            restart.number = steerings[i].unit->number;
            restart.move = ROCK_ABOVE_MOVE;
            steerings[i].rock_raised = 1;
            object_move_restart(&restart);
        }
    }
    if (units[0].carrier != UNIT_NONE) {
        Unit *rock = &units[units[0].carrier];
        if (rock->family == UNIT_OBJECT && rock->kind == SOBJ_ME_ROCK1 &&
            (rock->move == ROCK_CANDIDATE_MOVE ||
             rock->move == ROCK_LEFT_MOVE)) {
            ObjectPlacement restart;
            memset(&restart, 0, sizeof(restart));
            restart.kind = SOBJ_ME_ROCK1;
            restart.number = rock->number;
            restart.move = ROCK_HELD_MOVE;
            object_move_restart(&restart);
        }
    }
    SteeringCandidate candidates[STEERINGS];
    Vector apart;
    int count = 0;
    for (i = 0; i < STEERINGS; i++) {
        if (steering_is_used(i) &&
            (steerings[i].unit->move == ROCK_HELD_MOVE ||
             steerings[i].unit->move == ROCK_CANDIDATE_MOVE)) {
            candidates[count].steering = &steerings[i];
            if (steerings[i].unit - units == units[0].carrier) {
                candidates[count].distance = ROCK_HUNG;
            } else {
                apart.x = units[0].position[0] - steerings[i].unit->position[0];
                apart.y = units[0].position[1] - steerings[i].unit->position[1];
                apart.z = units[0].position[2] - steerings[i].unit->position[2];
                candidates[count].distance =
                    sqrt(vector_dot_inline(&apart, &apart));
                if (steerings[i].unit->move == ROCK_HELD_MOVE) {
                    candidates[count].distance += ROCK_HELD_FURTHER;
                }
            }
            count++;
        }
    }
    if (count > 1) {
        float nearest = ROCK_FAR;
        int kept = 0;
        for (int j = 0; j < count; j++) {
            if (candidates[j].distance < nearest) {
                nearest = candidates[j].distance;
                kept = j;
            }
        }
        for (int j = 0; j < count; j++) {
            if (kept != j) {
                ObjectPlacement restart;
                memset(&restart, 0, sizeof(restart));
                restart.kind = SOBJ_ME_ROCK1;
                restart.number = candidates[j].steering->unit->number;
                restart.move = ROCK_LEFT_MOVE;
                object_move_restart(&restart);
            }
        }
    }
    if (units[0].carrier == UNIT_NONE) {
        return;
    }
    unsigned short move = units[0].move;
    if (Move *moves = (Move *)unit_section(&units[0], UNIT_MOVES)) {
        if (MoveClass *last =
                (MoveClass *)unit_section(&units[0], UNIT_MOVE_CLASSES)) {
            while (last->number != MOVE_CLASS_END) {
                last++;
            }
            // @hack spelling: bind limit to the promoted value of last->first
            const unsigned short &limit = +last->first;
            if (limit > move) {
                const Move *record = &moves[move];
                if (record && record->action == ACTION_TURN_TO_PUSH) {
                    return;
                }
            }
        }
    }
    Unit *rock = &units[units[0].carrier];
    if (rock->family != UNIT_OBJECT || rock->kind != SOBJ_ME_ROCK1) {
        return;
    }
    ObjectState *state = &object_states[rock->record];
    Steering *steering = steering_take(rock, state);
    if (rock->move != ROCK_HELD_MOVE) {
        return;
    }
    Vector point;
    unit_offset_point(&point.x, &units[0]);
    apart.x = point.x - rock->position[0];
    apart.z = point.z - rock->position[2];
    apart.y = 0.0F;
    apart.w = sqrt(vector_dot_inline(&apart, &apart));
    if (apart.w > ROCK_PULL_REACH) {
        vector_set_length(&apart, &apart, apart.w - ROCK_PULL_REACH);
        // @hack spelling: bind each step by reference to a conditional with one
        // double operand
        const float &step_x = (float)(true ? apart.x : 0.0);
        rock->position[0] += step_x;
        const float &old_y = rock->position[1];
        const float &step_y = (float)(true ? apart.y : 0.0);
        rock->position[1] = old_y + step_y;
        const float &old_z = rock->position[2];
        const float &step_z = (float)(true ? apart.z : 0.0);
        rock->position[2] = old_z + step_z;
        if (steering) {
            float &target_x = steering->target[0];
            target_x += step_x;
            steering->target[1] += step_y;
            steering->target[2] += step_z;
        }
    }
}

// within this squared horizontal distance of part 0, treat the camera as
// directly above or below it and face world z
//
// @hack type: the unsuffixed literal promotes the comparison to double
#define BILLBOARD_FACING_LEAST 0.00000001
#define BILLBOARD_NEARER 0.1F // shift toward the camera

void object_billboard_place(int index)
{
    Unit *unit = &units[index];
    Matrix *placed = &unit->matrices[UNIT_OWN_MATRICES];
    __declspec(align(16)) Matrix saved;
    Vector point;
    Vector facing;
    Vector side;
    Vector eye;
    Vector nearer;
    __declspec(align(16)) Matrix axes;
    // @hack redundant: unused saved value
    matrix_copy_inline(&saved, &matrix_current);
    matrix_stack_push();
    matrix_load_at(&unit->matrices[0], &unit->positions[0].x);
    matrix_transform_point(&matrix_current, &point.x, &billboard_point.x);
    matrix_pop(1);
    facing.x = camera.position.x - point.x;
    facing.z = camera.position.z - point.z;
    facing.y = 0.0F;
    if (vector_dot_inline(&facing, &facing) < BILLBOARD_FACING_LEAST) {
        vector_copy3(&side, &axis_x);
        vector_copy3(&facing, &axis_z);
    } else {
        vector_normalize(&facing, &facing);
        vector_cross_inline(&side, &axis_y, &facing);
        vector_normalize(&side, &side);
    }
    matrix_set_axes(&axes, &side, &axis_y, &facing);
    // @hack redundant: the next copy overwrites placed before any read
    matrix_copy_inline(placed, &matrix_base);
    matrix_copy(placed, &unit->matrices[0]);
    matrix_inverse_rigid(placed, placed);
    matrix_multiply_rotation(placed->m, placed->m, axes.m);
    // @hack redundant: the camera offset overwrites part 0's original position
    placed->m[12] = billboard_point.x;
    placed->m[13] = billboard_point.y;
    placed->m[14] = billboard_point.z;
    matrix_load_at(&unit->matrices[0], &unit->positions[0].x);
    matrix_invert_rigid();
    matrix_transform_point(&matrix_current, &eye.x, &camera.position.x);
    nearer.x = eye.x - billboard_point.x;
    nearer.y = 0.0F;
    nearer.z = eye.z - billboard_point.z;
    vector_set_length(&nearer, &nearer, BILLBOARD_NEARER);
    placed->m[12] = billboard_point.x + nearer.x;
    placed->m[13] = billboard_point.y + nearer.y;
    placed->m[14] = billboard_point.z + nearer.z;
}

void object_drive_tilt_ease_in(int index, int period, int start, int end)
{
    ObjectState *state = &object_states[units[index].record];
    Matrix *matrices = &units[index].matrices[UNIT_OWN_MATRICES];
    vector_set(&units[index].velocities[0], 0.0F, 0.0F, 0.0F, 1.0F);
    for (int i = 0; i < TILT_PARTS; i++) {
        matrix_copy_inline(&matrices[i], &matrix_base);
    }
    float ends[2] = {FIXED_FLOAT(start), FIXED_FLOAT(end)};
    float t = (float)state->move_steps / period;
    t = t * t * t * t * t;
    tilt_matrices_place(matrices, (ends[1] - ends[0]) * t + ends[0]);
}

void object_drive_tilt(int index, int degrees)
{
    Unit *unit = &units[index];
    Matrix *matrices = &unit->matrices[UNIT_OWN_MATRICES];
    vector_set(&unit->velocities[0], 0.0F, 0.0F, 0.0F, 1.0F);
    for (int i = 0; i < TILT_PARTS; i++) {
        matrix_copy_inline(&matrices[i], &matrix_base);
    }
    tilt_matrices_place(matrices, FIXED_FLOAT(degrees));
}

#define TILT_SIDE_YAW 40.0F // yaw of the side parts

// tilt parts 1 through 9 around x. matrices starts at part 0
void tilt_matrices_place(Matrix *matrices, float degrees)
{
    matrix_place_tilted(&matrices[1], &tilt_part_offsets[1].x, degrees);
    matrix_place_tilted(&matrices[3], &tilt_part_offsets[3].x, degrees);
    matrix_place_tilted(&matrices[5], &tilt_part_offsets[5].x, degrees);
    matrix_place_turned(&matrices[2], &tilt_part_offsets[2].x, 0.0F, degrees);
    matrix_place_turned(&matrices[4], &tilt_part_offsets[4].x, -TILT_SIDE_YAW,
                        degrees);
    matrix_place_turned(&matrices[6], &tilt_part_offsets[6].x, TILT_SIDE_YAW,
                        degrees);
    matrix_place_turned(&matrices[7], &tilt_part_offsets[7].x, 0.0F, degrees);
    matrix_place_turned(&matrices[8], &tilt_part_offsets[8].x, -TILT_SIDE_YAW,
                        degrees);
    matrix_place_turned(&matrices[9], &tilt_part_offsets[9].x, TILT_SIDE_YAW,
                        degrees);
}

// rotate around x at the offset's height
void matrix_place_tilted(Matrix *matrix, const float *offset, float degrees)
{
    matrix_translate_xyz_in(0.0F, offset[1], 0.0F, matrix);
    matrix_rotate_x_angle_in(matrix, angle_from_degrees_by_reciprocal(degrees));
    matrix_translate_xyz_in(offset[0], 0.0F, offset[2], matrix);
}

// use the tilted position but keep the part upright with the given yaw
void matrix_place_turned(Matrix *matrix, const float *offset, float yaw,
                         float degrees)
{
    matrix_translate_xyz_in(0.0F, offset[1], 0.0F, matrix);
    int angle = angle_from_degrees_by_reciprocal(degrees);
    matrix_rotate_x_angle_in(matrix, angle);
    matrix_translate_xyz_in(offset[0], 0.0F, offset[2], matrix);
    matrix_rotate_x_angle_in(matrix, -angle);
    matrix_rotate_y_angle_in(matrix, angle_from_degrees_by_reciprocal(yaw));
}

// each substep advances the angle by a tenth of the angular speed. if the
// angle is still below target, add the full TILT_SPRING_GAIN to speed
#define TILT_SPRING_START_SPEED (-0.4F)
#define TILT_SPRING_TENTHS 10
#define TILT_SPRING_TENTH (1.0F / TILT_SPRING_TENTHS)
#define TILT_SPRING_GAIN 0.012F // speed gained per substep below target
// the game keeps these two among its read-only tables
// a slower spring stops at the target
extern const float tilt_spring_stop = 0.2F;
// speed multiplier on impact
extern const float tilt_spring_bounce = -0.8F;

void object_drive_tilt_spring(int index, const int *words)
{
    float target = FIXED_FLOAT(words[0]);
    ObjectState *state = &object_states[units[index].record];
    Matrix *matrices = &units[index].matrices[UNIT_OWN_MATRICES];
    if (state->move_steps == 0) {
        tilt_spring_angle = target;
        tilt_spring_speed = TILT_SPRING_START_SPEED;
    } else if (!world_paused) {
        for (int i = 0; i < TILT_SPRING_TENTHS; i++) {
            tilt_spring_angle += tilt_spring_speed * TILT_SPRING_TENTH;
            if (tilt_spring_angle < target) {
                tilt_spring_speed += TILT_SPRING_GAIN;
            } else if (float_abs(tilt_spring_speed) < tilt_spring_stop) {
                tilt_spring_speed = 0.0F;
                tilt_spring_angle = target;
            } else {
                // apply the rebound speed for the fraction of this substep past
                // the target
                float past = float_abs((tilt_spring_angle - target) /
                                       (tilt_spring_speed * TILT_SPRING_TENTH));
                tilt_spring_speed *= tilt_spring_bounce;
                float tenth = tilt_spring_speed * TILT_SPRING_TENTH;
                tilt_spring_angle = tenth * past + target;
            }
        }
    }
    vector_set(&units[index].velocities[0], 0.0F, 0.0F, 0.0F, 1.0F);
    for (int i = 0; i < TILT_PARTS; i++) {
        matrix_copy_inline(&matrices[i], &matrix_base);
    }
    tilt_matrices_place(matrices, tilt_spring_angle);
}

void object_drive_tilt_ease(int index, const TiltEase *ease)
{
    ObjectState *state = &object_states[units[index].record];
    Matrix *matrices = &units[index].matrices[UNIT_OWN_MATRICES];
    vector_set(&units[index].velocities[0], 0.0F, 0.0F, 0.0F, 1.0F);
    for (int i = 0; i < TILT_PARTS; i++) {
        matrix_copy_inline(&matrices[i], &matrix_base);
    }
    float ends[2] = {FIXED_FLOAT(ease->from), FIXED_FLOAT(ease->to)};
    float t = (float)state->move_steps / ease->period;
    float eased = (cos((1.0F - t) * HALF_TURN_RADIANS) + 1.0F) * 0.5F;
    tilt_matrices_place(matrices, (ends[1] - ends[0]) * eased + ends[0]);
}

void object_drive_counter(int index, unsigned int count, unsigned int limit)
{
    Unit *unit = &units[index];
    ObjectState *state = &object_states[unit->record];
    vector_set(&units[index].velocities[0], 0.0F, 0.0F, 0.0F, 1.0F);
    if (state->move_steps == 0) {
        object_counters[unit->number] = count;
        object_counter_limits[unit->number] = limit;
    }
}

// in move 14, advance past the current counter angle by one division every
// words[2] steps
#define COUNTING_MOVE 14

void part_command_turn_by_counter(int index, ObjectCommand *command, int part)
{
    Unit *unit = &units[index];
    float from = FIXED_FLOAT(command->words[0]);
    float to = FIXED_FLOAT(command->words[1]);
    unsigned char number = unit->number;
    float step = (to - from) / object_counter_limits[number];
    float angle;
    if (unit->move == COUNTING_MOVE) {
        // @hack type: cast words[2] to unsigned before converting to float
        angle = (float)object_states[units[index].record].move_steps /
                    (float)(unsigned int)command->words[2] * step +
                (from + object_counters[number] * step);
    } else {
        angle = from + object_counters[number] * step;
    }
    matrix_rotate_z_radians(DEGREES_RADIANS(angle));
    matrix_copy_inline(&unit->matrices[UNIT_OWN_MATRICES + part],
                       &matrix_current);
}

void object_drive_crossfade_slow(int index)
{
    Unit *unit = &units[index];
    CrossfadeWeights *weights = &crossfade_weights[unit->number];
    vector_set(&unit->velocities[0], 0.0F, 0.0F, 0.0F, 1.0F);
    crossfade_weights_slow(index, weights);
}

// move 3 holds the first layer on the slow drive and the second on the fast
// drive
#define CROSSFADE_FIRST_1 1
#define CROSSFADE_FIRST_2 2
#define CROSSFADE_BY_SPEED 3
#define CROSSFADE_FIRST_4 4
#define CROSSFADE_TO_FIRST 5
#define CROSSFADE_SECOND 6
#define CROSSFADE_TO_SECOND 7
#define SLOW_IN_STEPS 10
#define SLOW_OUT_STEPS 60
#define FAST_IN_STEPS 5
#define FAST_OUT_STEPS 10

#define QUARTER_TURN_OVER(steps) (HALF_TURN_RADIANS / (2 * (steps)))

// ease from 0 to 1 over limit steps. scale must be QUARTER_TURN_OVER(limit)
static inline float quarter_sine(unsigned int steps, unsigned int limit,
                                 float scale)
{
    int held = steps < limit ? steps : limit;
    return sin(held * scale);
}

void crossfade_weights_slow(int index, CrossfadeWeights *weights)
{
    ObjectState *state = &object_states[units[index].record];
    float first;
    float second;
    switch (units[index].move) {
    case CROSSFADE_FIRST_1:
    case CROSSFADE_FIRST_2:
    case CROSSFADE_BY_SPEED:
    case CROSSFADE_FIRST_4:
        first = 1.0F;
        second = 0.0F;
        break;
    case CROSSFADE_TO_FIRST:
        first = quarter_sine(state->move_steps, SLOW_IN_STEPS,
                             QUARTER_TURN_OVER(SLOW_IN_STEPS));
        second = 1.0F - quarter_sine(state->move_steps, SLOW_OUT_STEPS,
                                     QUARTER_TURN_OVER(SLOW_OUT_STEPS));
        break;
    case CROSSFADE_SECOND:
        first = 0.0F;
        second = 1.0F;
        break;
    case CROSSFADE_TO_SECOND:
        first = 1.0F - quarter_sine(state->move_steps, SLOW_OUT_STEPS,
                                    QUARTER_TURN_OVER(SLOW_OUT_STEPS));
        second = quarter_sine(state->move_steps, SLOW_IN_STEPS,
                              QUARTER_TURN_OVER(SLOW_IN_STEPS));
        break;
    default:
        first = 1.0F;
        second = 1.0F;
        break;
    }
    weights->first_squared = first * first;
    weights->second_squared = second * second;
    weights->first = first;
    weights->second = second;
}

void object_drive_crossfade_fast(int index)
{
    Unit *unit = &units[index];
    CrossfadeWeights *weights = &crossfade_weights[unit->number];
    vector_set(&unit->velocities[0], 0.0F, 0.0F, 0.0F, 1.0F);
    crossfade_weights_fast(index, weights);
}

void crossfade_weights_fast(int index, CrossfadeWeights *weights)
{
    ObjectState *state = &object_states[units[index].record];
    float first;
    float second;
    switch (units[index].move) {
    case CROSSFADE_FIRST_1:
    case CROSSFADE_FIRST_2:
    case CROSSFADE_FIRST_4:
        first = 1.0F;
        second = 0.0F;
        break;
    case CROSSFADE_TO_FIRST:
        first = quarter_sine(state->move_steps, FAST_IN_STEPS,
                             QUARTER_TURN_OVER(FAST_IN_STEPS));
        second = 1.0F - quarter_sine(state->move_steps, FAST_OUT_STEPS,
                                     QUARTER_TURN_OVER(FAST_OUT_STEPS));
        break;
    case CROSSFADE_BY_SPEED:
    case CROSSFADE_SECOND:
        first = 0.0F;
        second = 1.0F;
        break;
    case CROSSFADE_TO_SECOND:
        first = 1.0F - quarter_sine(state->move_steps, FAST_OUT_STEPS,
                                    QUARTER_TURN_OVER(FAST_OUT_STEPS));
        second = quarter_sine(state->move_steps, FAST_IN_STEPS,
                              QUARTER_TURN_OVER(FAST_IN_STEPS));
        break;
    default:
        first = 1.0F;
        second = 1.0F;
        break;
    }
    weights->first_squared = first * first;
    weights->second_squared = second * second;
    weights->first = first;
    weights->second = second;
}

// mesh entries affected by crossfade weights
enum CrossfadeEntry {
    CROSSFADE_GREY_FIRST = 2,
    CROSSFADE_GREY_SECOND = 3,
    CROSSFADE_BLEND_FIRST = 4,
    CROSSFADE_BLEND_SECOND = 5
};

void object_crossfade_prepare(int index)
{
    Unit *unit = &units[index];
    CrossfadeWeights *weights = &crossfade_weights[unit->number];
    ObjectState *state = &object_states[units[index].record];
    for (int i = 0; i < state->part_count; i++) {
        switch (unit->part_entries[i]) {
        case CROSSFADE_GREY_FIRST:
            part_matrix_face_camera(unit,
                                    &unit->matrices[UNIT_OWN_MATRICES + i],
                                    state->parts[i].position,
                                    &unit->matrices[UNIT_OWN_MATRICES + i + 2]);
            part_call_queue(index, i, PART_CALLBACK(part_states_set_blend_grey),
                            &weights->first_squared);
            break;
        case CROSSFADE_GREY_SECOND:
            part_matrix_face_camera(unit,
                                    &unit->matrices[UNIT_OWN_MATRICES + i],
                                    state->parts[i].position,
                                    &unit->matrices[UNIT_OWN_MATRICES + i + 2]);
            part_call_queue(index, i, PART_CALLBACK(part_states_set_blend_grey),
                            &weights->second_squared);
            break;
        case CROSSFADE_BLEND_FIRST:
            part_call_queue(index, i,
                            PART_CALLBACK(part_states_set_factor_alpha),
                            &weights->first);
            break;
        case CROSSFADE_BLEND_SECOND:
            part_call_queue(index, i,
                            PART_CALLBACK(part_states_set_factor_alpha),
                            &weights->second);
            break;
        }
    }
}

// call function with value during drawing. skip the call if either frame pool
// is full
void part_call_queue(int index, int part, PartCall function, float *value)
{
    ModelNode *node = units[index].part_nodes[part];
    PassStates *states = pass_states_find_or_add(&node->states, 0);
    if (!states) {
        return;
    }
    StateCommand *command = state_command_next();
    if (!command) {
        return;
    }
    command->kind = STATE_CALL;
    command->stage = STATE_STAGE_NONE;
    command->first = (StateWord)function;
    command->second = (StateWord)value;
    command->next = states->draw;
    states->draw = command;
    // @hack spelling: derive state_command_count from the incremented command
    // pointer
    command++;
    state_command_count = command - state_commands;
}

// place the part at point in unit coordinates and aim halfway from the frame's
// z axis toward the camera. behind the part, the correction tapers to zero
// directly aft. the x and y rows are unnormalized
void part_matrix_face_camera(Unit *unit, Matrix *out, const float *point,
                             const Matrix *frame)
{
    Vector frame_z = {0.0F, 0.0F, 1.0F, 0.0F};
    __declspec(align(16)) Matrix saved;
    Vector toward;
    matrix_copy_inline(&saved, &matrix_current);
    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_invert_rigid();
    matrix_transform_point(&matrix_current, &toward.x, &camera.position.x);
    toward.x -= point[0];
    toward.y -= point[1];
    toward.z -= point[2];
    vector_normalize(&toward, &toward);
    // @hack redundant: the frame copy overwrites the base matrix
    matrix_copy_inline(&matrix_current, &matrix_base);
    matrix_copy_inline(&matrix_current, frame);
    matrix_transform_direction(&matrix_current, &frame_z.x, &frame_z.x);
    if (vector_dot_inline(&frame_z, &toward) < 0.0F) {
        Vector side;
        vector_cross_inline(&side, &toward, &frame_z);
        vector_cross_inline(&toward, &frame_z, &side);
    }
    toward.x += frame_z.x;
    toward.y += frame_z.y;
    toward.z += frame_z.z;
    vector_normalize(&toward, &toward);
    Vector y_axis = {0.0F, 1.0F, 0.0F, 0.0F};
    Vector x_row;
    Vector y_row;
    vector_cross_inline(&x_row, &y_axis, &toward);
    vector_cross_inline(&y_row, &toward, &x_row);
    out->m[0] = x_row.x;
    out->m[4] = y_row.x;
    out->m[8] = toward.x;
    out->m[12] = point[0];
    out->m[1] = x_row.y;
    out->m[5] = y_row.y;
    out->m[9] = toward.y;
    out->m[13] = point[1];
    out->m[2] = x_row.z;
    out->m[6] = y_row.z;
    out->m[10] = toward.z;
    out->m[14] = point[2];
    out->m[3] = 0.0F;
    out->m[7] = 0.0F;
    out->m[11] = 0.0F;
    out->m[15] = 1.0F;
    matrix_copy_inline(&matrix_current, &saved);
}

// use *value as the blend factor for texture stage 1
void part_states_set_factor_alpha(float *value)
{
    render_state_set_cached_inline(D3DRS_VERTEXBLEND, D3DVBF_DISABLE);
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR,
                                   ((int)(*value * 255.0F) << 24) | 0xffffff);
    texture_stage_state_set_cached_inline(1, D3DTSS_COLOROP,
                                          D3DTOP_BLENDFACTORALPHA);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    texture_set_cached(2, 0);
    texture_stage_state_set_cached_inline(2, D3DTSS_COLOROP, D3DTOP_DISABLE);
    texture_stage_state_set_cached_inline(2, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
}

// set the blend colour to opaque grey with intensity *value
void part_states_set_blend_grey(float *value)
{
    render_state_set_cached_inline(D3DRS_VERTEXBLEND, D3DVBF_DISABLE);
    unsigned int grey = (unsigned int)FLOAT_WORD((*value * 255.0F));
    grey = 0xff << 24 | grey << 16 | grey << 8 | grey;
    render_state_set_cached_inline(D3DRS_BLENDCOLOR, grey);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    texture_set_cached(1, 0);
    texture_stage_state_set_cached_inline(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    texture_stage_state_set_cached_inline(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
}
