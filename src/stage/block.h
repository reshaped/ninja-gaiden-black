// a stage's blocks: the records of its pack, Stage.pack. a block starts and
// stops with its stage. by its kind it may step each step, and queue a draw
// each frame
#ifndef STAGE_BLOCK_H
#define STAGE_BLOCK_H
#include <d3d8types.h>
#include "file/loaded.h"
#include "shadow/projector.h"
#include "stage/stage.h"

struct DistortionBlock;
struct MirrorDesc;
struct ModelFile;
struct Particle;
struct ParticleList;
struct PixelShader;
struct ReflectorDesc;
struct RippleGridSetup;
struct WaterSurfaceDesc;

enum StageBlockKind {
    BLOCK_SHADOW = 1,
    BLOCK_RULES,
    BLOCK_EMITTER,
    BLOCK_DISTORTION,
    BLOCK_DOCK,
    BLOCK_WATER,
    BLOCK_MIRROR,
    BLOCK_REFLECTOR,
    BLOCK_RIPPLE_GRID,
    BLOCK_SCREEN_FILTER,
    BLOCK_MESH_STENCIL
};

// a block callback receives its StageBlockKind and data. stage_blocks_each sums
// the return values but no caller reads the total
typedef int (*StageBlockHandler)(unsigned short kind, Stage *stage, void *data);

// BLOCK_SHADOW: the shadow of the first unit of a family and kind
struct ShadowBlock {
    unsigned char family; // a UnitFamily
    char pad_1;
    unsigned short kind;
    // the shadow's texture, by index in the XPR of the unit's model file
    unsigned short texture;
    // the run of the unit's meshes that cast it. those past the 32nd don't
    unsigned short first_mesh;
    unsigned short mesh_count;
    unsigned short point; // the index of the unit's point it is aimed at
    // how far the eye stands back from that point, along shadow_direction
    float distance;
    char unit; // the index in units of the unit found, or -1
    char pad_11[3];
    ShadowProjector projector;
};

// BLOCK_RULES selects which pieces receive each shadow buffer's shadow.
// fields are block-relative offsets to stage_shadow_rules lists, or zero
struct RulesBlock {
    unsigned short focus; // for SHADOW_BUFFER_FOCUS
    unsigned short caster; // for SHADOW_BUFFER_CASTER
};

// EmitterBlock.variant and Particle.emitter_variant control orientation.
// EMITTER_ALONG ignores emitter angles and spin. rotate around the velocity to
// face the camera, aligning x or y with the velocity or against it for _BACK
#define EMITTER_FACES_CAMERA 1
#define EMITTER_ALONG 0x80
#define EMITTER_ALONG_X EMITTER_ALONG
#define EMITTER_ALONG_X_BACK (EMITTER_ALONG | 1)
#define EMITTER_ALONG_Y (EMITTER_ALONG | 2)
#define EMITTER_ALONG_Y_BACK (EMITTER_ALONG | 3)

// BLOCK_EMITTER: particles emitted at a point of the stage. a value with a
// _spread beside it varies at random from particle to particle, by up to the
// spread either way. nothing reads the w of its Vectors
struct EmitterBlock {
    // nonzero to draw by PARTICLE_DRAW_MESHES, 0 by PARTICLE_DRAW_QUEUED
    unsigned char draws_singly;
    char pad_1[3];
    // for key.depth, wind and last_index_limit of the particles' list
    float depth;
    float wind;
    short last_index_limit;
    // the key of the signal it emits under, or below 0 to emit always
    short signal;
    // the steps between emissions. with 0 or less, the emitter emits at its
    // first step only, and not then if its signal is down
    short period;
    char count; // the particles an emission starts
    // nonzero for a mesh of the stage's model, 0 for one of LOADED_MODEL's
    unsigned char own_model;
    short mesh; // the particles' mesh, by index in that model
    unsigned char variant; // EMITTER_FACES_CAMERA, an EMITTER_ALONG_ or 0
    char pad_17;
    // these four are for the Particle fields of the same names
    short life;
    short trail_count;
    unsigned int color;
    float fall;
    char unk_24[0xc];
    // in the space of the stage's MapFrame. direction may have any length
    Vector point;
    Vector direction;
    // the particles start on an ellipsoid round the point. away_reach is its
    // radius across the direction, and away_rise along it. one way across, the
    // radius can be as short as 0.71 of away_reach. with neither above 0, they
    // start at the point itself
    float away_reach;
    float away_rise;
    float speed; // along direction
    float speed_spread;
    float push; // a speed added in a random direction
    float push_spread;
    float size;
    float size_spread;
    Vector angles; // in radians
    Vector angles_spread;
    Vector spin; // added to angles each step
    Vector spin_spread;
    // reflect opposing velocity across the plane normal to direction
    unsigned char bounce;
    char pad_b1;
    // the steps a particle fades in over, cut to a multiple of 16
    unsigned short fade_in;
    // the steps a particle fades out over. a shipped bug can add up to 15
    unsigned short fade_out;
    char pad_b6[2];
    // a particle's alpha is held from alpha_least to alpha_most
    float alpha_least;
    float alpha_most;
    Vector growth; // added to its size each step
    float velocity_scale; // multiplies its velocity each step
    char unk_d4[0xc];
    Vector spin_scale; // multiplies its spin each step
    ParticleList *list; // taken at the start, or null where none was free
    unsigned int steps; // since the start, or since its signal was last down
};

