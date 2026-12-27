// all stage projectors share one shadow. the projector that updates it supplies
// the nodes to draw into the caster buffer
#ifndef SHADOW_PROJECTOR_H
#define SHADOW_PROJECTOR_H

#include "model/model.h"
#include "unit/unit.h"

// a node that casts a shadow. a list of them ends at a null model
struct ShadowCaster {
    struct Model *model;
    struct ModelNode *node;
};

// append the first node of each mesh in the range or null if missing. return
// the next slot for another caster or the terminator
//
// @hack link: force inlining in the stage shadow lists
__forceinline ShadowCaster *shadow_casters_from_unit(ShadowCaster *at,
                                                     Unit *unit,
                                                     unsigned int first,
                                                     unsigned int count)
{
    for (unsigned int i = 0; i < count; at++, i++) {
        at->model = unit->model;
        at->node = model_node_first(unit->model, first + i);
    }
    return at;
}

// a projector's callbacks, each handed shadow_projector_step's argument
typedef int (*ProjectorTest)(void *argument);
typedef void (*ProjectorEnd)(void *argument);

// what ShadowProjector.want returns while the shadow is to run.
// PROJECTOR_RESTART also lists a running shadow's casters again
#define PROJECTOR_START 1
#define PROJECTOR_RESTART 2

struct ShadowProjector {
    // the caster buffer's texture: the model file that holds it, and its index
    // in that file's MODEL_SECTION_XPR
    struct ModelFile *model;
    int texture;
    // a stage's test may take its argument as another type, or take none, and
    // is cast to a ProjectorTest
    ProjectorTest want; // start, restart or stop. called up to twice a step
    // add all the casters, to a list emptied before each call. return nonzero
    // to keep them, or 0 to list them again on the next step
    ProjectorTest list;
    ProjectorTest draw; // aim the light, and return nonzero to draw the casters
    ProjectorEnd end; // called as the shadow ends, or null
};

// next step for the shadow. setting SHADOW_MODE_IDLE lets another projector
// take over. until then the shadow retains its texture and casters
#define SHADOW_MODE_IDLE 0 // no shadow runs
#define SHADOW_MODE_START 1
#define SHADOW_MODE_LIST 2 // its casters are being listed
#define SHADOW_MODE_RUN 3
#define SHADOW_MODE_END 4
#define SHADOW_MODE_RELIST 5 // it runs, its casters being listed again
extern int shadow_mode;

// step the shadow as projector's callbacks say. where draw returns nonzero, it
// must have set shadow_eye and shadow_target (shadow/light.h)
void shadow_projector_step(ShadowProjector *projector, void *argument);
// stop the projector only in SHADOW_MODE_LIST or SHADOW_MODE_RUN. other modes,
// including SHADOW_MODE_RELIST, continue unchanged
void shadow_projector_end(ShadowProjector *projector, void *argument);

#endif
