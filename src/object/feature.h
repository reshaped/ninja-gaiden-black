// each move can add features such as lights, meshes and particle swarms. a
// feature is a kind followed by three words. each phase walks the list up to
// COMMANDS_END, calling the handler for that phase and kind
//
// missing meshes or a full node pool cause a null write during node allocation.
// the timeline defers that write until drawing. a full matrix_pool also causes
// a null read when queuing the spread, dial wheel or elevator gate
//
// see object/drift.h, object/echo.h and debris/debris.h for the other handlers
#ifndef OBJECT_FEATURE_H
#define OBJECT_FEATURE_H

#define FEATURE_KINDS 57
#define FEATURE_WORDS 4 // integers per feature
// the word after FEATURES_LIST locates the list relative to section 1. without
// that section, the word is an absolute address
#define FEATURES_LIST 0x1000001
#define FEATURE_DEBRIS_CLEAR 0
#define FEATURE_DEBRIS 2

// return a pointer to the next feature
typedef int *(*FeatureHandler)(int index, int *feature);

// no feature implements begin, enter or stop
struct PhaseHandlers {
    FeatureHandler take;
    FeatureHandler release;
    FeatureHandler begin;
    FeatureHandler enter;
    FeatureHandler step;
    FeatureHandler queue;
    FeatureHandler stop;
};

// each phase starts with the object's world transform as the current matrix
void object_features_take(int index); // on creation
void object_features_begin(int index); // after take
void object_features_enter(int index); // on a move change
void object_features_step(int index);
void object_features_queue(int index);
void object_features_stop(int index); // before release
void object_features_release(int index);
void feature_handlers_fill(void); // replace missing handlers with feature_skip

int *feature_skip(int index, int *feature);
// do nothing (kind 33)
int *feature_33_take(int index, int *feature);

// kind 13 draws from a shared pool of 16 sets. each set has 32 slots, each with
// a mesh node and its own matrix. only the first set per object is used
//
// feature[1] must not exceed 32. a larger count corrupts the set's owner and
// can overwrite the next set. only mesh_sets_reset frees the lost set
void mesh_sets_reset(void);
// allocate one set and fill feature[1] slots from the mesh indices at offset
// feature[2]. skip if the pool is full
int *mesh_set_feature_take(int index, int *feature);
int *mesh_set_feature_release(int index, int *feature);
// light visible nodes in the first feature[1] slots and animate their textures
int *mesh_set_feature_step(int index, int *feature);
int *mesh_set_feature_queue(int index, int *feature);

// slot features select slot feature[1] in the object's mesh set. missing sets
// or empty slots do nothing. alpha in feature[2] uses 16.16 except for kind 16

// place the node relative to the object (kind 14) or the world origin (15). six
// floats at offset feature[2] give position and xyz angles in degrees. rotate
// about z first
int *mesh_slot_feature_place(int index, int *feature);
int *mesh_slot_feature_place_on_base(int index, int *feature);
// set alpha from feature[2] as a float (kind 16)
int *mesh_slot_feature_alpha(int index, int *feature);
// place the node at the object. fade in (kind 17) or out (18) over the first
// feature[2] steps. a faded-out node returns to full opacity after that
int *mesh_slot_feature_fade_in(int index, int *feature);
int *mesh_slot_feature_fade_out(int index, int *feature);
// kind 19 moves the first weight of morph 0 toward the float in feature[2] and
// the others toward zero over feature[3] steps. kind 20 uses node_morphs_fade,
// which fades eligible morphs toward zero over 16 steps regardless of
// feature[3]
int *mesh_slot_feature_morph_aim(int index, int *feature);
int *mesh_slot_feature_morphs_fade(int index, int *feature);
// fade in over 10 steps, then out from step 20 to step feature[2] (kind 21)
int *mesh_slot_feature_alpha_envelope(int index, int *feature);
// interpolate alpha between zero and feature[2] over feature[3] steps, rising
// for kind 28 and falling for kind 49
int *mesh_slot_feature_alpha_rise(int index, int *feature);
int *mesh_slot_feature_alpha_fall(int index, int *feature);
// start at alpha feature[2] and retain 75% each step (kind 53)
int *mesh_slot_feature_alpha_decay(int index, int *feature);
// follow part 2 and multiply the alpha pulse by part 0's fade_level (kind 47)
int *mesh_slot_feature_pulse(int index, int *feature);
// turn the node 180 degrees about y at the object's origin. scale along z from
// zero to the 16.16 value in feature[2] over feature[3] steps.
// mesh_slot_stretch_pivot sets the pivot along local z (kind 29)
int *mesh_slot_feature_stretch(int index, int *feature);
// face the camera upright at part 2. use part 0's fade_level as alpha (kind 46)
int *mesh_slot_feature_face_camera(int index, int *feature);

// the four dials of PUZZLE_HORI_DIAL sit at part 0 (kind 27). hide them during
// the puzzle. show the solution once solved or in move 1. otherwise display
// hori_dial_digits for nine frames after the puzzle, then zeros. taking the
// shared wheel again loses its previous nodes
int *dial_wheel_feature_take(int index, int *feature);
int *dial_wheel_feature_release(int index, int *feature);
int *dial_wheel_feature_step(int index, int *feature); // this does nothing
int *dial_wheel_feature_queue(int index, int *feature);
// grow one shared mesh to scale 10 over 90 steps, about one unit from the
// object toward the camera (kind 54)
int *mesh_growth_feature_step(int index, int *feature);
int *mesh_growth_feature_queue(int index, int *feature);
// on step feature[1], start 100 puffs and four shared flipbooks around the
// object (kind 55). each flipbook fades over 20 meshes, showing the first for
// one step and the rest for two steps each
int *flipbooks_feature_step(int index, int *feature);
int *flipbooks_feature_queue(int index, int *feature);

