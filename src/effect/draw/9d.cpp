// the draw of EFFECT_WEAPON_OVERLAY

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "screen/spin.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// the turn about z, in radians, of the flail's meshes at its part 0
#define EFFECT_WEAPON_OVERLAY_FLAIL_TILT (-0.21F)

// the effect's unit is the item that other carried in slot 0 at the start
void effect_weapon_overlay_draw(Effect *effect)
{
    float alpha = effect->unit->alpha * effect->fade;
    __declspec(align(16)) Matrix matrix;
    switch (effect->unit->kind) {
    case ITEM_DO_SW:
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 0]);
        matrix_current_get(&matrix);
        mesh_queue(effect->unit->model, 0, effect->frame, &matrix, alpha,
                   DRAW_GROUP_FRAME);
        break;
    case ITEM_S_SPR: {
        short meshes[] = {2, 3, 4, 5, 6};
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 0]);
        matrix_current_get(&matrix);
        for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
            ModelNode *node = model_node_find(effect->model, meshes[i]);
            if (node) {
                // @hack link: this case and the yoto and rod cases write out
                // node_texture_animations_tick_and_queue. a call here would
                // give the helper a body of its own
                if (node->animations && !world_paused) {
                    texture_animations_tick(node->animations);
                }
                texture_animations_queue(&node->states, node->animations);
                mesh_queue(effect->unit->model, node->states, meshes[i],
                           &matrix, alpha, DRAW_GROUP_FRAME);
            }
        }
        break;
    }
    // @bug memory: a part node's matrix is null where matrix_pool was spent as
    // the part was placed. matrix_load reads through it here
    case ITEM_NCHAK:
    case ITEM_E_NCHAK:
        matrix_load(effect->unit->part_nodes[1]->matrix);
        matrix_scale_by(&effect->weapon_overlay.scale.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->unit->model, 0, effect->frame, &matrix, alpha,
                   DRAW_GROUP_FRAME);
        matrix_load(effect->unit->part_nodes[1]->matrix);
        matrix_rotate_y_radians(HALF_TURN_RADIANS);
        matrix_scale_by(&effect->weapon_overlay.scale.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->unit->model, 0, 9, &matrix, alpha, DRAW_GROUP_FRAME);
        matrix_load(effect->unit->part_nodes[0]->matrix);
        matrix_rotate_y_radians(HALF_TURN_RADIANS);
        matrix_scale_by(&effect->weapon_overlay.scale.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->unit->model, 0, effect->frame, &matrix, alpha,
                   DRAW_GROUP_FRAME);
        matrix_load(effect->unit->part_nodes[0]->matrix);
        matrix_scale_by(&effect->weapon_overlay.scale.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->unit->model, 0, 9, &matrix, alpha, DRAW_GROUP_FRAME);
        break;
    case ITEM_SABER:
    case ITEM_E_SABER:
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_current_get(&matrix);
        mesh_queue(effect->unit->model, 0, 0xd, &matrix, alpha,
                   DRAW_GROUP_FRAME);
        break;
    // @hack redundant: this repeats the case above. one case could take all
    // four labels
    case ITEM_SSABE:
    case ITEM_E_SSABE:
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_current_get(&matrix);
        mesh_queue(effect->unit->model, 0, 0xd, &matrix, alpha,
                   DRAW_GROUP_FRAME);
        break;
    case ITEM_BOKU:
    case ITEM_E_BOKU:
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_scale_by(&effect->weapon_overlay.scale.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->unit->model, 0, 0x13, &matrix, alpha,
                   DRAW_GROUP_FRAME);
        // a running screen spin feeds its trail back through screen buffer 1
        if (screen_spin_ticks >= 0) {
            mesh_queue(effect->unit->model, 0, 0x13, &matrix, alpha,
                       DRAW_GROUP_BUFFER);
        }
        break;
    case ITEM_BOKUX:
    case ITEM_E_BOKUX: {
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 0]);
        matrix_current_get(&matrix);
        float half_alpha = alpha * 0.5F;
        mesh_queue(effect->unit->model, 0, 0x13, &matrix, half_alpha,
                   DRAW_GROUP_FRAME);
        mesh_queue(effect->unit->model, 0, 0x13, &matrix, half_alpha,
                   DRAW_GROUP_BUFFER);
        break;
    }
    case ITEM_ZANBA:
    case ITEM_E_ZANBA:
    case ITEM_E_ZANBA2:
    case ITEM_E_ZANBA3: {
        // @hack redundant: scaled and toward, which nothing reads
        Vector scaled;
        vector_scale(&scaled, &effect->weapon_overlay.scale, 0.8F);
        Vector toward;
        vector_subtract(&toward, &camera.position, &effect->unit->positions[0]);
        vector_set_length(&toward, &toward, 0.1F);
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_rotate_z_radians(HALF_TURN_RADIANS);
        matrix_current_get(&matrix);
        mesh_queue(effect->unit->model, 0, 3, &matrix, alpha * 0.2F,
                   DRAW_GROUP_FRAME);
        break;
    }
    case ITEM_HAMMER:
    case ITEM_E_HAMMER:
    case ITEM_E_HAMMER2:
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_current_get(&matrix);
        mesh_queue(effect->unit->model, 0, 0xd, &matrix, alpha * 0.2F,
                   DRAW_GROUP_FRAME);
        break;
    case ITEM_FLAIL:
    case ITEM_E_FLAIL:
    case ITEM_E_FLAIL2: {
        Vector ahead = {0.0F, 0.0F, 0.05F, 0.0F};
        Vector behind = {0.0F, 0.0F, -0.05F, 0.0F};
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 1]);
        matrix_translate(&behind.x);
        matrix_current_get(&matrix);
        ModelNode *node = model_node_find(effect->model, 9);
        if (node) {
            mesh_queue(effect->unit->model, node->states, 9, &matrix, alpha,
                       DRAW_GROUP_FRAME);
        }
        node = model_node_find(effect->model, 0xa);
        if (node) {
            mesh_queue(effect->unit->model, node->states, 0xa, &matrix, alpha,
                       DRAW_GROUP_FRAME);
        }
        // @hack redundant: the matrix built again for mesh 8, here and below
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 1]);
        matrix_translate(&behind.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->unit->model, 0, 8, &matrix, alpha, DRAW_GROUP_FRAME);
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 0]);
        matrix_translate(&ahead.x);
        matrix_rotate_x_radians(HALF_TURN_RADIANS);
        matrix_rotate_z_radians(EFFECT_WEAPON_OVERLAY_FLAIL_TILT);
        matrix_current_get(&matrix);
        node = model_node_find(effect->model, 9);
        if (node) {
            mesh_queue(effect->unit->model, node->states, 9, &matrix, alpha,
                       DRAW_GROUP_FRAME);
        }
        node = model_node_find(effect->model, 0xa);
        if (node) {
            mesh_queue(effect->unit->model, node->states, 0xa, &matrix, alpha,
                       DRAW_GROUP_FRAME);
        }
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 0]);
        matrix_translate(&ahead.x);
        matrix_rotate_x_radians(HALF_TURN_RADIANS);
        matrix_rotate_z_radians(EFFECT_WEAPON_OVERLAY_FLAIL_TILT);
        matrix_current_get(&matrix);
        mesh_queue(effect->unit->model, 0, 8, &matrix, alpha, DRAW_GROUP_FRAME);
        break;
    }
    case ITEM_YOTO:
    case ITEM_E_YOTO:
    case ITEM_YOTO_1:
    case ITEM_YOTO_3: {
        short meshes[] = {4, 5, 7, 8, 9, 0xa, 0xb, 0xc, 0xd, 0xe, 0xf, 0x10};
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 0]);
        matrix_current_get(&matrix);
        for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
            ModelNode *node = model_node_find(effect->model, meshes[i]);
            if (node) {
                if (node->animations && !world_paused) {
                    texture_animations_tick(node->animations);
                }
                texture_animations_queue(&node->states, node->animations);
                mesh_queue(effect->unit->model, node->states, meshes[i],
                           &matrix, alpha, DRAW_GROUP_FRAME);
            }
        }
        mesh_queue(effect->unit->model, 0, 6, &matrix, alpha, DRAW_GROUP_FRAME);
        break;
    }
    case ITEM_ROD:
    case ITEM_ROD2:
    case ITEM_ROD3:
    case ITEM_E_ROD:
    case ITEM_E_ROD2:
    case ITEM_E_ROD3: {
        short meshes[] = {8, 9, 0xa, 0xb, 0xc, 0xd, 0xe};
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 0]);
        matrix_rotate_z(ANGLE_QUARTER_TURN);
        matrix_current_get(&matrix);
        for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
            ModelNode *node = model_node_find(effect->model, meshes[i]);
            if (node) {
                if (node->animations && !world_paused) {
                    texture_animations_tick(node->animations);
                }
                texture_animations_queue(&node->states, node->animations);
                mesh_queue(effect->unit->model, node->states, meshes[i],
                           &matrix, alpha, DRAW_GROUP_FRAME);
            }
        }
        break;
    }
    }
}
