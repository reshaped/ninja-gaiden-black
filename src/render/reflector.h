// most reflectors are water surfaces. the stage creates them and
// water_surface_step queues them
#ifndef RENDER_REFLECTOR_H
#define RENDER_REFLECTOR_H
#include "math/matrix.h"
#include "math/vector.h"

struct Material;
struct ModelFile;
struct ModelNode;
struct ShaderPair;

#define REFLECTORS 8

// a mirror kind's vertex shader also takes the camera reflected in the
// reflector's plane. a bump kind shows screen buffer 1, bent by an animated
// bump map
enum ReflectorKind {
    REFLECTOR_MIRROR_STAGE_1, // the mirror's target on stage 1
    REFLECTOR_MIRROR_STAGE_0, // the mirror's target on stage 0
    REFLECTOR_MIRROR_UNBOUND, // no target
    // the mirror's target is mixed in, by stage_3_texture's alpha
    REFLECTOR_BUMP_MIRROR_AND_SCREEN,
    REFLECTOR_BUMP_SCREEN, // the mirror isn't shown
    REFLECTOR_WIRE // no shaders: wireframe
};

#define REFLECTOR_NO_MIRROR (-1)
#define REFLECTOR_NO_TEXTURE (-1)

struct ReflectorDesc {
    // plane origin and normal in map coordinates
    Vector point;
    Vector normal;
    int id;
    // the mirror must have a live render target at draw time unless this is
    // REFLECTOR_NO_MIRROR
    int mirror_id;
    int kind; // a ReflectorKind
    int unk_2c;
    Vector color;
    Vector second_color;
    float distortion;
    float fresnel_base;
    float fresnel_scale;
    float bump_sizes[3];
    char unk_68[8];
    Vector constant_c112;
    int texture_count;
    // the address of texture_count indices. in a stage's file it is their
    // offset from this desc, or 0, until reflector_block_start
    int textures;
    int stage_3_texture; // or REFLECTOR_NO_TEXTURE
};

struct Reflector {
    // a mirror kind's reflected camera, made again as each part draws
    Matrix view;
    Matrix projection;
    // plane origin and normal in map coordinates
    Vector point;
    Vector normal;
    int used;
    int id;
    ModelFile *file;
    int mirror_id; // or REFLECTOR_NO_MIRROR
    unsigned int kind; // a ReflectorKind
    ShaderPair *pair; // or null, where none was free
    char unk_b8[8];
    // a mirror kind's vertex shader constants
    Vector color;
    Vector second_color;
    float distortion;
    float fresnel_base;
    float fresnel_scale;
    int updated_frame; // when texture_index last moved on
    char unk_f0[8];
    // stages 1-3 use the upper-left 2x2 matrices for bump mapping. each applies
    // its own scale and the camera heading. stage 2 reverses the sign
    Matrix bumps[3];
    Matrix bump_0_scale; // halves how far bumps[0] moves u
    char unk_1f8[4];
    float bump_sizes[3];
    char unk_208[8];
    Vector constant_c112; // a bump kind's vertex shader constant 112
    // stage 0 cycles through the bump textures once per frame
    unsigned int texture_index;
    char unk_224[8];
    unsigned int texture_count;
    int *textures; // indices of the file's textures
    int stage_3_texture; // or REFLECTOR_NO_TEXTURE
    char unk_238[8];
};

extern Reflector reflectors[REFLECTORS];

// return null for a duplicate id in this file or a full pool. keep the file and
// textures alive until reflector_block_stop releases the slot and shaders
//
// mixing bump types can reuse the wrong shaders. the old texture index can
// exceed the new array until an unpaused frame advances it
Reflector *reflector_start(ModelFile *file, const ReflectorDesc *desc);
// the reflector of file with id, or null
Reflector *reflector_find(ModelFile *file, int id);
// use the first reflector with this id across all files. bump maps advance
// unless paused
void reflector_queue(ModelNode *node, int id);

// callbacks around each bump or wireframe part

// keep the fog's states, but not whether it is on
void fog_states_save(void);
// set fog, bump maps and shader constants. skip the mirror underwater
//
// the cache stays stale for one frame for D3DTSS_TEXCOORDINDEX on every stage,
// D3DTSS_MIPMAPLODBIAS on stage 0 and D3DTSS_MIPFILTER on stages 1-3
void reflector_bump_states_set(Reflector *reflector);
// put back the fog's states, turn the pixel shader off, wrap every stage and
// clear the bump environments. whether fog is on, the blend, the culling and
// the specular stay as reflector_bump_states_set left them. so do the textures
// and their filters
void reflector_bump_states_restore(void);
// draw wireframe in red for indexed triangles and white otherwise
void reflector_wire_states_set(Reflector *reflector, Material *material);
// undo reflector_wire_states_set's wireframe, but not its colours
void fill_solid_set(void);

#endif
