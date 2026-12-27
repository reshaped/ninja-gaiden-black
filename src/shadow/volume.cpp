#include "math/float.h"
#include "math/vector.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/stencil.h"
#include "shadow/light.h"
#include "shadow/volume.h"
#include "unit/unit.h"

// this file's orders in DRAW_MIDDLE
#define MASKS_LOW_ORDER 10
#define VOLUMES_ORDER 11
#define MASKS_RESET_ORDER 12
#define STATES_KEEP_ORDER 13

// a light the volumes are drawn for. shadow_light is the only one
struct ShadowLight {
    int kind;
    int darkness; // 0 to 255
    char pad_08[8];
    // straight down, with shadow_volume_darkness in w. nothing reads it
    Vector direction;
    char unk_20[0x24];
    int order;
    char pad_48[8];
};

void shadow_volume_add(ShadowLight *light, ModelNode *node, Matrix *matrix,
                       int parent);

// 0 until shadow_volume_light_set first sets the light, then 1
int shadow_light_count;

ShadowLight shadow_light;

void shadow_volume_light_set(Unit *unit)
{
    if (!unit->casts_shadow) {
        return;
    }
    shadow_light_count = 1;
    shadow_light.kind = 0;
    shadow_light.order = VOLUMES_ORDER;
    vector_set(&shadow_light.direction, 0.0F, -1.0F, 0.0F,
               shadow_volume_darkness);
    float scale = unit == units ? player_volume_darkness_scale : 1.0F;
    float scaled_alpha = unit->alpha * scale;
    shadow_light.darkness =
        float_to_int(scaled_alpha * shadow_volume_darkness * 255.0F) & 0xff;
}

// @hack link: nothing reads parent, but dropping the parameter stops
// unit_child_node_queue from pushing it
void shadow_volume_queue(Unit *unit, ModelNode *node, int parent)
{
    if (unit == units && !player_shadow_volumes_on) {
        return;
    }
    ShadowLight *light = &shadow_light;
    if (!unit_outside_shadow_boxes(unit)) {
        return;
    }
    for (int i = 0; i < shadow_light_count; i++, light++) {
        // @hack redundant: a test of kind, which is always 0
        if (light->kind >= 0 && light->kind <= 2) {
            shadow_volume_add(light, node, node->matrix, parent);
        }
    }
}

void shadow_volume_draw(ModelNode *node)
{
    mesh_stencil_draw(node->mesh, node->matrix, node->volume_darkness);
}

void shadow_volume_passes_queue(void)
{
    DrawItem item;
    item.argument = 0;
    item.function = DRAW_CALLBACK(stencil_masks_low_set);
    item.key.order = MASKS_LOW_ORDER;
    for (int once = 0; once < 1; ++once) {
        draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_MIDDLE);
    }
    // @hack spelling: item.key.order is raised from each pass's value to the
    // next's, not set by storing MASKS_RESET_ORDER and STATES_KEEP_ORDER
    item.function = DRAW_CALLBACK(stencil_masks_reset);
    item.key.order += MASKS_RESET_ORDER - MASKS_LOW_ORDER;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_MIDDLE);
    item.function = DRAW_CALLBACK(stencil_states_keep);
    item.key.order++;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_MIDDLE);
}

void shadow_volume_add(ShadowLight *light, ModelNode *node, Matrix *matrix,
                       int parent)
{
    node->states = 0;
    node->volume_darkness = light->darkness;
    // @hack redundant: the only caller passes node->matrix as matrix
    node->matrix = matrix;
    DrawItem item;
    item.function = DRAW_CALLBACK(shadow_volume_draw);
    item.argument = (DrawArgument)node;
    item.key.order = light->order;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_MIDDLE);
}
