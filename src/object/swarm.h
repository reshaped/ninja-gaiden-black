// the records of an object's swarms. object/swarm.cpp moves and draws them
#ifndef OBJECT_SWARM_H
#define OBJECT_SWARM_H

// what starts a swarm's particles on steps start to end of the move, both
// counted. a value with a _base and a _range is picked at random, from the base
// up to the base plus the range
struct SwarmEmitter {
    unsigned int start;
    unsigned int end;
    float count_base; // of the particles it starts each step
    float count_range;
    // the rest are in the object's space
    float position_base[3];
    float position_range[3];
    float velocity_base[3];
    float velocity_range[3];
    float acceleration_base[3];
    float acceleration_range[3];
};

// what swarm particles are made from. _base and _range are as an emitter's
struct SwarmKind {
    unsigned int life; // minimum lifetime. actual steps can approach twice this
    unsigned int fade_in; // the steps it fades in over
    unsigned int fade_out; // the last steps, which it fades out over
    float fade_keep; // the share of its alpha kept each step it fades out
    unsigned int pick_period; // the steps between new accelerations
    float acceleration_base[3];
    float acceleration_range[3];
    float scale_base;
    float scale_range;
    float growth_base;
    float growth_range;
    float spin_base;
    float spin_range;
    float flicker_base;
    float flicker_range;
};

// apply rates once per step. multiply velocity and acceleration changes by
// frame_step
struct SwarmParticle {
    float position[4]; // in the world
    float velocity[4];
    float acceleration[4]; // the emitter's at first, and then the kind's
    float alpha;
    float flicker; // scales the alpha. picked again every other step
    unsigned int life; // the steps left, 0 for a free particle
    unsigned int start_life; // the life it was emitted with
    float scale;
    float growth;
    float angle; // about the view's z, in radians
    float spin;
};

// a swarm, in section 1 of an object's file. its offsets are in that section.
// each feature points it at its tables again
struct Swarm {
    int kind_offset;
    unsigned int emitter_count;
    int emitters_offset;
    unsigned int mesh_count;
    int meshes_offset;
    unsigned int particle_count;
    int particles_section; // the sections of the file that hold them
    int shown_section;
    int running; // the particles move only while it is 1
    SwarmKind *kind;
    SwarmEmitter *emitters;
    int *meshes; // of the object's model
    SwarmParticle *particles;
    unsigned int shown_count;
    // the particles to draw, as the last step left them
    SwarmParticle **shown;
};

#endif
