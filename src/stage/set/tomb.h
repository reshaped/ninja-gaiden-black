// shared tomb stage handlers and effects
#ifndef STAGE_SET_TOMB_H
#define STAGE_SET_TOMB_H
#include <d3d8types.h>

#include "math/vector.h"

struct Model;
struct ModelNode;
struct PassStates;
struct ShadowProjector;
struct Stage;
struct StageMessage;
struct Unit;

// a spore of a falling or a rising cluster, or one of STG_TOMB_12's sparks
struct Spore {
    Vector position;
    Vector velocity; // per frame
    float size;
    unsigned short life; // what frames_left started from. nothing reads it
    unsigned short frames_left;
    unsigned char mesh; // of the stage's model
    // the index of mesh among the meshes that a spark, or a spore that faces
    // the camera, takes in turn
    unsigned char mesh_index;
    // set at the first frame that starts with frames_left 0. a falling spore is
    // drawn only after that frame
    short warmed;
    unsigned short turn_x; // angles (math/angle.h)
    unsigned short turn_y;
    short turn_x_speed; // per frame
    short turn_y_speed;
    char pad_34[0xc];
};

// five clusters of seven. STG_TOMB_12's 30 sparks are the first 30
#define TOMB_SPORES 35
#ifdef NGB_ARM64
// room for the six that a mission's last clusters start past the 35. the xbox
// has tomb_gl_event_flares there, which the glow sets later, and
// tomb_wisp_trail_nodes, which no stage uses beside the spores
#define TOMB_SPORES_STARTED (TOMB_SPORES + 6)
#else
#define TOMB_SPORES_STARTED TOMB_SPORES
#endif
extern Spore tomb_spores[TOMB_SPORES_STARTED];

// a small thing that drifts in the tomb stages
struct Wisp {
    Vector position;
    Vector velocity; // per frame
    float size; // the scale of its node across x and y
    float trail_size; // the same for its trail node, where it has one
    float alpha;
    union {
        // a falling or scattered wisp counts frames here, and rolls by them
        unsigned char frames;
        // the least frames_left that a drifting wisp's start can give it
        unsigned char least_frames_left;
    };
    unsigned char frames_left;
};

// the frames_left of a falling or scattered wisp that isn't moved or drawn
#define WISP_RESTING 0xff
// the angle a falling wisp rolls by each frame
#define WISP_ROLL_STEP 0x100

#define TOMB_WISPS 200
#define TOMB_SLOW_WISPS 30
#define TOMB_LARGE_WISPS 30
// drifting wisps use a node and trail. slow and large wisps each use one node.
// falling and scattered wisps share tomb_wisps and draw with a single node from
// any of the three pools
extern Wisp tomb_wisps[TOMB_WISPS];
extern Wisp tomb_slow_wisps[TOMB_SLOW_WISPS];
extern ModelNode *tomb_wisp_nodes[TOMB_WISPS];
extern ModelNode *tomb_wisp_trail_nodes[TOMB_WISPS];
extern ModelNode *tomb_slow_wisp_nodes[TOMB_SLOW_WISPS];
extern ModelNode *tomb_large_wisp_nodes[TOMB_LARGE_WISPS];
// the meshes that tomb_wisp_nodes, tomb_wisp_trail_nodes and
// tomb_slow_wisp_nodes take in STG_RM_TMB02
#define RM_TOMB_02_WISP_MESH 0x11
#define RM_TOMB_02_TRAIL_MESH 0x12
#define RM_TOMB_02_SLOW_MESH 0x13

