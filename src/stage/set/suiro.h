// the handlers of the STG_SUIRO_ stages and of STG_RM_TLA02. other stages share
// suiro_10_start and suiro_node_queue
#ifndef STAGE_SET_SUIRO_H
#define STAGE_SET_SUIRO_H

struct ModelNode;
struct Stage;
struct StageMessage;

// STG_SUIRO_00 to _05 and _21. each start takes the stage's water surfaces,
// reflectors, mirrors and ripple grids, and each end gives them back.
// STG_SUIRO_04 also has a dock, which hori_dock_step (hori.h) steps
int suiro_00_start(Stage *stage, StageMessage *message);
int suiro_00_end(Stage *stage);
int suiro_01_start(Stage *stage, StageMessage *message);
int suiro_01_end(Stage *stage);
int suiro_02_start(Stage *stage, StageMessage *message);
int suiro_02_end(Stage *stage);
int suiro_03_start(Stage *stage, StageMessage *message);
int suiro_03_end(Stage *stage);
int suiro_04_start(Stage *stage, StageMessage *message);
int suiro_04_end(Stage *stage);
int suiro_05_start(Stage *stage);
int suiro_05_end(Stage *stage);
int suiro_21_start(Stage *stage, StageMessage *message);
int suiro_21_end(Stage *stage);
// on MAP_MISSION_36, have the screen cleared to the fog's colour rather than
// black (fog_clear_asked, lighting/fog.h)
int suiro_00_step(void);
// outside scenes the player's room selects the visible nodes. sound plays while
// either the player or the camera is in its own zone, fading at the edge. rooms
// 8 and 9 ignore the camera zone. playback continues into scenes and after
// stage exit
int suiro_02_step(Stage *stage, StageMessage *message);

// set shadow_mode to SHADOW_MODE_IDLE (shadow/projector.h). stages with nothing
// but a shadow to start share it
int suiro_10_start(void);
// CHAR_YOKU's shadow. STG_SUIRO_10 and _11 cast it only in scenes, and never in
// scene 0x13. in scene 0x12, while scene_clock is from 241 to 1375, the step
// casts no shadow and clears focus_receivers_enabled (shadow/buffer.h)
int suiro_10_step(void);
int suiro_10_end(void);
// STG_RM_TLA02's shadow of CHAR_TAIKE and CHAR_GAMOF. both must be in play,
// with a SOBJ_GL_SDW01 for the shadow's texture
int rm_tailon_a_02_draw(void);
int rm_tailon_a_02_end(void);

// queue the node's mesh with the stage model. a null node does nothing. set the
// node matrix and alpha beforehand. pausing preserves its current lights
void suiro_node_queue(Stage *stage, ModelNode *node);

#endif
