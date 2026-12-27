// resolve the codes in decision.h for the current character
#ifndef AI_DECISION_CODES_H
#define AI_DECISION_CODES_H

#include "ai/decision.h"

struct Unit;

// write the point to the first three floats of to and return 1. if the code has
// no point, zero all four floats and return 0
int decision_code_point(float *to, int code);
// store the measurement in decision_measures, or clear it if the code has no
// point. the low nibble must be below DECISION_MEASURES
void decision_code_measure(int code);
// follow the chain of values to a unit, or return null. TARGET and OTHER
// require a character with a state
Unit *decision_code_unit(int code);
// selected value or null
DecisionValue *decision_code_value(int code);
// return the point's area in the group's route graph, or ROUTE_NONE. TARGET
// uses the player's last known area unless struck_ahead or held_point.on
// overrides the point. stopped groups keep their last reading
unsigned char decision_code_area(unsigned char code);

// write the result as three floats. a missing base point defaults to the world
// origin before adding the offset. decision_code_point still succeeds
void decision_value_point(float *to, DecisionValue *value);

// the four setters ignore codes outside the value range

// use stand_on as the base point and clear the offset
void decision_value_reset(unsigned char code, unsigned char stand_on);
// set the offset in the given DECISION_SPACE_. an unknown direction clears the
// offset
void decision_value_set_move(unsigned char code, unsigned char space,
                             unsigned char direction, float amount);
// copy three floats in the given DECISION_SPACE_
void decision_value_set_offset(unsigned char code, unsigned char space,
                               const float *offset);
// freeze the current world position and clear the offset
void decision_value_keep_point(unsigned char code);

// write the axis to *axis and 1 to *back for a reversed direction, 0 otherwise.
// random and unknown directions give AXIS_X and 0
void decision_direction_axis(int *axis, int *back, int direction);
// random integer in [min(a,b), max(a,b)). equal bounds return a
int decision_random_between(int a, int b);

#endif