// where STG_RM_TMB01's wisps fall from. w turns each about y, in degrees
extern Vector rm_tomb_01_wisp_places[2];
#ifdef NGB_ARM64
// the same for STG_RM_TMB02, where tomb_wisps_draw also places four nodes
extern Vector rm_tomb_02_wisp_places[2];
#endif
// those wisps are two sets, the second straight after the first
#define RM_TOMB_01_FIRST_WISPS 40
#define RM_TOMB_01_SECOND_WISPS 150
// the first STRAIGHT_WISPS in each set fall at the same speed without x
// drift. the falling wisps in STG_RM_TMB02 follow the same rule
#define STRAIGHT_WISPS 10
// spawn spread per axis, fall speed for straight wisps and x velocity spread
// for the rest
#define FALLING_WISP_PLACE_SPREAD 0.1F
#define FALLING_WISP_STRAIGHT_FALL 0.15F
#define FALLING_WISP_SIDE_SPREAD 0.02F
// two nodes per wisp origin. STG_RM_TMB01 uses the first four slots.
// STG_RM_TMB02 uses all eight, drawing the last four at the map origin
#define RM_TOMB_01_PLACE_NODES 8
extern ModelNode *rm_tomb_01_place_nodes[RM_TOMB_01_PLACE_NODES];
#define RM_TOMB_02_PLACE_NODES 4
extern ModelNode *rm_tomb_02_place_nodes[RM_TOMB_02_PLACE_NODES];
extern ModelNode *tomb_wisps_mesh_45_node;
extern ModelNode *tomb_wisps_mesh_46_node;

// dispatch tomb stages by message ID. tomb_end releases nodes and clears
// receiver rules. tomb_reset ignores the ID, closes the STG_TOMB_12 doors,
// restores both shadow floors and marks every node slot free
int tomb_reset(StageMessage *message);
int tomb_start(Stage *stage, StageMessage *message);
int tomb_step(Stage *stage, StageMessage *message);
int tomb_draw(Stage *stage, StageMessage *message);
int tomb_end(Stage *stage, StageMessage *message);

// STG_TOMB_02 and _05 share spores. STG_TOMB_05 signal 1 makes them fall and
// signal 2 makes them rise. advance once per unpaused draw.
//
// falling clusters start at scene_clock 0 or in MODE_MISSION_PLAY. mission play
// writes six spores past tomb_spores. rising clusters start at signal step 1.
// pausing on that step restarts them every frame
void tomb_spores_start(Model *model);
void tomb_spores_falling_draw(Stage *stage);
// SCENE_TOMB_KASEK suppresses the shadow and enables double-sided drawing
// for CHAR_KASEK and CHAR_KAS_F on the first step
void tomb_spores_rising_draw(Stage *stage);

// the player's room selects which of five nodes to draw in STG_TOMB_02 and
// _05. MAP_TOMB_02 hides all five
void tomb_room_nodes_start(Stage *stage);
void tomb_room_nodes_draw(Stage *stage);

// disable depth testing for the node and return the new head of its state list.
// a full pool leaves depth testing enabled. one free command slot causes an
// overrun of state_commands
PassStates *tomb_depth_test_off_queue(PassStates *list);

// give each SOBJ_GL_EVENT the light rule (lighting/node_light.h) of STG_TOMB_02
// where stage_id is that, and of STG_TOMB_05 otherwise
void tomb_gl_event_rules_set(unsigned short stage_id);
// SOBJ_GL_EVENT number 0 switches the glow for all objects of that kind.
// the light flickers as tomb_gl_event_glow_steps ramps it up to full strength
void tomb_gl_event_glow_step(Stage *stage);
// 1 until the stage's pieces are shown or hidden to match the glow
extern int tomb_gl_event_glow_changed;
extern int tomb_gl_event_glow_on;
extern int tomb_gl_event_glow_steps;
// counts down each step from tomb_gl_event_flicker_length
extern int tomb_gl_event_flicker_left;
extern int tomb_gl_event_flicker_length;

// shadow projectors and callbacks (shadow/projector.h)
//
// in STG_TOMB_02 and _05, CHAR_KASEK and CHAR_KAS_F cast tomb_kasek_shadow
// with up to five SOBJ_TM_KHORM in move 1. if CHAR_KAS_F is missing, the
// shadow uses whatever unit occupies its previous slot, or the player if
// there was no previous match
extern ShadowProjector tomb_kasek_shadow;
int tomb_kasek_shadow_want(void *argument);
int tomb_kasek_shadow_list(void *argument);
int tomb_kasek_shadow_draw(void *argument);
// SOBJ_TM_BALL objects cast tomb_12_shadow. ten or more with models overflow
// the caster list. caster_unit_filter remains tomb_unit_is_tm_michi from
// tomb_12_shadow_list until tomb_12_shadow_end
extern ShadowProjector tomb_12_shadow;
int tomb_12_shadow_want(void *argument);
int tomb_12_shadow_list(void *argument);
int tomb_12_shadow_draw(void *argument);
void tomb_12_shadow_end(void *argument);
int tomb_unit_is_tm_michi(Unit *unit);
// tomb_hyudo_shadow is cast by CHAR_HYUDO, CHAR_HYU_L and CHAR_HYU_R.
// STG_TOMB_12 steps it in place of tomb_12_shadow while the player is in
// room 7
extern ShadowProjector tomb_hyudo_shadow;
int tomb_hyudo_shadow_want(void *argument);
int tomb_hyudo_shadow_list(void *argument);
int tomb_hyudo_shadow_draw(void *argument);

