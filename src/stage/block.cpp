// passes over stage blocks, and how BLOCK_SHADOW and BLOCK_RULES blocks
// behave in them

#include "effect/water.h"
#include "file/pack.h"
#include "game/play.h"
#include "model/model.h"
#include "render/mirror.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/projector.h"
#include "shadow/receiver.h"
#include "stage/block.h"
#include "stage/stage.h"
#include "unit/unit.h"

// the head of a block in a stage's pack
struct StageBlock {
    char magic[8];
    unsigned short unk_8;
    unsigned short kind; // a StageBlockKind
    int data_offset; // where the block's data starts, in bytes from its head
};

int shadow_block_start(ShadowBlock *block);
int shadow_block_stop(ShadowBlock *block);
int rules_block_start(Stage *stage, RulesBlock *block);
int rules_block_stop(Stage *stage);

// @hack spelling: the code copies point before the test, then writes out
// shadow_light_place after it. the test plus a call to shadow_light_place does
// the same work
static inline int shadow_block_light_place(Vector *target, Vector *eye,
                                           const Vector *point,
                                           const Vector *direction,
                                           const ShadowBlock *block, float w)
{
    Vector at;
    Vector behind;
    at.x = point->x;
    at.y = point->y;
    at.z = point->z;
    // @hack spelling: write 0 == direction in place of !direction
    if (0 == direction) {
        return 0;
    }
    behind.x = at.x - block->distance * direction->x;
    behind.y = at.y - block->distance * direction->y;
    behind.z = at.z - block->distance * direction->z;
    eye->x = behind.x;
    eye->y = behind.y;
    eye->z = behind.z;
    target->x = at.x;
    target->y = at.y;
    target->z = at.z;
    target->w = w;
    shadow_casters_update();
    return 1;
}

int stage_block_is_valid(StageBlock *block)
{
    return block->magic[0] == 'S' && block->magic[1] == 'T' &&
           block->magic[2] == 'G' && block->magic[3] == '_' &&
           block->magic[4] == 'D' && block->magic[5] == 'A' &&
           block->magic[6] == 'T' && block->magic[7] == 0 &&
           block->data_offset == sizeof(StageBlock);
}

int stage_blocks_each(StageBlockHandler handler, Stage *stage)
{
    int total = 0;
    Pack *pack = stage->pack;
    if (!pack || pack->magic[0] != 'S' || pack->magic[1] != 'T' ||
        pack->magic[2] != 'G' || pack->magic[3] != '_' ||
        pack->magic[4] != 'E' || pack->magic[5] != 'T' ||
        pack->magic[6] != 'C') {
        return 1;
    }
    // @hack redundant: a test of relocated, which pack_relocate makes
    if (!pack->relocated) {
        pack_relocate(pack);
    }
    for (int i = 0; i < pack->count_signed; i++) {
        StageBlock *block = (StageBlock *)pack_children(pack)[i];
        if (block && stage_block_is_valid(block)) {
            total +=
                handler(block->kind, stage, (char *)block + block->data_offset);
        }
    }
    return total;
}

int stage_block_start(unsigned short kind, Stage *stage, void *data)
{
    int result = 0;
    switch (kind) {
    case BLOCK_SHADOW:
        result = shadow_block_start((ShadowBlock *)data);
        break;
    case BLOCK_RULES:
        result = rules_block_start(stage, (RulesBlock *)data);
        break;
    case BLOCK_EMITTER:
        result = emitter_block_start(stage, (EmitterBlock *)data);
        break;
    case BLOCK_DISTORTION:
        result = distortion_block_start(stage, (DistortionBlock *)data);
        break;
    case BLOCK_DOCK:
        result = dock_block_start(stage, (DockBlock *)data);
        break;
    case BLOCK_WATER:
        result = water_block_start(stage, (WaterSurfaceDesc *)data);
        break;
    case BLOCK_MIRROR:
        mirror_add(stage->model->file, (MirrorDesc *)data);
        result = 0;
        break;
    case BLOCK_REFLECTOR:
        result = reflector_block_start(stage, (ReflectorDesc *)data);
        break;
    case BLOCK_RIPPLE_GRID:
        ripple_grid_add(stage->model->file, (RippleGridSetup *)data);
        result = 0;
        break;
    case BLOCK_SCREEN_FILTER:
        result = 0;
        break;
    case BLOCK_MESH_STENCIL:
        result = mesh_stencil_block_start(stage, (MeshStencilBlock *)data);
        break;
    }
    return result;
}

int stage_block_step(unsigned short kind, Stage *stage, void *data)
{
    int result = 0;
    switch (kind) {
    case BLOCK_SHADOW:
        shadow_projector_step(&((ShadowBlock *)data)->projector, data);
        return 0;
    case BLOCK_EMITTER:
        result = emitter_block_step(stage, (EmitterBlock *)data);
        break;
    case BLOCK_DISTORTION:
        if (!world_paused) {
            DistortionBlock *block = (DistortionBlock *)data;
            block->phase += block->rate;
            if (block->phase > 1.0F) {
                block->phase -= 1.0F;
            }
        }
        return 0;
    case BLOCK_DOCK:
        result = dock_block_step(stage);
        break;
    // @hack redundant: BLOCK_SCREEN_FILTER and BLOCK_MESH_STENCIL both return
    // the fallback result
    case BLOCK_SCREEN_FILTER:
        return 0;
    case BLOCK_MESH_STENCIL:
        return 0;
    }
    return result;
}

