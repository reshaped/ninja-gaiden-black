// mirrors render the reflected scene into a texture for reflectors.
//
// apart from EFFECT_UFO, only models with a stand-in table appear in mirrors.
// the table maps each mesh to its reflected substitute
#ifndef RENDER_MIRROR_H
#define RENDER_MIRROR_H
#include "math/matrix.h"
#include "math/vector.h"
#include "model/node.h"

struct D3DSurface;
struct D3DTexture;
struct ModelFile;

#define MIRRORS 8
#define MIRROR_TARGETS 4
#define STAND_IN_NODES 0x100

// only release resources owned by the target
#define MIRROR_TARGET_OWNS_NONE 0
#define MIRROR_TARGET_OWNS_TEXTURE 0x1
#define MIRROR_TARGET_OWNS_SURFACE 0x2

// negative indices mean no texture
#define MIRROR_ITEM_NONE (-1)

// mirrors in the same model file share a target when they use the same colour
// and depth textures
struct MirrorTarget {
    int used;
    ModelFile *file;
    int unk_8;
    // missing depth textures get a dedicated depth surface. a missing colour
    // texture leaves the colour surface unset
    int color_item;
    int depth_item;
    int color_owned; // MIRROR_TARGET_OWNS_ bits
    int depth_owned; // MIRROR_TARGET_OWNS_ bits
    D3DTexture *color_texture;
    D3DTexture *depth_texture;
    D3DSurface *color_surface;
    D3DSurface *depth_surface;
    // the back and depth buffers, from mirror_draw_begin to mirror_draw_end
    D3DSurface *saved_target;
    D3DSurface *saved_depth;
    int unk_34; // set to 0. nothing reads it
};

// what mirror_add makes a mirror from
struct MirrorDesc {
    // plane origin and normal in map coordinates
    Vector point;
    Vector normal;
    Vector clear_scale;
    int id;
    int color_item; // or MIRROR_ITEM_NONE
    int depth_item; // or MIRROR_ITEM_NONE
    int bucket;
    int order;
    int unk_44; // for Mirror.unk_164, which nothing reads
    float distance;
};

struct Mirror {
    // the camera's, from mirror_draw_begin to mirror_draw_end
    Matrix view;
    Matrix projection;
    // the camera's, reflected in the plane
    Matrix mirrored_view;
    Matrix mirrored_projection;
    // the camera's, as view is
    Vector position;
    Vector target;
    // plane origin and normal in map coordinates
    Vector point;
    Vector normal;
    // the target clears to the frame's clear colour times this, red first
    Vector clear_scale;
    int used;
    int id;
    ModelFile *file;
    int bucket; // the DrawBucket of the mirror's four draws
    int order; // the first draw's. the others take the next three
    int unk_164; // nothing reads it
    float distance; // from the plane, along its normal, to its stencil quad
    MirrorTarget *mirror_target; // or null, where none was free
    float roll; // the camera's, as view is
    int queued_frame; // when mirror_queue last queued it
    char unk_178[8];
};

// node copies that draw substitute meshes. mirror_stand_ins_queue resets the
// pool on each call
extern unsigned int stand_in_node_count;
extern ModelNode stand_in_nodes[STAND_IN_NODES];

// return null for duplicate IDs within a file or a full mirror pool. if the
// target pool fills, the new mirror has a null target that reflectors can
// dereference
Mirror *mirror_add(ModelFile *file, const MirrorDesc *desc);
// the mirror of file with id, or null
Mirror *mirror_find(ModelFile *file, int id);
// the first mirror with id, of whatever file, or null
Mirror *mirror_find_id(int id);
// queue the first matching mirror once per frame unless the camera is
// underwater. return -1 for an unknown ID or 0 otherwise.
//
// the mirror needs four draw nodes. with one to three available, later draws
// still target the mirror despite a successful return. a mirror without a
// target draws unreflected stand-ins into the frame
int mirror_queue(int id);
// free a target, even while other mirrors point at it. it may be null
void mirror_target_release(MirrorTarget *target);

// mirror passes in draw order

// clear the target and switch to the reflected camera. without a target both
// stay unchanged
void mirror_draw_begin(Mirror *mirror);
// queue visible stage pieces and object parts. once stand_in_nodes fills, only
// meshes that represent themselves can draw
void mirror_stand_ins_queue(Mirror *mirror);
// run the mirror's draw groups, and draw the EFFECT_UFO effects
void mirror_scene_draw(Mirror *mirror);
// put back the render target, the depth buffer and the camera
void mirror_draw_end(Mirror *mirror);

// the camera's matrices, reflected in the plane through point with a unit
// normal. the camera is left as it was
void camera_mirrored_matrices(Matrix *view, Matrix *projection,
                              const Vector *normal, const float *point);

#endif
