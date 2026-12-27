// a turned place, and the orbit that the orbiters of STG_TLNA_98 and
// STG_TLNB_98 and the rings of STG_CHRCH_04 follow
#ifndef STAGE_SET_PLACE_H
#define STAGE_SET_PLACE_H
#include <d3d8types.h>

#include "math/angle.h"

struct TurnedPlace {
    D3DVECTOR position;
    float degrees; // the turn about y of what stands there
};

// three points move around an ellipse at equal angular intervals. center it
// on the player's x and z in STG_TLNA_98 and STG_TLNB_98 and on the world
// origin in STG_CHRCH_04
#define ORBITERS 3
#define ORBITERS_APART (ANGLE_TURN / ORBITERS)
#define ORBIT_X 120.0F // from the ellipse's centre to its edge along x
#define ORBIT_Z 150.0F // the same along z
#define ORBITER_HEIGHT 45.0F // the first orbiter's y in the world
#define ORBITER_HEIGHT_STEP 10.0F // each one's rise above the one before
// the angles that each draw adds while the world runs
#define ORBIT_STEP 48 // to each orbiter's place along the ellipse
#define SPIN_STEP 0xc00 // to the turn of each node that spins
// the saved_game.event_flags flag that hides the orbiters and the rings
#define ORBITERS_HIDDEN_FLAG 0x5e

#endif
