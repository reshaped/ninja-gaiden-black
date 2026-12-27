// the particles that the OCP2 and FS01 pieces run. an entry of a stage model's
// OCP2 or FS01 file holds them, and every piece that names the entry shares
// them
#ifndef STAGE_PIECE_PARTICLES_H
#define STAGE_PIECE_PARTICLES_H
#ifdef NGB_ARM64
#include "file/address.h"
#endif
#include "math/vector.h"
#include "render/state_cache.h"

struct Fleck;
struct Jet;

// a sprite of an OCP2_SPRITES or an FS01 entry
struct PieceParticle {
    // world-axis offset from the request position, w = 1
    Vector position;
    Vector velocity; // added to position each step
    float angle; // about the camera's z, in radians
    float spin; // each step adds spin * age / life to angle
    float scale;
    float growth; // added to scale each step
    unsigned int color; // 0x00RRGGBB
    unsigned int age; // the steps since it started
    int kind; // its PieceParticleKind, by index in the request's kinds
    char pad_3c[4];
};

// one of an entry's particles to draw, and the key the list is sorted by
struct PieceParticleDraw {
    union {
        PieceParticle *particle;
        Fleck *fleck;
        Jet *jet;
    };
    union {
        int key; // 0 in a list that isn't sorted
        // for FS01_SORTED, the squared distance from the camera. the sort
        // compares key, since the bits of floats of 0 or more order as ints
        float distance;
    };
};

// an entry of an OCP2 or FS01 file, or a default entry
struct PieceParticleEntry {
    int relocated; // set once particles and draws are addresses
    unsigned int count; // the particles it holds, and the draws
    // each is an offset from the entry until relocated is set
    union {
        int particles_address;
        PieceParticle *particles; // for OCP2_SPRITES and FS01
        Fleck *flecks; // for OCP2_FLECKS and OCP2_SWIRLS
        Jet *jets; // for OCP2_JETS
    };
    union {
        int draws_address;
        PieceParticleDraw *draws;
    };
    int frame; // system_state.frame_count when it was last stepped
    unsigned int draw_count; // the draws that step listed
    char unk_18[8];
};

// how a request's sprites start and move. an OCP2_SPRITES request has one, and
// an FS01 request two. a value with a _base and a _range is picked at random,
// from the base to that far above it
struct PieceParticleKind {
    // where a sprite starts from its request's position, along the current
    // MapFrame's axes
    float position[3];
    // it starts up to half of this from there along each axis
    float spread;
    int relocated; // set once colors is an address
    unsigned int life; // the steps a sprite lasts
    unsigned int fade_in; // the steps it fades in over
    unsigned int fade_out; // fade start age. must differ from life
    float start_base; // base number of sprites to restart per step
    float start_range;
    unsigned int color_count;
    // the colours a sprite starts with one of. an offset in the map file's data
    // until relocated is set
    union {
#ifdef NGB_ARM64
        FileAddress colors_address;
#else
        int colors_address;
#endif
        int *colors;
    };
    float spin_base;
    float spin_range;
    float scale_base;
    float scale_range;
    float growth_base;
    float growth_range;
    float drag; // the part of its y velocity a sprite loses each step
    float lift; // its y velocity at first. each step adds it again
    // its x and z velocity at first are up to half of this, either way
    float wander;
    // each step, at a chance of push_chance, a sprite's velocity gains push_x
    // and push_z, along the current MapFrame's axes
    float push_x;
    float push_z;
    float push_chance;
};

// return the alpha of a sprite of kind, from 0 to 0xff, by its age
inline unsigned int particle_alpha(const PieceParticle *particle,
                                   const PieceParticleKind *kind)
{
    unsigned int alpha;
    if (particle->age < kind->fade_in) {
        alpha = particle->age * 0xff / kind->fade_in;
    } else if (particle->age >= kind->fade_out) {
        alpha =
            (kind->life - particle->age) * 0xff / (kind->life - kind->fade_out);
    } else {
        alpha = 0xff;
    }
    return alpha;
}

// clear the draw list. models with both random tables use this as their
// update, so their sprites never move
void particle_draws_clear(PieceParticleEntry *entry);

// a texture factor that scales alpha alone. the alpha goes in the top byte
#define PARTICLE_FACTOR_WHITE 0xffffff

// multiply the previous texture stages' output by the texture factor and enable
// alpha blending. disable the next stage if present
//
// @hack link: __forceinline expands this call in jets.cpp, flecks.cpp and
// swirls.cpp
__forceinline void particle_sprite_states_set(unsigned int texture_stage)
{
    texture_stage_state_set_cached_inline(texture_stage, D3DTSS_COLORARG1,
                                          D3DTA_TFACTOR);
    texture_stage_state_set_cached_inline(texture_stage, D3DTSS_COLORARG2,
                                          D3DTA_CURRENT);
    texture_stage_state_set_cached_inline(texture_stage, D3DTSS_COLOROP,
                                          D3DTOP_MODULATE);
    texture_stage_state_set_cached_inline(texture_stage, D3DTSS_ALPHAARG1,
                                          D3DTA_TFACTOR);
    texture_stage_state_set_cached_inline(texture_stage, D3DTSS_ALPHAARG2,
                                          D3DTA_CURRENT);
    texture_stage_state_set_cached_inline(texture_stage, D3DTSS_ALPHAOP,
                                          D3DTOP_MODULATE);
    texture_stage++;
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    if (texture_stage < D3DTSS_MAXSTAGES) {
        texture_set_cached(texture_stage, 0);
        texture_stage_state_set_cached_inline(texture_stage, D3DTSS_COLOROP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(texture_stage, D3DTSS_ALPHAOP,
                                              D3DTOP_DISABLE);
    }
}

#endif
