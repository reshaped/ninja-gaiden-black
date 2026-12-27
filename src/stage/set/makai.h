// STG_MAKAI_01, _11, _21 and _22, and their scenes' particles and meshes
#ifndef STAGE_SET_MAKAI_H
#define STAGE_SET_MAKAI_H

struct Particle;
struct ParticleList;
struct Stage;
struct StageMessage;
struct Unit;

// STG_MAKAI_01 plays a sound every 120 unpaused steps. the start allocates
// nodes and the end releases them. allocation failures leave null pointers
// that both draw and end dereference.
//
// in scenes 0x5f and 0x69, show one node at the origin and three glows on
// part 8 of the first CHAR_MARUB through scene_clock 900. every draw at clock
// 0 takes a light. only the last light follows the glows. without CHAR_MARUB
// the glows stay at the origin and the light stays in place
int makai_01_start(Stage *stage);
int makai_01_step(Stage *stage, StageMessage *message);
int makai_01_draw(Stage *stage, StageMessage *message);
int makai_01_end(Stage *stage);

// STG_MAKAI_11 installs receiver rules for meshes 0x17 and 0x18, sets
// SHADOW_MODE_IDLE and clears makai_11_marub. while the player is here, z
// displacement tilts the map up to 60 degrees in either direction. the stage
// plays a sound every 120 unpaused steps and ends any running shadow.
//
// on exit clear the rules and release the nodes on makai_11_marub's model
int makai_11_start(Stage *stage);
int makai_11_step(Stage *stage, StageMessage *message);
int makai_11_draw(Stage *stage, StageMessage *message);
int makai_11_end(Stage *stage);
// signal 0 draws a row from CHAR_MARUB to the player and nodes at the player's
// feet. step 1 finds CHAR_MARUB and allocates nodes. step 174 spins the screen.
//
// a two-step frame can skip either trigger. a pause repeats the trigger on
// every draw. pausing at step 1 eventually exhausts the slots and hangs
// node_slot_take
void makai_11_marub_draw(void);
// first CHAR_MARUB supplying model nodes for the draw, or null
extern Unit *makai_11_marub;

// STG_MAKAI_21 and _22 allocate particle lists at start and free them at end.
// each step runs the scene emitters. about one unpaused step in eight also
// starts a drop. _21 calls rocks_step.
//
// both set the screen shade. _22 skips this through scene_clock 120 in
// scene 0x2e. it also draws a strip from the first CHAR_REI to a map point,
// shakes the camera and pad outside scenes and starts in SHADOW_MODE_IDLE
int makai_21_start(Stage *stage, StageMessage *message);
int makai_21_step(Stage *stage, StageMessage *message);
int makai_21_draw(Stage *stage);
int makai_21_end(Stage *stage, StageMessage *message);
int makai_22_start(Stage *stage, StageMessage *message);
int makai_22_step(Stage *stage, StageMessage *message);
int makai_22_draw(Stage *stage, StageMessage *message);
int makai_22_end(Stage *stage, StageMessage *message);

// STG_MAKAI_21, _22 and scene 0x5d use stage meshes for drops. the large drops
// in scene 0x5d are four times the size and turn at a quarter speed
#define DROP_FIRST_MESH 8
#define DROP_MESHES 4
// particle_list_queue_meshes lights nodes of this kind
#define DROP_KIND 0x80
#define DROP_FALL 0.4F // a drop's Particle.fall, negated where it rises
#define DROP_SIZE 0.125F // a drop's least scale. its most is twice this
// the range of a drop's spin, in radians a step, centred on 0
#define DROP_SPIN (9 * DEGREES_TO_RADIANS)
#define DROP_SPEED_MOST 0.3F // a drop's top speed, up or down

#define SPRAY_MESH 0x24 // of the splashes that drops make, too
#define FALLING_SPRAY_MESH 0x25

// particle lists for scene emitters. null for an inactive stage or a failed
// allocation
extern ParticleList *makai_21_scene_2c_sprays;
extern ParticleList *makai_22_scene_2d_sprays;
extern ParticleList *makai_22_scene_5d_drops;
extern ParticleList *makai_22_scene_3a_ring;
// each emits its particles by scene_clock, in the scene its name gives. it does
// nothing in any other scene, or while the world is paused
void makai_21_scene_2c_sprays_emit(Stage *stage);
void makai_22_scene_2d_sprays_emit(Stage *stage);
void makai_22_scene_5d_drops_emit(Stage *stage);
void makai_22_scene_3a_ring_emit(Stage *stage);
// the ParticleSteps of makai_22_scene_5d_drops and makai_22_scene_3a_ring
void makai_22_scene_5d_drop_step(ParticleList *list, Particle *particle);
void makai_22_scene_3a_particle_step(ParticleList *list, Particle *particle);
// scene 0x2e's twelve meshes, which fall by scene_clock, and a puff of dust
// before the fall. the step and the draw do nothing in any other scene. if the
// start finds no node free, the draw writes through null
void makai_22_scene_2e_start(Stage *stage);
void makai_22_scene_2e_step(Stage *stage);
void makai_22_scene_2e_draw(Stage *stage);
void makai_22_scene_2e_end(Stage *stage);

#endif
