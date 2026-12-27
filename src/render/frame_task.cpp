// place stage and unit nodes, update them unless paused, then queue the final
// step's draws

#include <string.h>
#include "camera/fade.h"
#include "effect/pending.h"
#include "effect/run.h"
#include "effect/scene.h"
#include "effect/skinned.h"
#include "effect/slot.h"
#include "effect/update.h"
#include "game/play.h"
#include "lighting/fog.h"
#include "lighting/lighting.h"
#include "lighting/node_light.h"
#include "map/map.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/alpha_fade.h"
#include "model/cloth.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/morph.h"
#include "model/node.h"
#include "model/node_command.h"
#include "particle/emit.h"
#include "render/draw_queue.h"
#include "render/frame_task.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "screen/freeze.h"
#include "screen/grid.h"
#include "screen/spin.h"
#include "shadow/buffer.h"
#include "shadow/receiver.h"
#include "shadow/volume.h"
#include "stage/dispatch.h"
#include "stage/piece.h"
#include "stage/stage.h"
#include "system/task.h"
#include "unit/fade.h"
#include "unit/part.h"
#include "unit/routine.h"
#include "unit/unit.h"

void frame_task_reset(void);
void frame_task_place(void);
void stage_nodes_place(Stage *stage, Matrix *matrices, float *alphas);
void unit_nodes_place(Unit *unit);
void unit_part_node_place(Unit *unit, int index);
void unit_child_node_place(Unit *unit, int part);
void frame_task_step(void);
void stage_nodes_step(Stage *stage);
void unit_part_node_step(Unit *unit, int index);
void unit_child_node_step(Unit *unit, int part);
void frame_task_queue(void);
void stage_nodes_queue(Stage *stage);
void unit_part_node_queue(Unit *unit, int index);
void unit_child_node_queue(Unit *unit, int parent, int part);

int unread_8c4958;
int unread_d8d4c0;

void frame_task(void)
{
    frame_task_reset();
    for (;;) {
        task_leave(1);
        frame_task_place();
        frame_task_step();
        frame_task_queue();
    }
}

void frame_task_reset(void)
{
    fog_set_defaults();
    effect_systems_reset();
    shadow_resources_create();
    piece_matrices_reset();
    lighting_start();
    node_made_hook = (NodeMadeHook)node_command_start_if_any;
    node_freed_hook = node_command_release_if_any;
    unit_routines_reset();
    memset(unit_camera_fade_flags, 0, sizeof(unit_camera_fade_flags));
    NodeSwing *swing = node_swings;
    for (int i = 0; i < NODE_SWINGS; i++, swing++) {
        swing->node = 0;
    }
    NodeTilt *tilt = node_tilts;
    for (int i = 0; i < NODE_TILTS; i++, tilt++) {
        tilt->node = 0;
    }
    unread_d8d4c0 = 0;
    unread_8c4958 = 0;
}

void frame_task_place(void)
{
    fog_step();
    game_lights_apply();
    lighting_step();
    units_camera_fade();
    if (map_state == MAP_STATE_STARTED) {
        effect_systems_map_start();
    }
    if (heavy_hit_wait) {
        heavy_hit_wait--;
    }
    unit_fades_step();
    shadow_step();
    pieces_run();
    for (int i = 0; i < STAGES; i++) {
        stage_nodes_place(&stages[i], &piece_matrices[i * STAGE_PIECES],
                          &piece_alphas[i * STAGE_PIECES]);
    }
    for (int i = 0; i < UNITS; i++) {
        unit_nodes_place(&units[i]);
    }
    units_skinned_pass_queue();
    effect_slots_step();
    screen_spin_queue();
    screen_grid_queue();
    screen_freeze_queue();
    player_water_exit_emit();
    effect_furau_ice_stand_animated = 0;
    effect_furau_ice_piece_animated = 0;
    effect_marub_beam_animated = 0;
    scene_43_light_level = 1.0F;
}