// objects share eight fading effect lights and eight flicker records.
// feature[3] gives the offset of the light record in the object's file
void object_lights_reset(void);
// on step feature[1], request a light for feature[2] steps if a fade slot is
// available (kind 6). each unpaused call dims every active fade, even on other
// objects. a failed light request ties up the slot until object_lights_reset
int *lease_fade_feature_step(int index, int *feature);
// kind 7 flickers the object's light. if all slots are busy, allocation fails.
// a step that finds the light off requests another slot and relights it.
// release turns the light off and frees only the first matching slot. any
// extras remain until object_lights_reset. kind 8 calls release every step
int *light_flicker_feature_take(int index, int *feature);
int *light_flicker_feature_step(int index, int *feature);
int *light_flicker_feature_release(int index, int *feature);

// bursts emit sparks, flashes, billboards and glare. feature[1] counts runs of
// points. feature[2] locates the runs in section 1. only one object can use the
// shared flashes, billboards and glare at a time
//
// sections 4 and 5 hold sparks and their quads. a missing section 4 causes a
// null write in bursts_feature_reset
//
// glare requests 30 fps and sets frame_steps to 2. when it ends normally,
// bursts_feature_step requests 60 fps and restores frame_steps to 1

// stop all points and clear the burst on the first step (kind 23). clearing
// glare this way leaves the display at 30 fps
int *bursts_feature_reset(int index, int *feature);
// advance active points and burst effects unless paused (kind 24)
int *bursts_feature_step(int index, int *feature);
// queue the burst (kind 24). glare needs four StateCommands. fewer free entries
// cause an overrun. exhausting either PassStates or StateCommands also leaves a
// matrix on the stack
int *bursts_feature_queue(int index, int *feature);
// on a new strike, start the point nearest the striker, add 20 steps of glare
// and flash a screen overlay (kind 25). the player must be inside the object's
// box. only points within 100 of the striker qualify and the first in each run
// is skipped
int *bursts_feature_start_at_strike(int index, int *feature);
// on the first step, start all points and add 60 steps of glare at the camera
// target (kind 26). starting them in move 10 also marks them to fade and stop
int *bursts_feature_start_all(int index, int *feature);

// feature[1] locates the Swarm in section 1

int *swarm_feature_take(int index, int *feature); // stop the swarm (kind 51)
// move the running swarm's particles unless world_paused is set (kind 51)
int *swarm_feature_step(int index, int *feature);
// queue the swarm, or stop it if the step left nothing to draw (kind 51)
int *swarm_feature_queue(int index, int *feature);
// stop the swarm every step and end its particles on the first step (kind 50)
int *swarm_feature_reset(int index, int *feature);
// start particles from emitters whose active interval includes the current move
// step (kind 52)
int *swarm_feature_emit(int index, int *feature);

// each of the following features shares one node set across all objects.
// elevator gates share a set per elevator kind. a second allocation loses the
// previous nodes

// kind 11 places 18 nodes in five rows on both sides of the object's xy plane.
// the move holds the rows still or alternates spreading and folding them every
// 90 steps. moves outside 1 through 12 leave spacing unset
int *spread_feature_take(int index, int *feature);
int *spread_feature_release(int index, int *feature);
int *spread_feature_step(int index, int *feature); // not while world_paused
int *spread_feature_queue(int index, int *feature);
// kind 31 stops the object and positions four groups of nodes. the group on
// part 2 always draws and stretches as part 2 rises. the group offset from part
// 0 stretches as part 2 falls. it draws in STG_SUIRO_02 and during scenes. the
// groups on parts 6 and 4 draw only in scenes 0x37 and 0x38 respectively
int *attachments_feature_take(int index, int *feature);
int *attachments_feature_release(int index, int *feature);
int *attachments_feature_step(int index, int *feature);
int *attachments_feature_queue(int index, int *feature);
// move 2 times the appearance of meshes at fixed world or camera positions,
// independent of the object's position (kind 30)
int *timeline_feature_take(int index, int *feature);
int *timeline_feature_release(int index, int *feature);
int *timeline_feature_queue(int index, int *feature);
// only SOBJ_ZP_ELEVATOR001_A and SOBJ_ZP_ELEVATOR001_B support gate posts and
// bars (kind 12). hold the gate still, widen it over feature[2] steps or narrow
// it until step feature[1], then reverse direction. pausing freezes the gate.
// moves outside 1 through 10, 15 and 16 leave its width unset
int *elevator_gate_feature_take(int index, int *feature);
int *elevator_gate_feature_release(int index, int *feature);
int *elevator_gate_feature_step(int index, int *feature);
int *elevator_gate_feature_queue(int index, int *feature);
// fade sounds in as the player crosses the near threshold and out past the far
// threshold (kind 48). both fades take 120 frames. the sounds start silent.
// objects using the same record at offset feature[1] also share its playback
// state
int *channel_fade_feature_step(int index, int *feature);

#endif
