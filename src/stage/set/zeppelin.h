// the handlers of the STG_ZPLN_ stages. as they start, STG_ZPLN_02, _04, _05
// and _99 also set the stencil of some of their meshes (model/stage_mesh.h)
#ifndef STAGE_SET_ZEPPELIN_H
#define STAGE_SET_ZEPPELIN_H

struct Stage;
struct StageMessage;

// the key of the signal of STG_ZPLN_99 (stage/dispatch.h) that relights the
// STG_ZPLN_ stages
#define ZEPPELIN_99_RELIGHT_SIGNAL 1

// while the relight signal is up, these stages change vertex colors during the
// first 16 steps. each step has its own changes. missed steps never catch up.
//
// STG_ZPLN_01 has two ropes. CHAR_SWAT releases them in scene 6 and CHAR_M_SWA
// in scene 0x6a. suppress shadows on every unit of that kind from scene_clock
// 0x10f through 0x186. ssato_nodes_end handles teardown
int zeppelin_01_start(Stage *stage);
int zeppelin_01_step(Stage *stage);
int zeppelin_02_start(Stage *stage);
int zeppelin_02_step(Stage *stage);
int zeppelin_06_start(Stage *stage);
int zeppelin_06_step(Stage *stage);
// STG_ZPLN_04 has eight nodes. the step draws those that go with the room the
// player is in. yasiki_nodes_end (yasiki.h) ends the stage
int zeppelin_04_start(Stage *stage);
int zeppelin_04_step(Stage *stage);
// STG_ZPLN_05's shadow, which CHAR_DAINA casts. the first step also clears the
// stencil of every CHAR_DAINA in play. the end resets the screen's filter
// (screen/filter.h)
int zeppelin_05_start(Stage *stage);
int zeppelin_05_step(Stage *stage);
int zeppelin_05_end(Stage *stage);
// STG_ZPLN_07 has receiver rules (shadow/light.h), and a node drawn while the
// player is in one of nine rooms
int zeppelin_07_start(Stage *stage);
int zeppelin_07_step(Stage *stage);
// the end of STG_ZPLN_07 and STG_YASIK_00: clear the stage's receiver rules,
// and free its node slots
int zeppelin_rules_nodes_end(Stage *stage);
// wind started in STG_ZPLN_99 persists after exit. outside scenes, trigger
// camera waves and pad rumble every 361 steps. starting a scene cancels the
// waves.
//
// the first step with the relight signal set overwrites map lighting sets. only
// reloading the map file restores them
int zeppelin_99_start(Stage *stage);
int zeppelin_99_step(Stage *stage, StageMessage *message);

// raise zeppelin_05_peak to value, where value is above it. zeppelin_05_start
// puts the peak back to 0. nothing but this function reads it
void zeppelin_05_peak_raise(float value);

#endif
