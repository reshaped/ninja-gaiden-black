// the handlers of STG_BOFF_01 to _03, STG_RM_BOF02 and STG_BOFF_05
#ifndef STAGE_SET_BOFF_H
#define STAGE_SET_BOFF_H

struct ModelFile;
struct Stage;
struct StageMessage;

// each of these acts for the stage whose id the message carries, STG_BOFF_01 to
// _03, and returns 0.
//
// STG_BOFF_01 has a dock (stage/dock.h), two water surfaces and a reflector. it
// also has three particle emitters, and a sound that fades in while the player
// is near. the emitters run while the map is MAP_CAVE, or is MAP_BOFF_01 with
// room 32 ready (map/room.h). the signal (STG_BOFF_01, 0) stops them, and
// (STG_BOFF_01, 1) lets only the first emit. a paused world leaves the emitters
// and the sound as they are.
//
// STG_BOFF_01 has five meshes that receive shadows, and so has STG_BOFF_03.
// STG_BOFF_02 has seven. on MAP_BOFF_01, each of the seven receives them only
// while the player is in a room on the mesh's own list. STG_BOFF_02's start
// also runs boff_materials_draw_clear. STG_BOFF_03's step tilts the tower
// (tower.h)
int boff_start(Stage *stage, StageMessage *message);
int boff_step(Stage *stage, StageMessage *message);
// free STG_BOFF_01's dock, water surfaces and reflector
int boff_end(Stage *stage, StageMessage *message);
// take the particle lists of STG_BOFF_01's emitters. boff_step gives them their
// models. file is unused, here and in boff_released
int boff_loaded(ModelFile *file, StageMessage *message);
// free those lists, stop the sound and clear the signal (STG_BOFF_01, 0)
int boff_released(ModelFile *file, StageMessage *message);

// have each material on the stage's pieces that draws by
// MATERIAL_DRAW_PUSH_BUFFER_INDICES draw by MATERIAL_DRAW_PUSH_BUFFER. it
// returns 0
int boff_materials_draw_clear(Stage *stage);

// in STG_RM_BOF02, scene_clock moves and fades billboards in scenes 0x2b and
// 0x52. paused steps return 1 and skip updates. otherwise return 0.
//
// request 30 fps at clock 60 of scene 0x2b and on entry to 0x52. request 60 at
// clock 601 of 0x2b, outside scenes and on exit
int rm_boff_02_start(Stage *stage);
int rm_boff_02_step(Stage *stage);
int rm_boff_02_draw(Stage *stage);
int rm_boff_02_end(Stage *stage);

// STG_BOFF_05 starts in SHADOW_MODE_IDLE. CHAR_S_MUR and ITEM_SM_SW share a
// shadow. handlers return 0
int boff_05_start(void);
int boff_05_step(void);
int boff_05_end(void);

#endif
