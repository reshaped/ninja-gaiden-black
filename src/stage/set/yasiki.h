// handlers for the STG_YASIK_ stages, STG_E3YS00 to _02 and STG_RM_YSK01 to
// _03. stages in other sets also use some of these _end handlers
#ifndef STAGE_SET_YASIKI_H
#define STAGE_SET_YASIKI_H

struct Model;
struct Stage;
struct StageMessage;

// STG_YASIK_00 has receiver rules (shadow/light.h), a signal, and rings of
// particles in scene 0x6e. zeppelin_rules_nodes_end (zeppelin.h) ends it
int yasiki_00_start(Stage *stage);
int yasiki_00_step(Stage *stage, StageMessage *message);
// the key of STG_YASIK_00's signal (stage/dispatch.h). the signal is up while
// the player stands in a box. a pause leaves it as it is
#define YASIKI_00_IN_BOX_SIGNAL 0xff
// STG_YASIK_00's rings. the start takes their nodes from model, and the step
// draws them. unless the world is paused, the step also moves them. at set
// values of scene_clock it starts more rings, and an EFFECT_SCENE_BLOOD on the
// first CHAR_GENIN. over two spans of scene_clock it clears
// focus_receivers_enabled (shadow/buffer.h)
void yasiki_00_rings_start(Model *model);
void yasiki_00_rings_step(Model *model);

// STG_YASIK_01 and _02 take nodes as they start, but nothing draws them.
// yasiki_02_start also starts STG_E3YS00 to _02, and gives each stage it starts
// its shadow boxes (shadow/light.h)
int yasiki_01_start(Stage *stage);
int yasiki_02_start(Stage *stage);
// the end of STG_YASIK_01, STG_ZPLN_04, STG_RM_HOR01 and STG_RM_TLB01: free the
// stage's node slots
int yasiki_nodes_end(Stage *stage);
// the end of STG_YASIK_02, _03 and STG_E3YS00 to _02: free the stage's node
// slots, and take its shadow boxes away
int yasiki_02_end(Stage *stage);
// STG_YASIK_03 has shadow boxes only while the player is in rooms 36 to 38
int yasiki_03_start(Stage *stage);
int yasiki_03_draw(Stage *stage);
// STG_YASIK_04 has only receiver rules. yasiki_rules_end ends STG_YASIK_04,
// STG_CHRCH_01 and STG_CHRCH_02
int yasiki_04_start(Stage *stage);
int yasiki_rules_end(Stage *stage);

// CHAR_MURAI casts the STG_YASIK_06 shadow. CHAR_R_MUR takes over during
// scene 2 and alternates with CHAR_AYANE in scene 3. startup also disables
// stencil testing on selected meshes. MAP_MISSION_00 clears the screen to
// the fog color.
//
// scene 3 rolls the focus view. when SOBJ_GL_SDW02 appears, the focus
// buffer starts using that object's texture
int yasiki_06_start(Stage *stage);
int yasiki_06_draw(Stage *stage, StageMessage *message);
int yasiki_06_end(Stage *stage);

// STG_YASIK_99 has the water's two sounds, piece_tint (stage/piece/tint.h), and
// the shader pair of the pieces that wave (stage/piece/wave.h). the sounds play
// while the player is in a zone (stage/zone.h), and fade at its edge. neither a
// scene's start nor the stage's end stops them
int yasiki_99_start(Stage *stage, StageMessage *message);
int yasiki_99_step(Stage *stage, StageMessage *message);
int yasiki_99_end(Stage *stage, StageMessage *message);
// the keys of STG_YASIK_99's signals. the tint obeys them only while it holds
// its first colour. once it leaves that colour, only the stage's start brings
// it back
#define YASIKI_99_TINT_FIRST_SIGNAL 7 // changes nothing
// blend to the second colour over 240 steps
#define YASIKI_99_TINT_BLEND_SIGNAL 8
// take the second colour at once. it wins over YASIKI_99_TINT_BLEND_SIGNAL
#define YASIKI_99_TINT_SECOND_SIGNAL 9

// turn fog on for the material of the first part of STG_RM_YSK01's mesh 1
// (Material.fog, model/material.h)
int rm_yasiki_01_start(Stage *stage);
// in STG_RM_YSK02, use the texture of SOBJ_GL_SDW02 for the focus buffer as
// soon as the scene creates the object. keep the focus buffer's view still
// while scene_clock runs from 0x7b9 to 0x8d4 (focus_view_kept, shadow/buffer.h)
int rm_yasiki_02_step(void);
// STG_RM_YSK03's shadow, which CHAR_AYANE casts while scene_clock is from 0x2f3
// to 0x3ec. suiro_10_start (suiro.h) starts the stage
int rm_yasiki_03_draw(Stage *stage, StageMessage *message);
int rm_yasiki_03_end(void);

#endif
