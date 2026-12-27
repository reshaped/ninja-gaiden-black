// stencil states for shadows
#ifndef RENDER_STENCIL_H
#define RENDER_STENCIL_H

struct Matrix;
struct Mesh;

#define STENCIL_SHADOW_BITS 3

// invert the stencil without writing colour. then draw black at the requested
// opacity (0-255) on matching pixels and clear them. the stencil test, pass
// operation and texture factor stay changed
void mesh_stencil_draw(Mesh *mesh, const Matrix *world, unsigned int alpha);
// set the stencil's read and write masks to STENCIL_SHADOW_BITS
void stencil_masks_low_set(void);
// set them to every bit
void stencil_masks_reset(void);
// later draws leave the stencil as it is, and write every colour channel
void stencil_states_keep(void);
// later draws put the reference in STENCIL_SHADOW_BITS of the stencil
void stencil_states_replace(void);

#endif
