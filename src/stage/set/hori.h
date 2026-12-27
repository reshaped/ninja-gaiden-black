// the STG_HORI_ stages and STG_RM_HOR01, their dial puzzle, and three swinging
// nodes that STG_TLNA_99 has too
#ifndef STAGE_SET_HORI_H
#define STAGE_SET_HORI_H
#include <math.h>

#include "math/angle.h"
#include "model/node_slot.h"

struct Model;
struct ModelNode;
struct Stage;
struct StageMessage;

// three nodes swing around x by HORI_SWING_DEGREES either way over
// HORI_SWING_PERIOD draws per cycle. STG_HORI_99, STG_RM_HOR01 and STG_TLNA_99
// draw them. STG_HORI_04 allocates the nodes without drawing them
#define HORI_SWINGS 3
#define HORI_SWING_PERIOD 600
#define HORI_SWING_DEGREES 37.0F
extern ModelNode *hori_swing_nodes[HORI_SWINGS];
// counts each swing's draws while the world runs
extern unsigned int hori_swing_phases[HORI_SWINGS];
// about x, in radians. STG_TLNA_08 and _18 keep their swings' angles here
extern float hori_swing_angles[HORI_SWINGS];

// start three swings out of phase, one node per mesh starting at first_mesh
//
// @hack link: plain inline changes the generated code for hori_04_start and
// rm_hori_01_start
__forceinline void hori_swings_take(Model *model, unsigned int first_mesh)
{
    node_slot_take(model, &hori_swing_nodes[0], first_mesh);
    node_slot_take(model, &hori_swing_nodes[1], first_mesh + 1);
    node_slot_take(model, &hori_swing_nodes[2], first_mesh + 2);
    hori_swing_phases[0] = 0;
    hori_swing_phases[1] = 170;
    hori_swing_phases[2] = 410;
}
// return how far a swing at phase is from its middle, in degrees about x
inline float hori_swing_degrees(unsigned int phase)
{
    return sin((phase % HORI_SWING_PERIOD) *
                   (TURN_RADIANS / HORI_SWING_PERIOD) -
               HALF_TURN_RADIANS) *
           HORI_SWING_DEGREES;
}

// the starts of STG_HORI_01 to _03: turn the stencil test off for the stage's
// listed meshes (stage_meshes_stencil_disable, model/stage_mesh.h)
int hori_01_start(Stage *stage);
int hori_02_start(Stage *stage);
int hori_03_start(Stage *stage);
// STG_HORI_04: the start takes a dock (stage/dock.h), a mirror, a reflector, a
// water surface and the swings, and the end gives them back
int hori_04_start(Stage *stage, StageMessage *message);
int hori_04_end(Stage *stage);
// the step of STG_HORI_04 and STG_SUIRO_04: step the stage's dock
int hori_dock_step(Stage *stage);
// STG_HORI_99 takes the STG_HORI_04 resources plus a second water surface.
// the start disables stencil testing as in STG_HORI_01. the end releases
// the resources and leaves the player's light unchanged.
//
// each step updates the dock, draws the swings and clears to the fog color.
// clear this stage's signals and use the last one found to control the player's
// light. key 3 brightens it. any other key dims it until it goes out
int hori_99_start(Stage *stage, StageMessage *message);
int hori_99_step(Stage *stage, StageMessage *message);
int hori_99_end(Stage *stage);
// STG_RM_HOR01: the start takes the swings, and the step draws them
int rm_hori_01_start(Stage *stage);
int rm_hori_01_step(Stage *stage);

// the dial puzzle, which puzzle_run (map/request.h) runs: digits set on the
// dials of a SOBJ_HR_DOOR01 and entered together. without a SOBJ_HR_DOOR01 in
// play, the step reads through a null unit. stage isn't read

// reset the digits to zero. every pad keeps the puzzle's repeat delay and
// period even after the puzzle ends
void hori_dial_start(Stage *stage);
// update and draw the puzzle. return PUZZLE_RUNNING until fade-out ends.
// entering hori_dial_answer gives PUZZLE_SOLVED. wrong digits, giving up or
// running out of health give HORI_DIAL_FAILED
#define HORI_DIAL_FAILED 2
unsigned char hori_dial_step(Stage *stage);
#define HORI_DIAL_DIGITS 4
extern const int hori_dial_answer[HORI_DIAL_DIGITS];
// the digits on the dials, which keep their last values once the puzzle ends
extern unsigned char hori_dial_digits[HORI_DIAL_DIGITS];

#endif
