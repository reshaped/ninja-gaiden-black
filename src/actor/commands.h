#ifndef ACTOR_COMMANDS_H
#define ACTOR_COMMANDS_H

#include "actor/actor.h"
#include "actor/operand.h"

// count is the number of 4-byte words after SequenceOp. the payload is a
// command record or an array of operands
//
// operand 0 normally receives the result. arithmetic reads operands 1 and 2 in
// order. with two operands, it reads 0 and 1 instead
//
// most commands return SEQUENCE_NEXT and skip invalid operands. unchecked
// operands must resolve. unit selectors must name a unit unless noted. ending
// the actor sets life to zero and returns SEQUENCE_STOP

int actor_end(Actor *actor);

struct ActorChild {
    unsigned short id;
    short argument;
    short inherit_all;
};
// queue a child on the same unit. a full queue drops the request
int actor_child_queue(Actor *actor, const ActorChild *record);
// select the part for subsequent operand lookups. accepts an unchecked word or
// ACTOR_OPERAND_INDEX
int actor_part_select(Actor *actor, const ActorOperand *operand);
int actor_buffered_set(Actor *actor, const unsigned char *on);

// word copies read the source unchecked. division by zero faults

struct ActorWordValue {
    ActorOperand to;
    short value;
};
struct ActorWordRange {
    ActorOperand to;
    short low;
    short high;
};
int actor_word_set(Actor *actor, const ActorWordValue *record);
int actor_word_copy(Actor *actor, const ActorOperand *operands);
int actor_words_add(Actor *actor, const ActorOperand *operands,
                    unsigned short count);
int actor_words_subtract(Actor *actor, const ActorOperand *operands,
                         unsigned short count);
int actor_words_multiply(Actor *actor, const ActorOperand *operands,
                         unsigned short count);
int actor_words_divide(Actor *actor, const ActorOperand *operands,
                       unsigned short count);
int actor_words_remainder(Actor *actor, const ActorOperand *operands,
                          unsigned short count);
// inclusive range. require 0 <= high - low <= RAND_MAX
int actor_word_random(Actor *actor, const ActorWordRange *record);

struct ActorUnsignedWordRange {
    ActorOperand to;
    unsigned short low;
    unsigned short high;
};
int actor_unsigned_word_set(Actor *actor, const ActorWordValue *record);
int actor_unsigned_word_copy(Actor *actor, const ActorOperand *operands);
int actor_unsigned_words_add(Actor *actor, const ActorOperand *operands,
                             unsigned short count);
int actor_unsigned_words_subtract(Actor *actor, const ActorOperand *operands,
                                  unsigned short count);
int actor_unsigned_words_multiply(Actor *actor, const ActorOperand *operands,
                                  unsigned short count);
int actor_unsigned_words_divide(Actor *actor, const ActorOperand *operands,
                                unsigned short count);
int actor_unsigned_words_remainder(Actor *actor, const ActorOperand *operands,
                                   unsigned short count);
int actor_unsigned_word_random(Actor *actor,
                               const ActorUnsignedWordRange *record);

struct ActorVariableValue {
    ActorOperand to;
    float value;
};
struct ActorVariableRange {
    ActorOperand to;
    float low;
    float high;
};
int actor_variable_set(Actor *actor, const ActorVariableValue *record);
int actor_variable_copy(Actor *actor, const ActorOperand *operands);
// one operand takes the square root in place
int actor_variable_root(Actor *actor, const ActorOperand *operands,
                        unsigned short count);
int actor_variables_add(Actor *actor, const ActorOperand *operands,
                        unsigned short count);
int actor_variables_subtract(Actor *actor, const ActorOperand *operands,
                             unsigned short count);
int actor_variables_multiply(Actor *actor, const ActorOperand *operands,
                             unsigned short count);
int actor_variables_divide(Actor *actor, const ActorOperand *operands,
                           unsigned short count);
// write sine and cosine of operand 2 to operands 0 and 1. either destination
// can be absent
int actor_variable_sin_cos(Actor *actor, const ActorOperand *operands);
int actor_variable_random(Actor *actor, const ActorVariableRange *record);
int actor_variables_max(Actor *actor, const ActorOperand *operands,
                        unsigned short count);
int actor_variables_min(Actor *actor, const ActorOperand *operands,
                        unsigned short count);

// convert between a float and a signed or unsigned word. interpret
// ACTOR_OPERAND_ARGUMENT as signed here

// truncate toward zero
int actor_word_from_variable(Actor *actor, const ActorOperand *operands);
int actor_variable_from_word(Actor *actor, const ActorOperand *operands);
// convert a signed engine angle to radians
int actor_variable_from_angle(Actor *actor, const ActorOperand *operands);

// recover an angle in [0, 2 pi] from the cosine in operand 2 and the sign of
// the sine in operand 1. all three floats are unchecked
int actor_angle_from_cosine(Actor *actor, const ActorOperand *operands);