// each stage piece has a matrix and alpha, even unused pieces. the piece alpha
// multiplies the node fade
void stage_nodes_place(Stage *stage, Matrix *matrices, float *alphas)
{
    if (stage->used == 1) {
        for (int i = 0; i < stage->count; i++, matrices++, alphas++) {
            StagePiece *piece = &stage->pieces[i];
            ModelNode *node = piece->node;
            if (piece->used && node->shown) {
                node->matrix = matrices;
                float alpha = *alphas;
                node->alpha =
                    alpha_fades_apply(&node->alpha_fades, &node->fade_level) *
                    alpha;
            }
        }
    }
}

#define SCALE_ONE_BITS 0x3f800000

void unit_nodes_place(Unit *unit)
{
    int count = unit_part_count(unit);
    if (!count) {
        return;
    }
    if (unit->place_hook) {
        unit->place_hook(unit - units);
    }
    matrix_stack_push();
    matrix_load_at(unit->matrices, unit->position);
    // @hack type: compare the bit patterns of the scale and 1.0F here and in
    // both node placement routines
    if (*(int *)&unit->scale != SCALE_ONE_BITS) {
        matrix_scale(unit->scale, unit->scale, unit->scale);
    }
    for (int i = 0; i < count; i++) {
        if (unit->part_used[i]) {
            unit_part_node_place(unit, i);
        }
    }
    matrix_stack_pop();
}

// index selects a unit part. child nodes use the mesh index within the model
void unit_part_node_place(Unit *unit, int index)
{
    int part = unit->part_entries[index];
    matrix_stack_push();
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES + index],
                   &matrix_current);
    ModelNode *node = unit->part_nodes[index];
    PartTreeEntry *entry = model_tree_entry(unit->model, part);
    if (node->shown) {
        // @bug memory: if the matrix pool runs out, both queued draws and
        // effects on this part dereference a null matrix
        node->matrix = matrix_pool_add(&matrix_current);
        float alpha = unit->alpha;
        node->alpha =
            alpha_fades_apply(&node->alpha_fades, &node->fade_level) * alpha;
        if (node->mesh->keeps_inverse) {
            // @bug memory: a full matrix pool makes this a null write
            node->inverse = matrix_pool_add(0);
            matrix_inverse_rigid(node->inverse, &matrix_current);
        }
        // @bug logic: when a scene resets scale to 1, the node keeps its old
        // scale. node_mesh_queue still uses that scale for culling
        if (*(int *)&unit->scale != SCALE_ONE_BITS) {
            node->scale = unit->scale;
            node_queue_normalize_normals(node);
        }
        if (node->cloths) {
            node_cloth_vertices_keep(node);
        }
    }
    if (entry) {
        for (int i = 0; i < entry->child_count; i++) {
            unit_child_node_place(unit, entry->children[i]);
        }
    }
    matrix_stack_pop();
}

// if the x axis is nearly vertical, use z to orient the shadow volume. the
// threshold is the squared length of x crossed with world up
#define X_CROSS_UP_LEAST 0.1F

