// stage handlers for STG_TLNA_, STG_RM_TLA01 and STG_RM_TLA03
#ifndef STAGE_SET_TAILON_A_H
#define STAGE_SET_TAILON_A_H

struct Model;
struct PassStates;
struct ShadowProjector;
struct Stage;
struct StageMessage;

// dispatch STG_TLNA_ and STG_RM_TLA01 by message ID. tailon_a_end releases
// nodes and clears receiver rules. the next stage in that slot inherits the
// shadow boxes.
//
// _01, _06, _08 and STG_RM_TLA01 control the screen filter using unit textures.
// all except _01 turn it off at exit. STG_RM_TLA01 runs part of its scene at 30
// fps and requests 60 on exit
int tailon_a_start(Stage *stage, StageMessage *message);
int tailon_a_step(Stage *stage, StageMessage *message);
int tailon_a_draw(Stage *stage, StageMessage *message);
int tailon_a_end(Stage *stage, StageMessage *message);

// the scene of the SOBJ_TLA_WP01
#define WP01_SCENE 0x62
// STG_RM_TLA03 allocates nodes on start and releases them on end. only
// WP01_SCENE updates and draws them. fade nodes in at SOBJ_TLA_WP01 through
// scene_clock 840. the later nodes appear at the player. allocation failures
// leave null nodes that draw and end dereference
int rm_tailon_a_03_start(Stage *stage);
int rm_tailon_a_03_step(Stage *stage);
int rm_tailon_a_03_draw(Stage *stage);
int rm_tailon_a_03_end(Stage *stage);

// the nodes that STG_TLNA_02 to _07 draw by the player's room. STG_TLNA_12 to
// _17 take the same nodes, each by the start named for it. nothing draws
// STG_TLNA_17's
void tailon_a_02_room_nodes_start(Stage *stage);
void tailon_a_12_room_nodes_start(Stage *stage);
void tailon_a_02_room_nodes_draw(Stage *stage);
void tailon_a_03_room_nodes_start(Stage *stage);
void tailon_a_13_room_nodes_start(Stage *stage);
void tailon_a_03_room_nodes_draw(Stage *stage);
// draw those of STG_TLNA_03's nodes that show in rooms 3, 9 and 45
void tailon_a_03_rooms_3_9_45_nodes_draw(Stage *stage);
void tailon_a_04_room_nodes_start(Stage *stage);
void tailon_a_14_room_nodes_start(Stage *stage);
void tailon_a_04_room_nodes_draw(Stage *stage);
void tailon_a_05_room_nodes_start(Stage *stage);
void tailon_a_15_room_nodes_start(Stage *stage);
void tailon_a_05_room_nodes_draw(Stage *stage);
void tailon_a_06_room_nodes_start(Stage *stage);
void tailon_a_16_room_nodes_start(Stage *stage);
void tailon_a_06_room_nodes_draw(Stage *stage);
void tailon_a_07_room_node_start(Stage *stage);
void tailon_a_17_room_node_start(Stage *stage);
void tailon_a_07_room_node_draw(Stage *stage);

// STG_TLNA_06's node, drawn while the player is in one of three boxes. it fades
// in over 30 frames
void tailon_a_06_box_node_start(Stage *stage);
void tailon_a_06_box_node_draw(Stage *stage);
// the nodes STG_TLNA_06 and _16 draw in BURST_SCENE and scenes 0x22 and 0x25
void tailon_a_06_scene_nodes_start(Model *model);
void tailon_a_06_scene_nodes_draw(Stage *stage);
// STG_TLNA_01's node, drawn in scene 8 while scene_clock is from 0x2d1 to
// 0x4cd. the draw also turns the fog of the node's mesh on in scene 8 until
// scene_clock 0x4ec, and off at any other time
void tailon_a_01_scene_node_start(Stage *stage);
void tailon_a_01_scene_node_draw(Stage *stage);

// the nodes of STG_TLNA_03 to _06 that swell and shrink. STG_TLNA_13 to _16
// start them too, but nothing draws theirs
void tailon_a_03_pulses_start(Stage *stage);
void tailon_a_03_pulses_draw(Stage *stage);
void tailon_a_04_pulses_start(Stage *stage);
void tailon_a_04_pulses_draw(Stage *stage);
void tailon_a_05_pulses_start(Stage *stage);
void tailon_a_05_pulses_draw(Stage *stage);
void tailon_a_06_pulses_start(Stage *stage);
void tailon_a_06_pulses_draw(Stage *stage);

