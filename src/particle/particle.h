// a particle: a mesh, a quad, a run of points or a trail that a list steps and
// draws until its life ends. an emitter fills a template from particle_reset,
// then puts copies of it on a list with particle_emit
#ifndef PARTICLE_PARTICLE_H
#define PARTICLE_PARTICLE_H

#include "effect/kinds.h"
#include "math/matrix.h"
#include "math/vector.h"
#include "render/draw_queue.h"
#include "render/graphics.h"

struct D3DTexture;
struct EffectRocketRecord;
struct EffectMeshes;
struct Model;
struct ModelNode;
struct Particle;
struct ParticleList;
struct Unit;

#define PARTICLES 1000 // the pool, which every list shares
#define PARTICLE_LISTS 80
#define PARTICLE_TRAIL_POINTS 16
#define PARTICLE_NODES 4
// -1 disables expiry. particle_list_step skips the age limit for any
// nonpositive life. steps that divide by life still need a nonzero value
#define PARTICLE_LIFE_UNTIL_REMOVED (-1)
// y velocity lost per step at fall = 1
#define PARTICLE_FALL_RATE 0.016333334F
// for both Daina hit and player particles, particle_step_mesh_growth pins this
// mesh at velocity_scale in the local space of pinned_part
#define EFFECT_DAINA_PINNED_MESH 67

// particle meshes shared by emitters and their step functions
#define UFO_SCATTER_MESH_A 0x1c
#define UFO_SCATTER_MESH_B 0x1d
#define UFO_SINGLE_MESH 0x1e
#define SUMAU_FLICKER_MESH 0x46
#define SUMAU_BURST_MESH 0x4c
#define BEAM_BURST_SPIN_MESH 0x8b
#define BEAM_BURST_PAIR_MESH 0x8c

// keep the current device blend when setting particle states. streak lines
// interpret the same value as BLEND_MODE_INVERT
#define PARTICLE_BLEND_KEEP BLEND_MODE_INVERT
// a blend_op that keeps the device's blend operation
#define PARTICLE_BLEND_OP_KEEP BLEND_OPS

// how a list is drawn, by the draws of particle/draw.h
enum ParticleDraw {
    // one mesh per particle. particle_list_step advances the animation
    PARTICLE_DRAW_ANIMATED,
    PARTICLE_DRAW_MESHES, // a mesh each, which only the list's step changes
    // a run of points back along each velocity. particle_lists_queue leaves
    // these lists to whoever calls particle_list_queue_points
    PARTICLE_DRAW_POINTS,
    PARTICLE_DRAW_DISTORTION, // a quad each, which bends what is behind it
    PARTICLE_DRAW_TRAILS, // a line through each trail
    PARTICLE_DRAW_STRIPS, // every trail, in one draw
    PARTICLE_DRAW_NONE,
    PARTICLE_DRAW_PLACED, // nothing, though particle_list_place runs
    // a mesh each, without nodes, all drawn by one item. particle_list_step
    // moves them on as for PARTICLE_DRAW_ANIMATED
    PARTICLE_DRAW_QUEUED
};

// rising particles shrink as their spin slows. the two fire rings
// turn in opposite directions and expand near the end of their life
#define PARTICLE_FIRE_NINPO_RISING 0
#define PARTICLE_FIRE_NINPO_RING 1

// EFFECT_STREAKS stores the pattern in Particle.mesh. the emitter sets
// velocity and lifetime. particle_step_trail handles motion and colour
#define EFFECT_STREAKS_INWARD 0
#define EFFECT_STREAKS_OUTWARD 1
#define EFFECT_STREAKS_CHARGE_RISING 2
#define EFFECT_STREAKS_SPIRAL 3
#define EFFECT_STREAKS_PARRY 4
#define EFFECT_STREAKS_INWARD_CONE 5
#define EFFECT_STREAKS_HIT 6
#define EFFECT_STREAKS_BLUE_BURST 7
#define EFFECT_STREAKS_RED_BURST 8
#define EFFECT_STREAKS_YELLOW_BURST 9
#define EFFECT_STREAKS_LONG_RED_BURST 10
#define EFFECT_STREAKS_KAEN_BALL 11
#define EFFECT_STREAKS_CHARGE_FULL 12
#define EFFECT_STREAKS_SMALL_PARRY 13
#define EFFECT_STREAKS_COLOUR_SPRAY 14
#define EFFECT_STREAKS_ROD_HIT 15

// what becomes of a particle whose mesh passes the last of its meshes
enum ParticleMeshesEnd {
    PARTICLE_MESHES_REMOVE, // it leaves its list
    PARTICLE_MESHES_HOLD, // it keeps the last
    PARTICLE_MESHES_LOOP // it goes back to the first
};