// place command nodes after their children, using the same parent matrix
void unit_child_node_place(Unit *unit, int part)
{
    int kind = model_mesh(unit->model, part)->kind;
    if (kind == MESH_KIND_PLACED_PART || kind == MESH_KIND_PART) {
        return;
    }
    ModelNode *node = model_node_first(unit->model, part);
    matrix_stack_push();
    switch (kind) {
    case MESH_KIND_SHADOW_VOLUME: {
        // keep the shadow upright and follow the unit's yaw
        Vector up;
        Vector side;
        Vector ahead;
        Vector position;
        Vector x;
        Vector z;
        vector_set(&side, 1.0F, 0.0F, 0.0F, 0.0F);
        vector_set(&ahead, 0.0F, 0.0F, 1.0F, 0.0F);
        vector_set(&up, 0.0F, 1.0F, 0.0F, 0.0F);
        floats3_copy(&position.x, &matrix_current.m[12]);
        matrix_current_transform_direction(&x.x, &side.x);
        vector_normalize(&x, &x);
        vector_cross_inline(&z, &x, &up);
        if (vector_length_squared(&z) > X_CROSS_UP_LEAST) {
            vector_normalize(&z, &z);
            vector_cross(&x, &up, &z);
        } else {
            matrix_current_transform_direction(&z.x, &ahead.x);
            vector_normalize(&z, &z);
            vector_cross(&x, &up, &z);
            vector_normalize(&x, &x);
            vector_cross(&z, &x, &up);
        }
        matrix_load_base();
        matrix_current.m[0] = x.x;
        matrix_current.m[1] = x.y;
        matrix_current.m[2] = x.z;
        matrix_current.m[4] = up.x;
        matrix_current.m[5] = up.y;
        matrix_current.m[6] = up.z;
        matrix_current.m[8] = z.x;
        matrix_current.m[9] = z.y;
        matrix_current.m[10] = z.z;
        floats3_copy(&matrix_current.m[12], &position.x);
        break;
    }
    case MESH_KIND_JOINT:
        if (node->shown) {
            matrix_load_at(unit->matrices, unit->position);
            node_joint_place(unit, node, unit->alpha);
        }
        break;
    case MESH_KIND_COMMAND: {
        PartTreeEntry *entry = model_tree_entry(unit->model, part);
        matrix_translate(model_mesh(unit->model, part)->offset);
        if (node->shown) {
            node_command_step(unit, node);
        }
        if (entry) {
            for (int i = 0; i < entry->child_count; i++) {
                unit_child_node_place(unit, entry->children[i]);
            }
        }
        break;
    }
    }
    if (node->shown) {
        // @bug memory: queued draws dereference a null matrix if the pool is
        // full
        node->matrix = matrix_pool_add(&matrix_current);
        float alpha = unit->alpha;
        node->alpha =
            alpha_fades_apply(&node->alpha_fades, &node->fade_level) * alpha;
        if (node->mesh->keeps_inverse) {
            // @bug memory: a full matrix pool makes this a null write
            node->inverse = matrix_pool_add(0);
            matrix_inverse_rigid(node->inverse, &matrix_current);
        }
        // @bug logic: resetting scale to 1 leaves a stale culling scale, as in
        // unit_part_node_place
        if (*(int *)&unit->scale != SCALE_ONE_BITS) {
            node->scale = unit->scale;
            node_queue_normalize_normals(node);
        }
        if (node->cloths) {
            node_cloth_vertices_keep(node);
        }
    }
    matrix_pop(1);
}

void frame_task_step(void)
{
    alpha_fades_running = !world_paused;
    if (world_paused) {
        return;
    }
    units_morph_springs_step();
    morphs_step();
    effect_systems_step();
    for (int i = 0; i < STAGES; i++) {
        stage_nodes_step(&stages[i]);
    }
    for (int i = 0; i < UNITS; i++) {
        if (units[i].family != UNIT_NO_FAMILY &&
            units[i].family == UNIT_CHARACTER) {
            unit_routines_run(&units[i]);
        }
    }
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        int count = unit_part_count(unit);
        if (count) {
            unit_model_light(i);
            for (int j = 0; j < count; j++) {
                if (unit->part_used[j]) {
                    unit_part_node_step(unit, j);
                }
            }
        }
    }
}

void stage_nodes_step(Stage *stage)
{
    if (stage->used != 1) {
        return;
    }
    for (int i = 0; i < stage->count; i++) {
        StagePiece *piece = &stage->pieces[i];
        if (piece->used && piece->shown) {
            ModelNode *node = piece->node;
            if (node->shown) {
                if (node->animations) {
                    texture_animations_tick(node->animations);
                }
                stage_node_light(stage, node);
            }
        }
    }
}

void unit_part_node_step(Unit *unit, int index)
{
    ModelNode *node = unit->part_nodes[index];
    PartTreeEntry *entry =
        model_tree_entry_inline(unit->model, unit->part_entries[index]);
    if (node->shown) {
        if (node->animations) {
            texture_animations_tick(node->animations);
        }
        if (node->cloths) {
            node_cloths_step(unit, node);
        }
    }
    if (entry) {
        for (int i = 0; i < entry->child_count; i++) {
            unit_child_node_step(unit, entry->children[i]);
        }
    }
}

