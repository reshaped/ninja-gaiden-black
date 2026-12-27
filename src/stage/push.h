// the push of STG_SSATO_05 on the units in its water
#ifndef STAGE_PUSH_H
#define STAGE_PUSH_H
#include "math/vector.h"

// ssato_05_box_push treats ground and air alike
#define PUSH_CASE_GROUND 0 // MOVE_CLASS_GROUND or MOVE_CLASS_KEPT_ON_REST
#define PUSH_CASE_AFLOAT 1 // MOVE_CLASS_AFLOAT
#define PUSH_CASE_UNDERWATER 2 // MOVE_CLASS_UNDERWATER
#define PUSH_CASE_ALOFT 3 // MOVE_CLASS_ALOFT

// return 1 for an afloat or submerged unit while STG_SSATO_05 is loaded.
// otherwise return 0 with x, y and z cleared. null pointers return 0 before
// any write.
//
// when the player is in the box, all units get the same push. outside the
// box, the current pushes each unit away from the center within a radius of
// 30. the radial push loses its vertical component even underwater. rotating
// the MapFrame leaves the box push unchanged and turns the radial push the
// wrong way
int ssato_05_box_push(Vector *push, const float *point, int move_case);

#endif