// callback after particle_list_step moves and ages a particle. the callback can
// remove it from the list
typedef void ParticleStep(ParticleList *list, Particle *particle);

// a particle of the pool, or an emitter's template. a member whose name ends in
// _floats holds the vectors it shares a union with, as rows of floats
struct Particle {
    union {
        // previous positions, newest first
        Vector trail[PARTICLE_TRAIL_POINTS];
        float trail_floats[PARTICLE_TRAIL_POINTS][4];
        // node transforms in particle space
        Matrix node_matrices[PARTICLE_NODES];
    };
    union {
        struct {
            Vector position;
            // position before the last move on an even frame. most collision
            // probes run on odd frames from here to position
            Vector last_position;
            Vector velocity; // added to position at each step
        };
        float motion_floats[3][4];
    };
    // per-axis velocity multiplier for drag. other uses include a local
    // attachment point, an orbit centre and the starting position
    union {
        Vector velocity_scale;
        float velocity_scale_floats[4];
    };
    union {
        struct {
            Vector angles; // about x, y and z, in radians
            Vector spin; // added to angles at each step
        };
        float turn_floats[2][4];
    };
    // the scale of the mesh or the quad. some steps keep a base size in w
    union {
        Vector size;
        float size_floats[4];
    };
    // each kind's emitter and step lay these out their own way
    union {
        Vector vars[5];
        float vars_floats[5][4];
    };
    Model *model; // what it is drawn from
    // where not null, the effect of the particle's kind starts on this unit
    // every effect_period steps
    Unit *effect_unit;
    Unit *unit; // the unit it belongs to, or null
    union {
        // the first node_count are its own nodes, on model's list of nodes
        // while holds_nodes is set
        ModelNode *nodes[PARTICLE_NODES];
        // @hack type: particle_step uses the member node as an alias for
        // nodes[0] instead of indexing nodes directly
        ModelNode *node;
    };
    EffectMeshes *meshes; // the run its mesh moves on through, or null
    Particle *previous; // on its list, or null
    Particle *next; // on its list, or null
    // each step subtracts fall * PARTICLE_FALL_RATE from velocity.y
    float fall;
    // fraction of speed retained on impact. zero disables bouncing
    float bounce;
    // how opaque its mesh or its quad is, 0 to 1. most steps set it. points and
    // lines read neither it nor color's alpha byte, and fade by themselves. but
    // the lines of EFFECT_STREAKS take color whole
    float alpha;
    // the unions from here to scatter_unit_kind hold something different for
    // each kind or step. each comment names the ones it is for
    union {
        // particle_reset clears the union through it. nothing reads what some
        // emitters store in it
        float unk_1f4;
        // the part of unit that the particle is held to at velocity_scale, for
        // particle_step_pinned, EFFECT_SPARK, EFFECT_DAINA_HIT and
        // EFFECT_DAINA_PLAYER
        float pinned_part;
        // the alpha that EFFECT_S_DOK_AURA and particle_step_fade_from_peak
        // fall from
        float peak_alpha;
        // EFFECT_S_DOK_AURA with life below 0: its swing, in radians a step
        float swing_rate;
        // particle_list_queue_distortion: the scale of the quad's wobble
        float wobble_factor;
        // maximum travel for streaks, or the radius of a spiral
        float reach;
        // particle_step_orbit_lit: its place on the circle, in radians
        float orbit_angle;
        // EFFECT_MARUB at EFFECT_MARUB_HELD: 1 or more to keep the size and
        // the angles its emitter gave it. below 1, it stretches and turns
        float unstretched;
        // particle_step_bounce_decal: the bounces left
        unsigned int bounces;
    };
    union {
        struct {
            union {
                // EFFECT_ARMY and EFFECT_HELI: a variant in particle_step. no
                // emitter sets it
                unsigned int step_variant;
                // cave_tremor_step sets it. nothing reads it
                Model *source_model;
                // particle_step_wave: a PARTICLE_WAVE_ value
                unsigned int wave_way;
                // EFFECT_MSQUARE at mesh 7: 1 to take its alpha from a pulse.
                // by a shipped bug, it draws opaque until the last steps of its
                // life
                unsigned int pulses;
                // rm_rail_01_particle_step: a BurstStep of
                // stage/set/rm_rail.cpp
                unsigned int burst_step;
                // debris_trail_particle_step: the piece that emitted it
                unsigned int piece_number;
            };
            union {
                // EFFECT_HYOGA and EFFECT_SPARK: set to 0. nothing reads it
                unsigned int unk_1fc;
                // set after the tracer first steps with its item in
                // TRACER_BURST_MOVE
                unsigned int burst_move_seen;
            };
            union {
                unsigned int unk_200;
                // EFFECT_HYOGA and EFFECT_SPARK: the first of the four meshes
                // they show at random
                unsigned int flicker_mesh;
            };
            // the emitters of particle/emit_7f.cpp set it. nothing reads it
            unsigned int shape_class;
        };
        // particle_slot_step: a PARTICLE_SLOT_, and each later phase's mesh
        struct {
            unsigned int phase;
            unsigned int first_mesh;
            unsigned int second_mesh;
            unsigned int last_mesh;
        };
        // particle_step_follow_part and EFFECT_REVIVE
        struct {
            int part; // part index, or -1 to stop following
            // fade durations in steps for particle_step_follow_part
            unsigned int follow_fade_in;
            unsigned int follow_fade_out;
        };
        // EFFECT_80_FLAKES, EFFECT_DEFEAT_MESH_RUNS and EFFECT_DEFEAT_FLAKES
        struct {
            // mesh_run selects a sequence from 0 to 4. outside STG_CAVE_02, run
            // 0 loops and runs 1 to 4 remove the particle on completion. in
            // STG_CAVE_02 each run uses one mesh. values above 4 retain the
            // current mesh
            unsigned int mesh_run;
            // EFFECT_DEFEAT_MESH_RUNS: the part of unit it leaves. while
            // stays_on_part is set, it is held there at velocity_scale
            unsigned int from_part;
            unsigned int stays_on_part;
            unsigned int mesh_steps; // the steps a mesh lasts, 1 or more
        };
        // PARTICLE_FIRE_NINPO_RING
        struct {
            // its place in bits 0 to 3, and its ring's number from bit 4 up
            unsigned int ring_place;
            unsigned int ring_mesh; // the first of four shown at random
            unsigned int ring_shine; // its alpha, 0 to 255
        };
        // EFFECT_BLAST_00: the steps it fades in over at the start of the life,
        // and out over at the end
        struct {
            unsigned int polar_fade_in;
            unsigned int polar_fade_out;
        };
        // particle_step_grow_phased
        struct {
            // the emitting unit's EFFECT_HELI or EFFECT_ARMY record
            EffectRocketRecord *source;
            // age at which the particle switches to source->grown_mesh
            unsigned int source_mesh_age;
            unsigned int fast_growth_age; // the age it grows faster from
        };
        // a spray's particle, as particle/spray.h says
        struct {
            unsigned int spray_life;
            unsigned int spray_period;
            unsigned int spray_count;
            unsigned int spray_spread;
        };
        // the four above, as spray_level_set copies them
        float spray_words[4];
        // emitter_particle_step: an EmitterBlock's variant, and the steps to
        // fade in and out over. an emitter stores both counts in one word
        struct {
            unsigned int emitter_variant;
            union {
                unsigned int emitter_fades;
                struct {
                    unsigned int emitter_fade_in : 16;
                    unsigned int emitter_fade_out : 16;
                };
            };
        };
        // rm_rail_01_drift_step
        struct {
            unsigned int drift_steps; // the steps its drift has left
            unsigned int never_drifts;
        };
        // rail_13_particle_step: at mesh 0x6a, the particle takes twice its
        // alpha while *flash is set and ignores_flash is 0
        struct {
            unsigned int ignores_flash;
            const unsigned char *flash;
        };
        // tower_06_spawn_particle_step
        struct {
            unsigned int fall_age; // the age it starts to fall at
            unsigned int rise_age; // the age a falling one rises from
            unsigned int is_puff;
        };
        // EFFECT_BULLET_BURST, whose emitter scatters some and throws others
        struct {
            unsigned int scattered_mesh;
            unsigned int thrown_mesh;
            // for EFFECT_BULLET_HIT too, the kind of the effect's unit. an
            // ITEM_BULLT_02 halves the alpha
            unsigned int scatter_unit_kind;
        };
    };
    union {
        // effect_tracer_emit sets it. nothing reads it
        unsigned int start_corner;
        // 0 for a spray's first particle, 2 and up for the copies it starts
        unsigned int spray_number;
    };
    // a D3DCOLOR. its alpha byte is not the field alpha: many steps that fade
    // set alpha from this byte
    union {
        unsigned int color;
        struct {
            unsigned char blue;
            unsigned char green;
            unsigned char red;
            unsigned char alpha;
        } color_bytes;
    };
    union {
        unsigned int age; // in steps
        int signed_age;
    };
    // how many of nodes it holds. for EFFECT_MARUB, an EFFECT_MARUB_ mode
    short node_count;
    // light index from effect_light_take, or -1 for none.
    // particle_step_orbit_lit positions the light at the unit
    short lease;
    short life; // in steps. at 0 or less, it lives until it is removed
    short number; // its place on the list when it was added, from 0
    short mesh; // its number in model
    // the places of trail in use, or the points drawn back along velocity.
    // EFFECT_UFO, EFFECT_SWAT, EFFECT_TANK and EFFECT_TRUCK_SHOT read it as a
    // variant in particle_step
    unsigned short trail_count;
    unsigned short effect_period; // in steps. it must not be 0
    // for a particle with sets_states, a BlendModeIndex or PARTICLE_BLEND_KEEP.
    // for the lines of EFFECT_STREAKS, a BlendModeIndex: they draw
    // PARTICLE_BLEND_KEEP as BLEND_MODE_INVERT
    unsigned short blend;
    unsigned short blend_op; // a BlendOpIndex or PARTICLE_BLEND_OP_KEEP
    char visible; // 1 to be drawn
    // face the camera before applying angles. particle_list_queue_meshes also
    // faces the camera when all angles are zero
    char faces_camera;
    // set to 1 so particle_step_decal_at_hit and particle_step_bounce_decal
    // test the particle's path for collisions
    char collides;
    // nonzero to hide its mesh while unit is hidden, and for
    // particle_lists_remove_unit to remove it with unit
    char tied_to_unit;
    // nonzero draws each node's mesh scaled by size. zero draws the particle
    // mesh using each node's states
    char sizes_nodes;
    char tinted; // nonzero for sets_states to tint it by color
    // 1 to draw its mesh between particle_draw_states_set and
    // particle_draw_states_restore. on a PARTICLE_DRAW_QUEUED list, 1 draws it
    // with the states of the model's node for the mesh instead
    char sets_states;
    // nonzero for particle_list_queue_meshes to draw it in DRAW_GROUP_BUFFER
    // too, except during the spin of screen/spin.h
    char buffered;
    char holds_nodes; // nonzero where removing it must remove its nodes
    char used; // 1 while it is on a list
    unsigned char kind; // the kind of effect it is part of
    // nonzero to fade its mesh out near the camera, by particle_fade_level
    char fades_near;
    union {
        unsigned char variant; // what an emitter tells the steps, by kind
        char signed_variant;
    };
};