// the shards that the tip of tomb_01_tm_stone, its first point, throws up from
// the ground in its move 8. the start takes their nodes. the step throws, moves
// and draws them. it reads tomb_01_tm_stone, which must not be null
void tomb_01_shards_start(Model *model);
void tomb_01_shards_step(Stage *stage);
// return the first ITEM_TM_STONE in play, or null
Unit *tomb_tm_stone_find(void);
extern Unit *tomb_01_tm_stone; // as each tomb_step finds it, or null
extern Vector tomb_01_tip_previous; // the stone's tip a step before
// shake the camera in waves (camera/rig.h) from the ITEM_TM_STONE while the
// signal (STG_TOMB_01, 7) is up. the waves stop at the first step of
// (STG_TOMB_01, 8)
void tomb_01_camera_waves_step(void);
// have each ITEM_TM_TOGEA to ITEM_TM_TOGEJ emit particles onto
// fade_drag_particles at the first two steps of its move 1
void tomb_01_areas_emit(void);

// the reflectors and the water surfaces (effect/water.h) of STG_TOMB_11 and
// _14. each returns 0
int tomb_11_water_start(Stage *stage, const StageMessage *message);
int tomb_11_water_end(Stage *stage);
int tomb_14_water_start(Stage *stage, const StageMessage *message);
int tomb_14_water_end(Stage *stage);
// position STG_TOMB_11 pieces for meshes 0xb and 0xc only on MAP_TOMB_02 with
// room 15 ready and saved_game.event_flags[0x3c] clear
void tomb_11_meshes_b_c_place(Stage *stage);

// STG_TOMB_12's two doors. the signal (STG_TOMB_12, 3) swings the first open,
// and (STG_TOMB_12, 5) shows it already open. (STG_TOMB_12, 4) and
// (STG_TOMB_12, 6) do the same for the second. an opened door stays open until
// tomb_reset
void tomb_12_doors_draw(Stage *stage);
extern ModelNode *tomb_12_door_first_node;
extern ModelNode *tomb_12_door_second_node;
extern D3DVECTOR tomb_12_door_first_offset; // how far the door has slid
extern D3DVECTOR tomb_12_door_second_offset;
extern float tomb_12_door_first_swing; // its turn about x, in radians
extern float tomb_12_door_second_swing;
extern int tomb_12_door_first_opened;
extern int tomb_12_door_second_opened;

// the scene where tomb_tm_brdge_parts_start throws the SOBJ_TM_BRDGE's parts
#define TOMB_BRDGE_SCENE 0x35
// the SOBJ_TM_BRDGE's change of move that bursts sparks and throws parts
#define TOMB_BRDGE_MOVE_FROM 1
#define TOMB_BRDGE_MOVE_TO 2
// STG_TOMB_12 sparks burst when the first SOBJ_TM_BRDGE changes from
// TOMB_BRDGE_MOVE_FROM to TOMB_BRDGE_MOVE_TO. TOMB_BRDGE_SCENE also triggers a
// burst after 510 unpaused frames with the bridge present. pausing on a trigger
// repeats it every frame.
//
// move 3 shows an extra node. a missing bridge causes a read past units
void tomb_12_sparks_start(Model *model);
void tomb_12_sparks_draw(Stage *stage);

