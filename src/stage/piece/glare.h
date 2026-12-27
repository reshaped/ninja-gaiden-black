// flares run from the bright piece through the center of the view. brightness
// follows the visible fraction of the mesh
#ifndef STAGE_PIECE_GLARE_H
#define STAGE_PIECE_GLARE_H

struct Stage;

// maximum horizontal and vertical offsets from screen center for a visible
// glare
struct GlareBounds {
    float x;
    float y;
    float most; // the most a GlareDraw's w may be
};

struct GlareFlare {
    int mesh; // in the stage's model, or FLARE_END after the last flare
    float alpha;
    float spread; // alpha is lowered by up to this, at random
    float place; // on the flares' line, as FLARE_TOWARD_GLARE says
    float width;
    float height;
};
#define FLARE_END (-1)

// a PIECE_GLARE piece's data. flares and bounds are offsets in the map file's
// data until relocated is set, and addresses after
struct Glare {
    int relocated;
    GlareFlare *flares;
    const GlareBounds *bounds; // null for glare_default_bounds
    // the chip's reports of the first test and the second, each below
    // GLARE_REPORTS, unchecked
    unsigned int reports[2];
    float scale; // of the test's mesh across and up
};
#define GLARE_REPORTS 16

// store a piece in use, hide its mesh and ready its glare. it becomes
// PIECE_GLARE
void piece_glare_start(Stage *stage, int stage_index, int index);
// queue flares and visibility tests for a visible piece. the GPU counts pixels
// in an invisible mesh draw. results arrive one or more frames later.
//
// one or two remaining command slots cause a pool overrun. the ninth glare or
// seventeenth test in a frame writes through null
void piece_glare_step(Stage *stage, int stage_index, int index);

#endif
