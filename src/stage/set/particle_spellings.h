// sprays in cave_99.cpp and makai_scenes.cpp share emitter_particle_step
#ifndef STAGE_SET_PARTICLE_SPELLINGS_H
#define STAGE_SET_PARTICLE_SPELLINGS_H
#include "math/vector.h"

struct EffectMeshes;
struct Model;
struct ModelNode;
struct Particle;
struct Unit;

#define SPRAY_GROWTH 0.04F // added to the size each step
#define SPRAY_DRAG 0.9995F // multiplies the velocity each step
// the steps a spray fades in and out over
#define SPRAY_FADE_IN 16
#define SPRAY_FADE_OUT 20
// a particle lives SPRAY_LIFE_LEAST steps and up to SPRAY_LIFE_SPAN - 1 more
#define SPRAY_LIFE_LEAST 40
#define SPRAY_LIFE_SPAN 40
// the range of the spin about z, in radians a step, centred on 0
#define SPRAY_SPIN_SPAN DEGREES_TO_RADIANS
#define SPRAY_FAST_SPIN_SPAN (3 * DEGREES_TO_RADIANS)

// pack fade lengths in steps into emitter_fades. the low half holds the
// fade-in with its four low bits cleared. the high half holds the fade-out.
//
// @bug uninitialized: bits 16 to 19 survive particle_reset and get ORed into
// the fade-out. a 20-step fade can last up to 31 steps and a 10-step fade
// up to 15
#define FADES_PACKED(word, in, out)                                            \
    (((word) & 0xffff000f | (in)) & 0xffff0 | (out) << 16)

// local Particle layout for sprays. growth, spin_scale and alpha_velocity
// name vars[0] through vars[2] by their use in emitter_particle_step
//
// @hack type: this layout duplicates Particle without the unions
struct ParticleVectors {
    char trail[0x100];
    Vector position;
    Vector last_position;
    Vector velocity;
    Vector velocity_scale;
    Vector angles;
    Vector spin;
    Vector size;
    Vector growth; // added to size each step
    Vector spin_scale; // multiplies spin each step
    // x is the least alpha, and y the most. w multiplies velocity each step.
    // nothing reads z
    Vector alpha_velocity;
    char vars_3_4[0x20]; // Particle's vars[3] and vars[4]

    Model *model;
    Unit *effect_unit;
    Unit *unit;
    ModelNode *nodes[4];
    EffectMeshes *meshes;
    Particle *previous;
    Particle *next;
    float fall;
    float bounce;
    float alpha;
    float unk_1f4;
    unsigned int emitter_variant;
    unsigned int emitter_fades;
    unsigned int unk_200;
    unsigned int unk_204;
    unsigned int unk_208;
    unsigned int color;
    int age;
    short node_count;
    short lease;
    short life;
    short number;
    short mesh;
    short trail_count;
    short effect_period;
    short blend;
    short blend_op;
    char visible;
    char faces_camera;
    char collides;
    char tied_to_unit;
    char sizes_nodes;
    char tinted;
    char sets_states;
    char buffered;
    char holds_nodes;
    char used;
    unsigned char kind;
    char unk_231[0xf];
};

#endif