// one of particle_lists
struct ParticleList {
    Particle *first; // null while it is empty
    Particle *last; // null while it is empty
    ParticleStep *step; // or null
    D3DTexture *texture; // for the points and the distortion draws
    Model *model; // for its emitters to give their particles
    float wind; // the share of the wind its particles move with
    // sort key within bucket for PARTICLE_DRAW_QUEUED. initial depth is 5.0
    DrawKey key;
    // mesh sequence for emitters and some updates, or null
    EffectMeshes *meshes;
    short last_index; // particle count minus one, -1 if empty
    // highest allowed last_index. particle_list_take sets 0x80, allowing 129
    // particles
    short last_index_limit;
    // last kind emitted. the point draw uses it to size the entire list
    unsigned short last_kind;
    short draw; // a ParticleDraw
    // a ParticleMeshesEnd. particle_list_take leaves PARTICLE_MESHES_HOLD
    unsigned char meshes_end;
    char used; // 1 while it is taken
    // a DrawBucket. particle_list_take leaves DRAW_FAR_FIRST
    unsigned char bucket;
    unsigned char key_is_order; // nonzero where key is an order, not a depth
};

extern Particle particles[PARTICLES]; // one whose used is 0 is free

// reset the template to opaque white, unit size and zero motion. enable
// visibility, unit binding and near-camera fading. clear the unit, nodes and
// light. trail_count starts at 1 and variant at 0xff. life starts at zero,
// which disables expiry but is unsafe for updates that divide by life.
//
// model, meshes, kind, fall, trail, vars and the fields from step_variant
// through spray_number retain their contents. always initialise kind and fall
// on a stack template, plus any other fields the list's update and draw
// functions read.
//
// resetting a live particle leaves it linked to its list and its nodes linked
// to their model
void particle_reset(Particle *particle);
// append a copy at age zero and return 1. the copy takes ownership of the
// template nodes. add a random level or upward velocity between 0.4 and 1.4
// times the original speed, scaled on each axis by spread
//
// for a null list, full list or empty pool, remove the template nodes from the
// model, clear them and return 0
int particle_emit(ParticleList *list, Particle *particle, const float *spread);

#endif