// the water surface and the reflector of STG_TLNA_03 and _13, and of _05 and
// _15. each returns 0
int tailon_a_03_water_start(Stage *stage, const StageMessage *message);
int tailon_a_03_water_end(Stage *stage);
int tailon_a_05_water_start(Stage *stage, const StageMessage *message);
int tailon_a_05_water_end(Stage *stage);

// STG_RM_TLA01 times drops, flashes and glares by scene_clock. missing
// CHAR_R_RYU at a burst blocks this and all later bursts. a missing unit at
// a glare causes a read past units.
//
// draw also disables fog on stage meshes 0xe, 0x18, 0x19 and 0x1c
void rm_tailon_a_01_drops_start(Stage *stage);
void rm_tailon_a_01_drops_draw(Stage *stage);
// take a node of mesh 0xe. nothing draws the node
void rm_tailon_a_01_mesh_e_start(Stage *stage);

// the next two emit particles onto fade_drag_particles near a unit, and do
// nothing while the world is paused. a particle shows only while that unit
// does, and ends with it

// in scene 0x3e, emit a particle near the CHAR_HELI every eighth frame
void tailon_a_17_scene_3e_emit(void);
// in WP01_SCENE from scene_clock 80, emit a particle near the SOBJ_TLA_WP01
// every fourth frame. at scene_clock 0x32a it also releases the screen's spin
// (game/requests.h) and starts its sound. at 0x370 it puts the player in
// room 42
void tailon_a_01_scene_62_emit(void);

// the scene of STG_TLNA_08's shadows and burst
#define BURST_SCENE 0x23
// step CHAR_REI's shadow, or CHAR_GAMOF's from scene_clock 0x1130. it clears
// focus_receivers_enabled (shadow/buffer.h) while scene_clock is from 0xc31 to
// 0x10cc
void tailon_a_08_shadows_step(void);
// end whichever of the two shadows runs
void tailon_a_08_shadow_end(void);
// the burst: a flash, debris and beams, drawn while a CHAR_REI is in play
void tailon_a_08_burst_start(Stage *stage);
void tailon_a_08_burst_draw(Stage *stage);

// CHAR_MASA casts this shadow in two STG_TLNA_04 scenes
extern ShadowProjector tailon_a_masa_shadow;
int tailon_a_masa_shadow_want(void *argument);
int tailon_a_masa_shadow_list(void *argument);
int tailon_a_masa_shadow_draw(void *argument);

// the saved_game.event_flags index of the flag that hides STG_TLNA_98's
// orbiters and has tailon_a_proximity_fog_apply set its third fog
#define THIRD_FOG_FLAG 0x64

// STG_TLNA_98 orbiters circle the player in a separate fog. hide them during
// scenes or while ORBITERS_HIDDEN_FLAG is set
void tailon_a_98_orbiters_start(Stage *stage);
void tailon_a_98_orbiters_draw(Stage *stage);
// a plane across STG_TLNA_98's view. outside scenes the draw steps the plane's
// texture animations, but nothing draws the plane
void tailon_a_98_plane_start(Stage *stage);
void tailon_a_98_plane_draw(void);
// two of STG_TLNA_98's nodes. as the proximity level rises, a texture of the
// first node fades out and the second node fades in. on MAP_TAILON_A_05 the
// draw runs tailon_a_proximity_raise first
void tailon_a_98_proximity_nodes_start(Model *model);
void tailon_a_98_proximity_nodes_draw(Stage *stage);

// the functions below raise or read saved_game.proximity_level, which runs from
// 0 to PROXIMITY_LEVEL_FULL

// keep the highest proximity level reached. the level is full at the map
// point and falls to zero at the outer radius
void tailon_a_proximity_raise(void);
// fade out texture stage 1 as proximity rises. keep the returned list head in
// the node's states. a full pool leaves the texture stage unfaded
PassStates *tailon_a_proximity_fade_queue(PassStates *list);
// outside scenes, set the fog in force (lighting/fog.h) to a blend of a far and
// a near fog by the level. while THIRD_FOG_FLAG is set, a third fog takes their
// place. while the player is in a certain box, the fog is left alone
void tailon_a_proximity_fog_apply(void);
// blend the colors in unit_sets[0..18]. level 0 uses sets 19..37 and
// PROXIMITY_LEVEL_FULL uses 38..56. keep the directions from sets 19..37.
// skip during scenes, without a lighting file or in STG_TLNB_11
void tailon_a_proximity_lighting_apply(void);

#endif
