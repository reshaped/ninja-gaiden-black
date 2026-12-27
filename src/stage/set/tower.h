// the handlers of STG_TOWER_01 and STG_TOWER_06, and the tilt that STG_TOWER_01
// and STG_BOFF_03 give the map frame
#ifndef STAGE_SET_TOWER_H
#define STAGE_SET_TOWER_H

struct Stage;
struct StageMessage;

// the keys of the stages' signals (stage/dispatch.h)

// while it is up, STG_TOWER_01's step gives the screen's shade (screen/shade.h)
// two greys, lighter as a level rises. the two signals below move the level,
// which shows only while this one is up
#define TOWER_01_SHADE_SIGNAL 1
// over and over, the level rests at 0 for 45 steps, then rises to 1 and falls
// back to 0 over 45
#define TOWER_01_PULSE_SIGNAL 2
// over and over, the level rests at 0 for 45 steps, then goes to 0.25, to -0.25
// and back to 0 over 45. TOWER_01_PULSE_SIGNAL wins over it
#define TOWER_01_SWING_SIGNAL 3
// STG_TOWER_06's step hides the pieces of meshes 1 and 0x19, throws particles
// from the stage's spawn places, and lowers the signal
#define TOWER_06_THROW_SIGNAL 0

// each acts for the stage whose id the message carries. as either stage starts,
// the materials of some of its meshes are set to receive shadows
int tower_start(Stage *stage, StageMessage *message);
int tower_step(Stage *stage, StageMessage *message);
int tower_draw(Stage *stage, StageMessage *message);
int tower_end(Stage *stage, StageMessage *message);

// the first gives STG_TOWER_01 its receiver rules (shadow/light.h), and the
// second steps its shade. neither does anything for another stage's id
int tower_01_receivers_start(Stage *stage, StageMessage *message);
void tower_01_pulse_step(StageMessage *message);
// STG_TOWER_06's start takes a particle list. where no list is free, the step
// still hides the pieces, but throws nothing
int tower_06_spawns_start(Stage *stage);
int tower_06_spawns_step(Stage *stage, StageMessage *message);
// show part 5 of the stage's pieces of mesh 1 while any scene plays. outside
// scenes, show it only on the pieces less than 12 above the player, and hide it
// on the others. it sets the part on no more than the first 28 shown pieces
int tower_06_parts_shown_update(Stage *stage);

// turn the current map frame (map/frame.h) about z, by up to half a turn as the
// player goes along z. the player's place is taken in the map's space.
//
// on MAP_CORE_01 in STG_TOWER_01, the frame turns while the player is below a y
// of 13. on MAP_BOFF_01 in STG_BOFF_03, it turns while the player has an x from
// -113 to -103 and a z of -60 or less. past those bounds the turn is 0 at once.
// on any other map, or in any other stage, it does nothing and returns 1. else
// it returns 0.
//
// the player must be in a stage. while player_stage_index is STAGE_NONE, it
// reads past the end of stages
int tower_tilt_step(void);

#endif