int stage_block_queue(unsigned short kind, Stage *stage, void *data)
{
    int result = 0;
    switch (kind) {
    case BLOCK_DISTORTION:
        result = distortion_block_queue(stage, (DistortionBlock *)data);
        break;
    case BLOCK_SCREEN_FILTER:
        result = screen_filter_block_queue((ScreenFilterBlock *)data, stage);
        break;
    // @hack redundant: BLOCK_MESH_STENCIL's case, as result is 0 already
    case BLOCK_MESH_STENCIL:
        result = 0;
        break;
    }
    return result;
}

int stage_block_stop(unsigned short kind, Stage *stage, void *data)
{
    int result = 0;
    switch (kind) {
    case BLOCK_SHADOW:
        result = shadow_block_stop((ShadowBlock *)data);
        break;
    case BLOCK_RULES:
        result = rules_block_stop(stage);
        break;
    case BLOCK_EMITTER:
        result = emitter_block_stop((EmitterBlock *)data);
        break;
    case BLOCK_DISTORTION:
        result = distortion_block_stop((DistortionBlock *)data);
        break;
    case BLOCK_DOCK:
        result = dock_block_stop(stage);
        break;
    case BLOCK_WATER:
        result = water_block_stop(stage, (WaterSurfaceDesc *)data);
        break;
    case BLOCK_MIRROR:
        result = mirror_block_stop(stage, (MirrorDesc *)data);
        break;
    case BLOCK_REFLECTOR:
        result = reflector_block_stop(stage, (ReflectorDesc *)data);
        break;
    case BLOCK_RIPPLE_GRID:
        result = ripple_grid_block_stop((RippleGridSetup *)data);
        break;
    case BLOCK_SCREEN_FILTER:
    case BLOCK_MESH_STENCIL:
        result = 0;
        break;
    }
    return result;
}

// projector want callback. acquire the first matching unit with a model.
// release it if the family or kind changes, the model disappears, or a new
// unit takes the slot this step
int shadow_block_update_unit(ShadowBlock *block)
{
    int result = 0;
    if (block->unit == -1) {
        Unit *unit = units;
        for (int i = 0; i < UNITS; i++, unit++) {
            if (block->family == unit->family && block->kind == unit->kind &&
                unit->model) {
                block->unit = i;
                block->projector.model = unit->model->file;
                result = PROJECTOR_START;
                break;
            }
        }
    } else {
        Unit *unit = &units[block->unit];
        if (block->family == unit->family && block->kind == unit->kind &&
            unit->model && !unit->fresh) {
            result = PROJECTOR_START;
        } else {
            block->unit = -1;
            result = 0;
        }
    }
    return result;
}

#define SHADOW_BLOCK_CASTERS 32

// list the first node of each mesh as a shadow caster
int shadow_block_list(ShadowBlock *block)
{
    ShadowCaster list[SHADOW_BLOCK_CASTERS + 1];
    if (block->unit == -1) {
        return 0;
    }
    Unit *unit = &units[block->unit];
    // @hack spelling: an if after each store checks SHADOW_BLOCK_CASTERS. the
    // loop condition can hold that bound
    ShadowCaster *caster = list;
    int count = block->mesh_count;
    for (int i = 0; i < count; i++, caster++) {
        caster->model = unit->model;
        caster->node = model_node_first(unit->model, block->first_mesh + i);
        if (i >= SHADOW_BLOCK_CASTERS) {
            break;
        }
    }
    caster->model = 0;
    caster->node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(list);
    return 1;
}

// the projector's draw
int shadow_block_aim(ShadowBlock *block)
{
    if (block->unit == -1) {
        return 0;
    }
    return shadow_block_light_place(
        &shadow_target, &shadow_eye, &units[block->unit].points[block->point],
        &shadow_direction, block, SHADOW_TARGET_CASTERS);
}

// the projector's end
void shadow_block_forget(ShadowBlock *block)
{
    block->unit = -1;
    block->projector.model = 0;
}

int shadow_block_start(ShadowBlock *block)
{
    block->projector.model = 0;
    shadow_mode = SHADOW_MODE_IDLE;
    block->unit = -1;
    block->projector.texture = block->texture;
    block->projector.want = (ProjectorTest)shadow_block_update_unit;
    block->projector.list = (ProjectorTest)shadow_block_list;
    block->projector.draw = (ProjectorTest)shadow_block_aim;
    block->projector.end = (ProjectorEnd)shadow_block_forget;
    return 0;
}

int shadow_block_stop(ShadowBlock *block)
{
    shadow_projector_end(&block->projector, block);
    return 0;
}

int rules_block_start(Stage *stage, RulesBlock *block)
{
    if (!block->focus) {
        stage_shadow_rules[stage - stages][SHADOW_BUFFER_FOCUS] = 0;
    } else {
        stage_shadow_rules[stage - stages][SHADOW_BUFFER_FOCUS] =
            (unsigned short *)((char *)block + block->focus);
    }
    if (!block->caster) {
        stage_shadow_rules[stage - stages][SHADOW_BUFFER_CASTER] = 0;
    } else {
        stage_shadow_rules[stage - stages][SHADOW_BUFFER_CASTER] =
            (unsigned short *)((char *)block + block->caster);
    }
    return 0;
}

int rules_block_stop(Stage *stage)
{
    stage_shadow_rules[stage - stages][SHADOW_BUFFER_FOCUS] = 0;
    stage_shadow_rules[stage - stages][SHADOW_BUFFER_CASTER] = 0;
    return 0;
}
