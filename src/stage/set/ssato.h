// the handlers of the STG_SSATO_ stages
#ifndef STAGE_SET_SSATO_H
#define STAGE_SET_SSATO_H

struct Stage;
struct StageMessage;

// STG_SSATO_01 and _13 have only receiver rules (shadow/light.h).
// ssato_rules_end ends both
int ssato_01_start(Stage *stage);
int ssato_13_start(Stage *stage);
int ssato_rules_end(Stage *stage);
// STG_SSATO_02's shadow, which the CHAR_AYANE casts
int ssato_02_step(void);
int ssato_02_end(void);
// STG_SSATO_03 has receiver rules, and two nodes drawn while the player is in
// room 14, 21 or 22. while its signal SSATO_03_RECEIVERS_HELD_SIGNAL is up,
// each step clears focus_receivers_enabled (shadow/buffer.h)
#define SSATO_03_RECEIVERS_HELD_SIGNAL 2
int ssato_03_start(Stage *stage);
int ssato_03_step(Stage *stage);
int ssato_03_end(Stage *stage);
// STG_SSATO_05 has the wind, a dock (stage/dock.h), two reflectors and four
// water surfaces. the start also clears the stencil of twelve meshes, and the
// end leaves the wind blowing
int ssato_05_start(Stage *stage, StageMessage *message);
int ssato_05_step(Stage *stage);
int ssato_05_end(Stage *stage);
// in scene 4, draw STG_SSATO_14's flicker. every update at scene_clock 0 takes
// five nodes and a light for it, so a clock held at 0 takes them again and
// again
int ssato_14_update(Stage *stage);
// the end of STG_SSATO_14 and STG_ZPLN_01: free the stage's node slots
int ssato_nodes_end(Stage *stage);
// the sound follows the player along a line and fades at zone edges.
// STG_SSATO_99 uses the first zone and _98 accepts either. entering a scene or
// leaving the stage does not stop playback. the wind started by ssato_99_start
// also persists
int ssato_99_start(void);
int ssato_99_step(Stage *stage, StageMessage *message);
int ssato_99_end(void);
int ssato_98_start(void);
int ssato_98_step(Stage *stage, StageMessage *message);
int ssato_98_end(void);

#endif