// update the shadow floor in STG_TOMB_12. outside move 1 of SOBJ_TM_MICHI,
// changes in ground below the player trigger fades to 0.95 over ground and
// 0.96 without it. move 1 holds levels above TOMB_12_SHADOW_FLOOR_RESET by
// restarting the fade every step. each fade updates focus_pixel_floor.
//
// set stencil_ref and z_write on the object's materials even when paused.
// only unpaused steps outside move 1 set caster_pixel_level to 0.96
void tomb_12_shadow_floor_step(void);
extern float tomb_12_shadow_floor;
#define TOMB_12_SHADOW_FLOOR_RESET 0.9F
// 1 while the floor fades to 0.95, and 0 while it fades to 0.96
extern unsigned char tomb_12_shadow_floor_to_ground;
// the steps the floor's fade has left
extern unsigned char tomb_12_shadow_floor_steps;
// PROBE_STAGE (collision/probe.h) when the last test found ground below the
// player, and 0 when it found none
extern unsigned char tomb_player_had_ground;
// have each ITEM_TM_TOGEK emit particles onto fade_drag_particles at the first
// two steps of its move 1
void tomb_12_areas_emit(void);
// throw the parts of the SOBJ_TM_BRDGE (object/part.h) as it goes from
// TOMB_BRDGE_MOVE_FROM to TOMB_BRDGE_MOVE_TO in TOMB_BRDGE_SCENE
void tomb_tm_brdge_parts_start(void);

// fade out STG_TOMB_13's SOBJ_TM_HITUG, SOBJ_TM_HANAM, ITEM_GOD2 and
// ITEM_TL_K_RUI units in room 13 as fog_thin_level (stage/piece/fog_thin.h)
// rises to 1. they vanish while the stage's first piece of mesh 0 is hidden or
// has no node. without such a piece, or while its node has no states, they are
// left alone.
//
// while the player is in room 22 or 23, it also has the screen cleared to the
// fog's colour (fog_clear_wanted, lighting/fog.h)
void tomb_13_units_fade(Stage *stage);
// apply STG_TOMB_14's fog to the device
void tomb_14_fog_apply(void);

// the wisps of STG_RM_TMB01, STG_RM_TMB02 and STG_TOMB_14. the message's id
// selects the stage, and any other id selects STG_RM_TMB01. each draw moves the
// wisps a frame, unless the world is paused. outside scenes only STG_TOMB_14's
// are drawn, by tomb_wisps_second_draw, in chapter 7 while the player is in
// room 0x10.
//
// at scene_clock 0xef STG_RM_TMB02's draw gives back every node of the model.
// STG_TOMB_14's does so at the first draw after scene 0x28, and then takes only
// the nodes of tomb_wisps_second_draw again. a later scene there must end by
// TOMB_14_SCATTER_END. past that clock the draw uses nodes it gave back
void tomb_wisps_start(Model *model, StageMessage *message);
void tomb_wisps_draw(Stage *stage, StageMessage *message);
// emit a particle onto fade_drag_particles at each CHAR_RAT once in every six
// steps of scene_clock. the rats take turns by their index in units. nothing is
// emitted while the world is paused
void tomb_rats_emit(void);

// the draws below are parts of tomb_wisps_draw

void rm_tomb_01_wisps_draw(Stage *stage);
// STG_RM_TMB02's falling wisps, the first 150. the start leaves them at rest,
// and the draw sets half of them going at scene_clock 50 and half at 70
void rm_tomb_02_wisps_start(void);
void rm_tomb_02_wisps_draw(Stage *stage);
#define RM_TOMB_02_FALL_LAST 0x69 // the last scene_clock the wisps fall at
// STG_TOMB_14's wisps in a scene, all 200 of tomb_wisps in three groups.
// tomb_wisps_draw scatters them at rest at scene_clock 0xf1. the groups start
// to move and show from 0x2da, 0x312 and 0x337. the draw runs from the scene's
// start through TOMB_14_SCATTER_END. before 0xf1 it moves and draws the wisps
// as they were left
void tomb_wisps_scatter(void);
void tomb_wisps_scattered_draw(Stage *stage);
#define TOMB_14_SCATTER_END 0x384
// the drifting wisps. the drift draw starts every wisp, slow wisp and large
// wisp near a first point, at the scene_clock after RM_TOMB_02_FALL_LAST. a
// wisp or a slow wisp whose frames_left runs out starts again. the drift draw
// starts it near the first point, and the second draw near a second point. the
// second draw also draws the nodes of meshes 0x45 and 0x46
void tomb_wisps_drift_draw(Stage *stage);
void tomb_wisps_second_draw(Stage *stage);
// start one wisp or one slow wisp near the drift draw's first point
void wisp_start(Wisp *wisp);
void slow_wisp_start(Wisp *wisp);

#endif