inline Model *emitter_model(Stage *stage, const EmitterBlock *emitter)
{
    return emitter->own_model ? stage->model
                              : (Model *)loaded_files[LOADED_MODEL].data;
}

// arguments for a distortion draw
struct DistortionDraw {
    ModelFile *file; // the file of the stage's model
    DistortionBlock *block;
    Stage *stage;
};

// warp the screen behind each patch. fade out from the patch radius to half
// that distance. the first matching unit also fades the patch within
// unit_radius. noise, target and patch_texture index textures in the stage
// model
struct DistortionBlock {
    int patches_offset; // from the block, in bytes
    unsigned int count; // the patches
    float rate; // added to phase each step
    unsigned short noise; // the start fills it with random numbers
    unsigned short target; // the screen is warped into it
    unsigned short patch_texture; // its alpha shapes a patch
    unsigned short map; // the only map it is drawn in
    short unit_family; // a UnitFamily, or below 0 for no unit
    unsigned short unit_kind;
    float unit_radius; // in place of a patch's radius, for the unit
    // texture headers for alternating frame buffers
    D3DTexture textures[2];
    PixelShader *shader;
    float phase; // how far the noise has scrolled, from 0 to 1
    DistortionDraw draw;
    signed char current; // the one of textures the next draw takes
    unsigned char made; // 1 between the start and the stop
};

// settings for the stage's water effects (stage/dock.h)
struct DockBlock {
    int set_particles; // nonzero to turn on the dock's specks and puffs
    // the mesh of each kind of speck and puff
    int kind_2_mesh;
    int kind_1_mesh;
    int kind_0_mesh;
    int unk_10; // for Dock.unk_1c, which nothing reads
    int set_pass; // nonzero to give the dock's pass its textures and scroll
    // the pass's textures, by index in the stage's model
    int scrolled;
    int texture;
    int unk_20; // for Dock.unk_38, which nothing reads
    float scroll_u;
    float scroll_v;
};

// per-frame screen filter settings (screen/filter.h)
struct ScreenFilterBlock {
    // nothing reads the w of either
    Vector constant_0;
    Vector tint;
    int mode; // a ScreenFilterMode
    // the key of the signal it draws under, or below 0 to draw always
    short signal;
    // screen_filter_texture and the three work textures, by index in the
    // stage's model, or below 0 for none
    short textures[4];
};

// BLOCK_MESH_STENCIL: bits to set in the stencil_ref of every material of some
// meshes of the stage's model. they stay set once the block stops
struct MeshStencilBlock {
    int mask;
    unsigned short count;
    unsigned short meshes[1]; // the indices of count meshes
};

// hand each of stage's blocks to handler. a stage with no pack has none
int stage_blocks_each(StageBlockHandler handler, Stage *stage);
// the four passes, for stage_blocks_each. each skips a kind with no part
int stage_block_start(unsigned short kind, Stage *stage, void *data);
int stage_block_step(unsigned short kind, Stage *stage, void *data);
int stage_block_queue(unsigned short kind, Stage *stage, void *data);
// the screen filter keeps the mode and textures that a block last gave it
int stage_block_stop(unsigned short kind, Stage *stage, void *data);

// the rows of Particle.vars that emitter_particle_step reads
#define EMITTER_VARS_GROWTH 0 // added to the size each step
#define EMITTER_VARS_SPIN_SCALE 1 // multiplies the spin each step
// the least and most alpha in x and y. w multiplies the velocity each step
#define EMITTER_VARS_ALPHA_VELOCITY 2

// the ParticleStep of an emitter's particles. it fades, slows, grows and turns
// particle, whose emitter_variant, emitter_fades and EMITTER_VARS_ rows must be
// set
void emitter_particle_step(ParticleList *list, Particle *particle);
// take emitter's list of particles and start its count of steps
int emitter_block_start(Stage *stage, EmitterBlock *emitter);
// step emitter, which emits by its period and signal. with no list, or while
// the world is paused, it does nothing. once its signal comes up, it waits
// period - 1 steps to emit
int emitter_block_step(Stage *stage, EmitterBlock *emitter);
// give back emitter's list
int emitter_block_stop(EmitterBlock *emitter);

// only the passes each block implements need a handler here
int distortion_block_start(Stage *stage, DistortionBlock *block);
int distortion_block_queue(Stage *stage, DistortionBlock *block);
int distortion_block_stop(DistortionBlock *block);
int dock_block_start(Stage *stage, DockBlock *block);
int dock_block_step(Stage *stage);
int dock_block_stop(Stage *stage);
int water_block_start(Stage *stage, WaterSurfaceDesc *desc);
int water_block_stop(Stage *stage, WaterSurfaceDesc *desc);
int mirror_block_stop(Stage *stage, const MirrorDesc *desc);
int reflector_block_start(Stage *stage, ReflectorDesc *desc);
int reflector_block_stop(Stage *stage, const ReflectorDesc *desc);
int ripple_grid_block_stop(const RippleGridSetup *desc);
int screen_filter_block_queue(ScreenFilterBlock *block, Stage *stage);
int mesh_stencil_block_start(Stage *stage, MeshStencilBlock *block);

#endif
