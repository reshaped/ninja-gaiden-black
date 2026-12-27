// draw screen-space quads and lines between quad_states_begin and
// quad_states_end. only the last step of a frame draws anything
#ifndef RENDER_QUAD_H
#define RENDER_QUAD_H

struct D3DResource;
struct D3DTexture;
struct QuadVertex;

// a value past the last blends as QUAD_BLEND_ALPHA
enum QuadBlend {
    QUAD_BLEND_ALPHA,
    QUAD_BLEND_NONE,
    QUAD_BLEND_INVERT, // as BLEND_MODE_INVERT
    QUAD_BLEND_ADD,
    // corner 0 supplies the colour. corner 1 supplies alpha only if blending
    // was already enabled
    QUAD_BLEND_CONSTANT_ALPHA,
    QUAD_BLEND_ADD_ALPHA, // the source by its alpha, plus the destination
    QUAD_BLEND_SCREEN_TEXTURED, // draws nothing
    // shows screen buffer 1, bent by the quad's texture. it blends by an alpha
    // that the draw before it left, not by the quad's
    QUAD_BLEND_DISTORTED
};

struct QuadHeader {
    D3DTexture *texture; // or null
    D3DResource *palette; // or null, which keeps the one in use
    int blend; // a QuadBlend
    int unk_c; // set to 0. nothing reads it
};

struct QuadDraw {
    QuadVertex *vertices; // four, left to right and top to bottom
    QuadHeader *header;
};

// set the states of a draw list: QuadVertex's vertices, no pixel shader, a
// texture times the diffuse colour on stage 0 alone, and blending by alpha.
// depth, stencil, fog, lighting, culling and the alpha test are off
void quad_states_begin(void);
// turn depth tests and writes back on, and drop the palette. stage 0 wraps
// again, and lines are 1 wide. the other states stay
void quad_states_end(void);
void quad_draw(QuadDraw *draw);

// the two below take their lines' width from the first corner's z

// outline the rectangle between the first and fourth corners in the first
// corner's colour
void quad_outline_draw(QuadDraw *draw);
// draw a line between the first two corners, each end in its corner's colour
void quad_line_draw(QuadDraw *draw);

#endif