// copy and componentwise arithmetic preserve w. scaling, division, cross
// products and normalization set w to zero

struct ActorPointValue {
    ActorOperand to;
    float x;
    float y;
    float z;
};
// set w to 1
int actor_point_set(Actor *actor, const ActorPointValue *record);
// read x, y and z from the next three floats and set w to 1
int actor_point_set_variables(Actor *actor, const ActorOperand *operands);
int actor_point_copy(Actor *actor, const ActorOperand *operands);
int actor_points_add(Actor *actor, const ActorOperand *operands,
                     unsigned short count);
int actor_points_subtract(Actor *actor, const ActorOperand *operands,
                          unsigned short count);
int actor_points_multiply(Actor *actor, const ActorOperand *operands,
                          unsigned short count);
// the final operand is a scalar
int actor_point_scale(Actor *actor, const ActorOperand *operands,
                      unsigned short count);
int actor_point_divide(Actor *actor, const ActorOperand *operands,
                       unsigned short count);
// with two operands, store the squared length of the second
int actor_point_dot(Actor *actor, const ActorOperand *operands,
                    unsigned short count);
int actor_points_cross(Actor *actor, const ActorOperand *operands,
                       unsigned short count);

struct ActorPointComponent {
    ActorOperand to; // a variable
    ActorOperand point;
    unsigned short component; // an ACTOR_COMPONENT_
};

#define ACTOR_COMPONENT_X 0x1
#define ACTOR_COMPONENT_Y 0x10
#define ACTOR_COMPONENT_Z 0x100
#define ACTOR_COMPONENT_W 0x1000

// both operands are unchecked. an unknown component leaves the result unchanged
int actor_point_component(Actor *actor, const ActorPointComponent *record);
// normalize in place with one operand
int actor_point_normalize(Actor *actor, const ActorOperand *operands,
                          unsigned short count);
// direction from operand 1 to operand 2, scaled to the length in operand 3.
// point operands are unchecked
int actor_point_toward(Actor *actor, const ActorOperand *operands);

// choose a random ACTOR_POSITION around the given centre and radius. all
// operands are unchecked

// pick a point on a horizontal circle around operand 0. operand 1 gives the
// radius and operand 2 the height above the centre
int actor_point_random_circle(Actor *actor, const ActorOperand *operands);
// samples cluster near the y poles
int actor_point_random_sphere(Actor *actor, const ActorOperand *operands);

// operands after the destination give direction, radius and minimum climb. copy
// directions of length 0.0001 or less unchanged. all operands are unchecked
int actor_point_random_cone(Actor *actor, const ActorOperand *operands);

// rotate about local axes. angles are in radians, either one float or the x, y
// and z components of a point

int actor_matrix_reset(Actor *actor, const ActorOperand *operands);
int actor_matrix_copy(Actor *actor, const ActorOperand *operands);
int actor_matrix_copy_rotation(Actor *actor, const ActorOperand *operands);
int actor_matrix_turn_x(Actor *actor, const ActorOperand *operands);
int actor_matrix_turn_y(Actor *actor, const ActorOperand *operands);
int actor_matrix_turn_z(Actor *actor, const ActorOperand *operands);
int actor_matrix_turn_xyz(Actor *actor, const ActorOperand *operands);
int actor_matrix_turn_zyx(Actor *actor, const ActorOperand *operands);
// transform a point in place with two operands. set w to 1
int actor_point_transform(Actor *actor, const ActorOperand *operands,
                          unsigned short count);
// multiply operand 2 by operand 1 in that order. with two operands, multiply
// operand 1 by the destination
int actor_matrices_multiply(Actor *actor, const ActorOperand *operands,
                            unsigned short count);
// preserve the destination's translation
int actor_matrices_multiply_rotation(Actor *actor, const ActorOperand *operands,
                                     unsigned short count);
// extract xyz angles in radians
int actor_matrix_angles(Actor *actor, const ActorOperand *operands);

// shared model in LOADED_MODEL
#define ACTOR_MODEL_LOADED 6
// select the mesh at Actor.frame in the shared model or a unit's model. a
// missing mesh node leaves node null. when using a unit, a missing unit, model
// or frame ends the actor
int actor_model_set(Actor *actor, const unsigned short *kind);
// queue a tint on an existing node. draw time reads RGBA from the low bytes of
// words[0..3], so later writes this step count. 0x80 is neutral. actor alpha
// also scales the tint's alpha
int actor_tint(Actor *actor);

struct ActorPlace {
    unsigned short place_kind;
    unsigned short turn_kind;
    short place_part;
    short turn_part;
};
// a one-word record omits both parts and resets them to ACTOR_NO_PART
int actor_place_set(Actor *actor, const ActorPlace *record,
                    unsigned short count);