// update command nodes after their children
void unit_child_node_step(Unit *unit, int part)
{
    Model *model = unit->model;
    int kind = model_mesh(model, part)->kind;
    if (kind == MESH_KIND_PLACED_PART || kind == MESH_KIND_PART) {
        return;
    }
    ModelNode *node = model_node_first(model, part);
    if (kind == MESH_KIND_COMMAND) {
        PartTreeEntry *entry = model_tree_entry(model, part);
        if (entry) {
            for (int i = 0; i < entry->child_count; i++) {
                unit_child_node_step(unit, entry->children[i]);
            }
        }
    }
    for (; node; node = node->next_of_mesh) {
        if (node->shown) {
            if (node->animations) {
                texture_animations_tick(node->animations);
            }
            if (node->cloths) {
                node_cloths_step(unit, node);
            }
        }
    }
}

void frame_task_queue(void)
{
    if (steps_left().count) {
        return;
    }
    stage_dispatch_draw();
    for (int i = 0; i < STAGES; i++) {
        stage_nodes_queue(&stages[i]);
    }
    focus_shadow_begin();
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        int count = unit_part_count(unit);
        if (count && unit->alpha > 0.0F) {
            for (int part = 0; part < count; part++) {
                if (unit->part_used[part]) {
                    unit_part_node_queue(unit, part);
                }
            }
        }
    }
    focus_shadow_end();
    shadow_receivers_queue();
    effect_systems_queue();
    effect_systems_queue_late();
}

void stage_nodes_queue(Stage *stage)
{
    if (!stage->model || !stage->model->nodes.made || stage->used != 1) {
        return;
    }
    for (int i = 0; i < stage->count; i++) {
        StagePiece *piece = &stage->pieces[i];
        if (piece->used && piece->shown) {
            ModelNode *node = piece->node;
            if (node->shown) {
                texture_animations_queue(&node->states, node->animations);
                node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
            }
        }
    }
}

void unit_part_node_queue(Unit *unit, int index)
{
    int part = unit->part_entries[index];
    ModelNode *node = unit->part_nodes[index];
    Model *model = unit->model;
    int kind = model_mesh(model, part)->kind;
    PartTreeEntry *entry = model_tree_entry_inline(model, part);
    if (unit->family == UNIT_CHARACTER) {
        shadow_volume_light_set(unit);
    }
    if (node->shown) {
        texture_animations_queue(&node->states, node->animations);
        if (kind == MESH_KIND_PLACED_PART || kind == MESH_KIND_PART) {
            node->states = node_morphs_queue(node, node->states);
            node_mesh_queue(unit->model, node, DRAW_GROUP_FRAME);
        }
    }
    if (entry) {
        for (int i = 0; i < entry->child_count; i++) {
            unit_child_node_queue(unit, part, entry->children[i]);
        }
    }
}

// only shadow_volume_queue receives the parent mesh, and it ignores it
void unit_child_node_queue(Unit *unit, int parent, int part)
{
    Model *model = unit->model;
    ModelNode *node = model_node_first(model, part);
    switch (model_mesh(model, part)->kind) {
    case MESH_KIND_FOCUS_SHADOW:
        if (node->shown) {
            focus_shadow_part_draw(unit, node);
        }
        break;
    case MESH_KIND_SHADOW_VOLUME:
        if (node->shown && unit->casts_shadow) {
            shadow_volume_queue(unit, node, parent);
        }
        break;
    case MESH_KIND_JOINT:
        if (node->shown) {
            node_mesh_queue(model, node, DRAW_GROUP_FRAME);
        }
        break;
    case MESH_KIND_COMMAND: {
        PartTreeEntry *entry = model_tree_entry(model, part);
        if (node->shown) {
            node_command_queue(unit, node);
        }
        if (entry) {
            for (int i = 0; i < entry->child_count; i++) {
                unit_child_node_queue(unit, part, entry->children[i]);
            }
        }
        break;
    }
    }
}
