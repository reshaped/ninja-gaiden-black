// the handlers of the STG_RAIL_ stages, STG_E3RA00 to _02 and STG_RM_RAL01
#ifndef STAGE_SET_RAIL_H
#define STAGE_SET_RAIL_H

struct Particle;
struct ParticleList;
struct Stage;
struct StageMessage;

// keys of the signals (stage/dispatch.h) that STG_RAIL_99 and STG_RAIL_13 obey.
// each comment says what holds while the signal is up

// outside scenes, no rail stage draws a glare. a rail stage's draw in a scene
// lowers the signal, and so does STG_RAIL_99's end
#define RAIL_99_GLARES_HELD_SIGNAL 6
// each draw of STG_RAIL_99 clears focus_receivers_enabled (shadow/buffer.h).
// the stage's end lowers the signal
#define RAIL_99_RECEIVERS_HELD_SIGNAL 7
// each draw of STG_RAIL_99 sets shadow_load_force (shadow/buffer.h)
#define RAIL_99_SHADOW_LOAD_SIGNAL 8
// outside scenes, the pieces that rail_13_step faded out stay hidden.
// rail_13_step raises the signal once they have faded
#define RAIL_13_FADED_SIGNAL 5

// the handlers of the STG_RAIL_ stages and STG_E3RA00 to _02. each acts for the
// stage whose id the message carries, through the functions down to
// rail_13_step. rail_end gives back every node and particle list they took
int rail_start(Stage *stage, StageMessage *message);
int rail_step(Stage *stage, StageMessage *message);
int rail_draw(Stage *stage, StageMessage *message);
int rail_end(Stage *stage, StageMessage *message);

// a glare is a streak along a beam and a flare at the beam's source. for
// STG_RAIL_99 the start also makes the bounding spheres of five meshes and of
// their parts four times as large, and the end leaves them so
int rail_glares_start(Stage *stage, StageMessage *message);
int rail_glares_draw(Stage *stage, StageMessage *message);
// STG_RAIL_12 and _13 track SOBJ_RA_TTDR number 3. show the first node when
// the object is missing or in move 5 or 7. otherwise show the second node.
// crossfade when switching from move 7 to the second node
int rail_crossfades_start(Stage *stage, StageMessage *message);
int rail_crossfades_draw(Stage *stage, StageMessage *message);
// STG_RAIL_11 mounts two nodes on the first SOBJ_RA_SHSW, and starts with the
// first shown. the unit's move 3 fades the second in and the first out, and its
// move 2 does the reverse. any other move leaves both as they are
int rail_mounts_start(Stage *stage, StageMessage *message);
int rail_mounts_step(StageMessage *message);
int rail_mounts_draw(Stage *stage, StageMessage *message);

// in scene 0x60, STG_RAIL_13 throws bursts of particles. it also fades out the
// pieces of mesh 0x2b from scene_clock 270, and those of mesh 0x2c from 300.
// the start takes two particle lists. where either was not free, the step does
// none of this
void rail_13_lists_start(Stage *stage);
void rail_13_lists_end(void);
void rail_13_step(Stage *stage);

// STG_RM_RAL01's handlers. scene 0x11 has bursts and a stream of particles.
// scene 0x3b has three moving nodes, and aims the first CHAR_HELI's glare at
// a fixed point while scene_clock is from 301 to 420
int rm_rail_01_start(Stage *stage);
int rm_rail_01_step(Stage *stage);
int rm_rail_01_draw(Stage *stage);
int rm_rail_01_end(Stage *stage);
// STG_RM_RAL01's particle lists and the step of each. a list is null when none
// was free at the start
extern ParticleList *rm_rail_01_bursts;
extern ParticleList *rm_rail_01_stream;
void rm_rail_01_particle_step(ParticleList *list, Particle *particle);
void rm_rail_01_drift_step(ParticleList *list, Particle *particle);
// what STG_RM_RAL01's four handlers above call
void rm_rail_01_bursts_emit(Stage *stage);
void rm_rail_01_stream_emit(Stage *stage);
void rm_rail_01_nodes_start(Stage *stage);
void rm_rail_01_nodes_step(void);
void rm_rail_01_nodes_draw(Stage *stage);
void rm_rail_01_nodes_end(Stage *stage);

#endif
