// repeat a mesh along a line segment
#ifndef RENDER_SEGMENT_STRIP_H
#define RENDER_SEGMENT_STRIP_H
#include "math/vector.h"

struct Model;
struct ModelNode;

struct SegmentStrip {
    Vector start;
    Vector end;
    Model *model;
    ModelNode *node; // the node of model whose mesh is drawn
};

// keep the strip unchanged until draw time. the node retains the new scale,
// alpha and matrix. a full pass state pool drops the draw. a full matrix pool
// leads to a null dereference
void segment_strip_queue(SegmentStrip *strip);

#endif
