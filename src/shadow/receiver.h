// extra nodes on stage pieces and unit parts redraw the mesh with a shadow map
// projected onto it
#ifndef SHADOW_RECEIVER_H
#define SHADOW_RECEIVER_H

#include <d3dx8math.h>

#include "shadow/buffer.h"
#include "stage/piece.h"
#include "unit/unit.h"

struct Model;
struct ModelNode;
struct Stage;

// per-unit receiver capacity in each buffer. parts come before extra character
// meshes
#define UNIT_RECEIVER_MESHES 64

// receiver nodes from each stage or unit model. unused slots are null
extern struct ModelNode
    *stage_shadow_receivers[STAGES][STAGE_PIECES][SHADOW_BUFFERS];
extern struct ModelNode
    *unit_shadow_receivers[UNITS][UNIT_RECEIVER_MESHES][SHADOW_BUFFERS];
// indices queued since focus_shadow_begin. never read
extern unsigned int receiver_index_count;

// which receivers the caster buffer's shadow falls on. this and
// caster_unit_filter outlast a shadow, so each projector's list sets those it
// needs
extern int shadow_receive_flags;
#define SHADOW_RECEIVE_STAGES 0x1
#define SHADOW_RECEIVE_UNITS 0x2
// whether the caster buffer's shadow may fall on a unit, or null for all
extern int (*caster_unit_filter)(struct Unit *unit);

// texture matrices map world points to buffer texels. the four transposed
// matrices have no reachable reader. the transposed screen transforms use the
// camera view and projection
extern D3DXMATRIX caster_to_screen_transposed;
extern D3DXMATRIX caster_texture_matrix;
extern D3DXMATRIX caster_texture_transposed;
extern D3DXMATRIX focus_to_screen_transposed;
extern D3DXMATRIX focus_texture_matrix;
extern D3DXMATRIX focus_texture_transposed;

// the bit a stage sets in a material's stencil_ref to let its parts receive
// shadows, one of render/stencil.h's STENCIL_SHADOW_BITS. a material that
// doesn't write depth receives none
#define STENCIL_RECEIVES_SHADOW 2
// a receiver node's alpha, set before it is queued
#define RECEIVER_ALPHA 0.99F
// the order in DRAW_MIDDLE at which the receivers' vertex programs are loaded.
// a receiver draws at this plus its mesh's index
#define SHADOW_RECEIVER_ORDER 0x41a

// make a receiver for each buffer and each piece of stage in use. the stage's
// earlier ones must have been released, or its model never gets them back
void stage_shadow_receivers_take(struct Stage *stage);
// give the receivers of stage's placed pieces back to its model
void stage_shadow_receivers_release(struct Stage *stage);
// release previous receivers first. allocate caster receivers and include focus
// receivers for objects or when all is set. skip hidden objects and items
void unit_shadow_receivers_take(int index, int all);
// forget unit index's receivers. with release, give them back to its model
void unit_shadow_receivers_release(int index, int release);

// on a frame's last step, queue the receivers that each buffer's shadow may
// fall on. call it after focus_shadow_end
void shadow_receivers_queue(void);
// queue visible parts whose materials receive shadows. set the matrix and alpha
// and clear node states first. from_stage is ignored
//
// exhausting either pool leaves earlier draws queued with depth writes off and
// blending on. with one StateCommand slot left, the second command can overrun
// the pool
void shadow_receiver_queue(struct ModelNode *node, struct Model *model,
                           int from_stage, int buffer);

#endif