struct ActorFacing {
    unsigned short facing;
    unsigned short facing_turns;
};
int actor_facing_set(Actor *actor, const ActorFacing *record);
int actor_facing_clear(Actor *actor);
int actor_animate_set(Actor *actor, const short *on);
int actor_scroll_reset(Actor *actor);

struct ActorScale {
    float x;
    float y;
    float z;
};
struct ActorScaleTween {
    float from[3];
    float to[3];
    short steps;
    short ease; // an ACTOR_EASE_
};
struct ActorAlphaTween {
    float from;
    float to;
    short steps;
    short ease; // an ACTOR_EASE_
};
// setting the scale cancels the tween
int actor_scale_set(Actor *actor, const ActorScale *record);
// for repeating curves, to gives a change in scale. otherwise it gives the
// final scale
int actor_scale_tween(Actor *actor, const ActorScaleTween *record);
// apply on the next update. the tween overwrites direct writes to
// ACTOR_OPERAND_ALPHA for two steps, or indefinitely if the last curve repeats
int actor_alpha_set(Actor *actor, const float *value);
int actor_alpha_tween(Actor *actor, const ActorAlphaTween *record);

struct ActorDistanceFade {
    short fade;
    char pad_2[2];
    float fade_far;
    float fade_near;
};
// a one-word record only sets fade
int actor_distance_fade_set(Actor *actor, const ActorDistanceFade *record,
                            unsigned short count);
int actor_inherit_set(Actor *actor, const int *bits);
int actor_inherit_clear(Actor *actor, const int *bits);
// both limits accept an unchecked word or ACTOR_OPERAND_INDEX. values outside
// 0..255 preserve the previous limit
int actor_load_limit_set(Actor *actor, const ActorOperand *operand);
int actor_draw_limit_set(Actor *actor, const ActorOperand *operand);

struct ActorMoveTest {
    unsigned short unit; // an ActorUnitKind
    unsigned short move;
    unsigned short same; // zero tests for a different move
};
// break the loop on a matching test. selecting anything except an item ends the
// actor
int actor_move_test(Actor *actor, const ActorMoveTest *record);

// unknown comparisons fail
#define ACTOR_TEST_EQUAL 0
#define ACTOR_TEST_NOT_EQUAL 1
#define ACTOR_TEST_LESS 2
#define ACTOR_TEST_AT_MOST 3
#define ACTOR_TEST_GREATER 4
#define ACTOR_TEST_AT_LEAST 5

struct ActorComparison {
    ActorOperand a;
    ActorOperand b;
    unsigned short test; // an ACTOR_TEST_
    unsigned short answer; // a SequenceResult
};
// return answer on success. both operands are unchecked
int actor_words_compare(Actor *actor, const ActorComparison *record);
int actor_unsigned_words_compare(Actor *actor, const ActorComparison *record);
int actor_variables_compare(Actor *actor, const ActorComparison *record);

// use an unchecked word or ACTOR_OPERAND_INDEX as the shake ID. the optional
// second operand supplies the origin
int actor_camera_shake(Actor *actor, const ActorOperand *operands,
                       unsigned short count);

struct ActorRumble {
    unsigned short kind; // rumble ID
    unsigned char priority;
    char pad_3;
    unsigned short unit; // the owner, an ActorUnitKind
    char pad_6[2];
    ActorOperand point;
};
// the player's controller tracks the optional point each step until the rumble
// ends
int actor_rumble_start(Actor *actor, const ActorRumble *record);
// test the segment between the two input points in actor coordinates. store the
// nearest stage or object hit in world coordinates. a miss ends the actor. all
// operands are unchecked
int actor_segment_hit(Actor *actor, const ActorOperand *operands);

// grant ownership to the selected unit and store it in other. a failed lookup
// ends the actor

// select the carrier
int actor_other_select_carrier(Actor *actor, const unsigned short *kind);
// select the unit itself
int actor_other_select(Actor *actor, const unsigned short *kind);

struct ActorSound {
    unsigned short unit; // an ActorUnitKind
    char pad_2[2];
    int sound;
    ActorOperand point;
};
// pick a sound variant for this unit. a third word supplies a point for the
// sound to follow. without a valid point, play without positioning
int actor_sound_start(Actor *actor, const ActorSound *record,
                      unsigned short count);
// odd frames only. trace one step ahead in world coordinates. stop the script
// in water or after placing a blood decal at the first hit. mesh kinds 7
// through 12 skip both the decal and the stop
//
// decals_step writes past unit_used_by_effects while the decal lasts
int actor_decal_ahead(Actor *actor);

struct ActorRoutine {
    unsigned short unit; // an ActorUnitKind
    char pad_2[2];
    ActorOperand kind;
    ActorOperand a;
    ActorOperand b;
    ActorOperand c;
};
// all four operands accept unchecked words or ACTOR_OPERAND_INDEX
int actor_unit_routine_start(Actor *actor, const ActorRoutine *record);

#endif
