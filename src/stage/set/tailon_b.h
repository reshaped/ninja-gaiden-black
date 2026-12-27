// stage handlers for STG_TLNB_, STG_EF_TB_01 and STG_RM_TLB01
#ifndef STAGE_SET_TAILON_B_H
#define STAGE_SET_TAILON_B_H

struct Model;
struct ModelNode;
struct ReflectorDesc;
struct Stage;
struct StageMessage;
struct WaterSurfaceDesc;

// dispatch STG_TLNB_ and STG_EF_TB_01 by message ID. tailon_b_end releases
// nodes, clears receiver rules and disables the filter. shadow boxes survive
// for the next occupant of the stage slot.
//
// tailon_b_step runs on update for STG_TLNB_02 and on step elsewhere. it queues
// glows for _01 through _05. on _05 each unpaused step spreads the first twelve
// SOBJ_TLB_WALL parts to ten times their distance from the wall origin
int tailon_b_start(Stage *stage, StageMessage *message);
int tailon_b_step(Stage *stage, StageMessage *message);
int tailon_b_draw(Stage *stage, StageMessage *message);
int tailon_b_end(Stage *stage, StageMessage *message);

// STG_RM_TLB01's start and draw. they show a node that breaks into drifters at
// scene_clock 1080, and the flashes around it. yasiki_nodes_end (yasiki.h) is
// the stage's end
int rm_tailon_b_01_start(Stage *stage, StageMessage *message);
int rm_tailon_b_01_draw(Stage *stage, StageMessage *message);
void rm_tailon_b_01_drifters_start(Stage *stage);
void rm_tailon_b_01_drifters_draw(Stage *stage);

// have the first CHAR_GARRA in play cast a shadow, but not while the signal
// (STG_TLNB_04, 0) is up (stage/dispatch.h)
void tailon_b_04_garra_shadow_set(void);

// in scenes 10 and 100, STG_TLNB_05 emits sparks at the spinners starting at
// scene_clock 3744. at 3753 mesh 4 breaks apart. tailon_b_05_spinners_move
// then moves the spinners and drifters without drawing them. reset restores
// their positions
void tailon_b_05_spinners_reset(void);
void tailon_b_05_drifters_reset(void);
void tailon_b_05_spinners_move(Stage *stage);
extern ModelNode *tailon_b_05_mesh_4_node;
// draw tailon_b_05_scene_node, while a scene plays
void tailon_b_05_scene_node_draw(Stage *stage);
extern ModelNode *tailon_b_05_scene_node;

// the water surfaces and reflectors of STG_TLNB_04, _05 and _14. tailon_b_start
// starts those of _04 and _05 from these descriptions. each function returns
// 0
extern ReflectorDesc tailon_b_04_reflector;
extern WaterSurfaceDesc tailon_b_04_water;
extern ReflectorDesc tailon_b_05_reflector;
extern WaterSurfaceDesc tailon_b_05_water;
int tailon_b_04_water_end(Stage *stage);
int tailon_b_05_water_end(Stage *stage);
int tailon_b_14_water_start(Stage *stage, const StageMessage *message);
int tailon_b_14_water_end(Stage *stage);

// STG_TLNB_98 orbiters circle the player in a separate fog. hide them during
// scenes or while ORBITERS_HIDDEN_FLAG is set
void tailon_b_98_orbiters_start(Stage *stage);
void tailon_b_98_orbiters_draw(Stage *stage);
// two of STG_TLNB_98's nodes. as saved_game.proximity_level rises, a texture of
// the first node fades out and the second node fades in. on MAP_TAILON_B_05 the
// draw runs tailon_a_proximity_raise (tailon_a.h) first
void tailon_b_98_proximity_nodes_start(Model *model);
void tailon_b_98_proximity_nodes_draw(Stage *stage);
// blend the colors in unit_sets[0..10]. level 0 uses sets 11..21 and
// PROXIMITY_LEVEL_FULL uses 22..32. skip while the player is in STG_TLNA_13
void tailon_b_proximity_lighting_apply(void);

// STG_TLNB_02's flakes, drawn in scenes 0x43 and 0x75 from scene_clock 60
void tailon_b_02_flakes_start(Stage *stage);
void tailon_b_02_flakes_draw(Stage *stage);

// the player's room selects the visible nodes. tailon_b_start takes the nodes
// without a separate start handler

// the nodes of STG_TLNB_03 and _13 for rooms 3, 4, 7 and 18
void tailon_b_room_nodes_start(Stage *stage);
void tailon_b_room_nodes_draw(Stage *stage);
#define ROOM_2_NODES 5
void tailon_b_room_2_nodes_draw(Stage *stage);
extern ModelNode *tailon_b_room_2_nodes[ROOM_2_NODES];
// take STG_TLNB_12's node. tailon_b_start takes _02's with another mesh
void tailon_b_room_3_node_start(Stage *stage);
void tailon_b_room_3_node_draw(Stage *stage);
extern ModelNode *tailon_b_room_3_node;
// draw the nodes of meshes 0 and 2 for STG_TLNB_02 and _12, and those of meshes
// 0xf and 0x10 for a message of any other id
void tailon_b_room_5_nodes_draw(Stage *stage, StageMessage *message);
extern ModelNode *tailon_b_room_5_mesh_0_node;
extern ModelNode *tailon_b_room_5_mesh_2_node;
extern ModelNode *tailon_b_room_5_mesh_f_node;
extern ModelNode *tailon_b_room_5_mesh_10_node;
// the node is drawn in room 7, and only while room 4 is ready (map/room.h)
void tailon_b_room_7_node_draw(Stage *stage);
extern ModelNode *tailon_b_room_7_node;
// the node is drawn in room 30, and on MAP_TAILON_A_01, _03, _04 and _05 in
// rooms 9 and 45 too
void tailon_b_room_30_node_draw(Stage *stage);
extern ModelNode *tailon_b_room_30_node;
void tailon_b_05_rooms_8_9_draw(Stage *stage);
extern ModelNode *tailon_b_05_rooms_8_9_node;
// STG_TLNB_14's start, and the draw of STG_TLNB_04 and _14. both nodes are
// drawn in either room
void tailon_b_14_rooms_8_9_start(Stage *stage);
void tailon_b_04_14_rooms_8_9_draw(Stage *stage);
extern ModelNode *tailon_b_04_14_mesh_f_node;
extern ModelNode *tailon_b_04_14_mesh_10_node;

#endif
