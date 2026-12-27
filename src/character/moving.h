// unit_movement_step and unit_follow_holders select the character for these
// movement routines. keep this header usable from moving.c
#ifndef CHARACTER_MOVING_H
#define CHARACTER_MOVING_H

#include "math/vector.h"

struct CharacterState;
struct Unit;

// an invalid character index clears moving_unit but leaves moving_state
// pointing to the previous character
extern struct CharacterState *moving_state;
extern struct Unit *moving_unit;
#ifdef __cplusplus
extern "C" {
#endif
extern unsigned short moving_index;
#ifdef __cplusplus
}
#endif
// displacement requested by the move rules before collision
extern float step_shift[4];
// correction toward the supporting surface. action_travel excludes this
extern float step_surface_pull[4];

// finish every unit's movement before applying any holder offsets
void units_step_task(void);
// select this character and move it one step. a non-solid character only clears
// velocity
void unit_movement_step(unsigned short index);
// apply root motion from holders and carriers, then save the resulting position
// in last_point
void unit_follow_holders(unsigned short index);

// turn and move according to the action. reaching the goal clears goal_set and
// goal_kept except during pulls and timed approaches. ACTION_HANG_TURN clears
// face_point_set on alignment. discard movement containing NaN
void moving_action_move(void);
// on a whole-unit hold, add the holder's root_offset in hold coordinates at
// motion start. if hold.part names a linked unit, use that unit's root_offset
void moving_hold_offset_add(void);
// copy root_offset when hanging from the entire carrier. CHAR_HYU_R and
// CHAR_HYU_L also reposition hang.matrix at the root offset
void moving_hang_offset_take(void);
// turn toward the strike target. RULE_KIND_TURN_RATE limits yaw. landing and
// level strikes pull toward the point only during RULE_KIND_PULL_STEPS and zero
// the pull otherwise. after the final chain, skip the turn and leave pull
// unchanged
void moving_turn_toward_touch(void);

// these functions compute one step of world displacement. RULE_KIND_SPEEDS
// specifies acceleration, deceleration and maximum speed

// write forward motion to *to, preserving w. RULE_KIND_AHEAD_SPEED overrides
// the move speed before motion_rate scales it. RULE_KIND_AHEAD_POINT adds
// displacement. TOUCH_KIND_FACE_HEADING and TOUCH_KIND_FACE_DOWN use the body's
// z axis instead of the unit direction
void moving_ahead_move(Vector *to);
// subtract drag from pull. with stick input, push forward by the lost speed
// plus acceleration. without RULE_KIND_SPEEDS, copy pull unchanged. preserve w
void moving_pull(Vector *to);
// push toward the goal even with the stick centered. return 1 and copy pull
// unchanged at the goal. without a goal, zero *to and return 0
int moving_pull_toward(Vector *to);
// accelerate toward the goal and brake to stop there. the caller saves velocity
// in pull. return 1 within GOAL_TOLERANCE or when the next step would
// overshoot. write zero if already there or if the goal or speed rule is
// missing. ACTION_CIRCLE_GOAL curves around face_point if set
int moving_approach_velocity(Vector *velocity);
// add three floats to the position unless any is NaN
void moving_offset_add(const float *offset);

// rotate around local y and rebuild both spaces
void moving_turn_y(int angle);
void moving_turn_y_radians(float radians);
// rotate around heading_up without rebuilding the spaces
void moving_turn_about_up(int angle);
// rotate the selected body axis 1 / steps of the way toward direction and
// rebuild the spaces. skip a zero step count
void moving_turn_to_direction(const Vector *direction, float steps, int axis);
// turn 1/32 of the way toward the last travel direction and rebuild the spaces
void moving_turn_to_travel(void);
// rotate hang.matrix about its own y axis while hanging
void moving_hang_turn_y_radians(float radians);

// compute the rotation aligning the selected body axis with direction. write
// radians to *angle and the local rotation axis to *to. ignore w
void moving_axis_rotation_to_direction(Vector *to, float *angle,
                                       const Vector *direction, int axis);
// previous step's displacement in heading space
void moving_travel_in_space(Vector *to);
// signed heading of a world direction (three floats), within half a turn
int moving_heading_of(const float *direction);
// headings to the aim and face point, or 0 if absent
int moving_aim_heading(void);
int moving_face_point_heading(void);

#endif
