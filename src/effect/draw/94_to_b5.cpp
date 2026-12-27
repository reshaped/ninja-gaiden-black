// the draws of EFFECT_DOKU_AURA, EFFECT_KATANA_SWELL, EFFECT_ZANBA and
// EFFECT_BOKU

#include <math.h>
#include "camera/view.h"
#include "character/query.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "screen/spin.h"
#include "stage/ids.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define MATRIX_SCALE_BY_ROWS(vector_)                                          \
    do {                                                                       \
        const Vector *scale = (vector_);                                       \
        float *y = matrix_current.m + MATRIX_ROW_Y;                            \
        float *x = matrix_current.m + MATRIX_ROW_X;                            \
        float *z = matrix_current.m + MATRIX_ROW_Z;                            \
        int i = 0;                                                             \
        while (i < 3) {                                                        \
            *x *= scale->x;                                                    \
            *y *= scale->y;                                                    \
            *z *= scale->z;                                                    \
            x++;                                                               \
            y++;                                                               \
            z++;                                                               \
            i++;                                                               \
        }                                                                      \
    } while (0)

void effect_boku_burst_draw(Effect *effect);

void effect_doku_aura_draw(Effect *effect)
{
    Unit *unit = effect->unit;
    Vector offset = {0.0F, 0.15F, 0.05F, 0.0F}; // in the space of part 1
    short meshes[] = {0x53, 0x54, 0x55, 0x56};
    float alpha = unit->alpha;
    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 1]);
    Vector point;
    point_transform_inline(&point.x, &offset.x, &matrix_current);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    matrix.m[12] = point.x;
    matrix.m[13] = point.y;
    matrix.m[14] = point.z;
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
            mesh_queue(effect->model, node->states, meshes[i], &matrix, alpha,
                       DRAW_GROUP_FRAME);
        }
    }
}

// the item model needs all four mesh nodes. the first pair turns about y to
// face the camera. the second pair spins
void effect_katana_swell_draw(Effect *effect)
{
    short meshes[4];
    ModelNode *nodes[4];
    switch (effect->unit->kind) {
    case ITEM_SABER:
    case ITEM_SSABE:
    case ITEM_E_SABER:
    case ITEM_E_SSABE:
        meshes[0] = 0xe;
        meshes[1] = 0xf;
        meshes[2] = 0x10;
        meshes[3] = 0x11;
        break;
    case ITEM_KATANA:
    case ITEM_SKATA:
    case ITEM_E_KATA:
    case ITEM_E_SKATA:
        meshes[0] = 0xd;
        meshes[1] = 0xe;
        meshes[2] = 0xf;
        meshes[3] = 0x10;
        break;
    }
    int i;
    for (i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
        nodes[i] = node;
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    int tilt;
    int turn;
    Vector toward;
    camera_facing(&effect->position, &toward, &tilt, &turn);
    // @hack redundant: a direction across the normal, which nothing reads
    Vector across;
    vector_cross_inline(&across, &axis_y, &effect->katana_swell.carrier_normal);
    vector_normalize(&across, &across);
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix facing;
    matrix_current_get(&facing);
    __declspec(align(16)) Matrix matrix;

    matrix_scale_by(&effect->katana_swell.facing_scale.x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, nodes[0]->states, meshes[0], &matrix,
               effect->katana_swell.facing_scale.w, DRAW_GROUP_FRAME);

    // @hack redundant: rebuild the matrix already computed for meshes[0]
    matrix_load(&facing);
    matrix_scale_by(&effect->katana_swell.facing_scale.x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, nodes[1]->states, meshes[1], &matrix,
               effect->katana_swell.facing_scale.w, DRAW_GROUP_FRAME);

    matrix_load_base();
    float first_radians = effect->katana_swell.first_spin;
    matrix_rotate_y_radians(first_radians);
    matrix_move(&effect->position.x);
    float *m = matrix_current.m;
    for (i = 0; i < 3; i++, m++) {
        m[MATRIX_ROW_X] *= effect->katana_swell.spin_scale.x;
        m[MATRIX_ROW_Y] *= effect->katana_swell.spin_scale.y;
        m[MATRIX_ROW_Z] *= effect->katana_swell.spin_scale.z;
    }
    matrix_current_get(&matrix);
    mesh_queue(effect->model, nodes[2]->states, meshes[2], &matrix,
               effect->katana_swell.spin_scale.w, DRAW_GROUP_FRAME);

    matrix_load_base();
    float second_radians = effect->katana_swell.second_spin;
    matrix_rotate_y_radians(second_radians);
    matrix_move(&effect->position.x);
    matrix_scale_by(&effect->katana_swell.spin_scale.x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, nodes[3]->states, meshes[3], &matrix,
               effect->katana_swell.spin_scale.w, DRAW_GROUP_FRAME);
}

#define EFFECT_ZANBA_COPIES 11
// how far apart the copies stand along the pass's z axis
#define EFFECT_ZANBA_COPY_STEP 0.5F

// every mesh needs a node. during the last EFFECT_ZANBA_LAST_STEPS steps, each
// successive mesh in fading loses another 1/35 of scale.w
void effect_zanba_draw(Effect *effect)
{
    short fading[] = {0x15, 0x14, 0x13, 0x12, 0x11, 0x10, 0xf};
    short steady[] = {0x16, 0x17, 0x18, 0x19, 0x1a};
    float turns[3] = {0.0F, -TURN_RADIANS / 16, TURN_RADIANS / 16};
    // @hack spelling: these blocks expand
    // node_texture_animations_tick_and_queue inline
    for (unsigned int i = 0; i < sizeof fading / sizeof fading[0]; i++) {
        ModelNode *node = model_node_find_inline(effect->model, fading[i]);
        if (node) {
            if (node->animations && !world_paused) {
                texture_animations_tick(node->animations);
            }
            texture_animations_queue(&node->states, node->animations);
        }
    }
    int counter;
    for (counter = 0; counter < sizeof steady / sizeof steady[0]; counter++) {
        ModelNode *node =
            model_node_find_inline(effect->model, steady[counter]);
        if (node) {
            if (node->animations && !world_paused) {
                texture_animations_tick(node->animations);
            }
            texture_animations_queue(&node->states, node->animations);
        }
    }
    ModelNode *node = model_node_find_inline(effect->model, 0x1b);
    if (node) {
        if (node->animations && !world_paused) {
            texture_animations_tick(node->animations);
        }
        texture_animations_queue(&node->states, node->animations);
    }
    int passes;
    switch (effect->zanba_words.carrier_motion) {
    case EFFECT_ZANBA_MOTION_ONCE:
        passes = 1;
        break;
    case EFFECT_ZANBA_MOTION_THREE_TIMES:
        passes = 3;
        break;
    default:
        passes = 0;
        break;
    }
    __declspec(align(16)) Matrix placed;
    __declspec(align(16)) Matrix matrix;
    for (counter = 0; counter < passes; counter++) {
        matrix_load_at(effect->other->matrices,
                       &effect->zanba.pass_points[counter].x);
        matrix_current_get(&placed);
        // @hack redundant: both loops rebuild the same matrix and find each
        // node again
        for (int j = 0; j < sizeof fading / sizeof fading[0]; j++) {
            const float &base = effect->zanba.scale.w;
            float alpha = base;
            if (effect->age > effect->life - EFFECT_ZANBA_LAST_STEPS) {
                alpha =
                    base - ((effect->zanba.scale.w * (1.0F / 7.0F)) * 0.2F) * j;
                if (alpha > 1.0F) {
                    alpha = 1.0F;
                } else if (alpha < 0.0F) {
                    alpha = 0.0F;
                }
            }
            matrix_load(&placed);
            float angle = turns[counter];
            matrix_rotate_y_radians(angle);
            matrix_scale_by(&effect->zanba.scale.x);
            matrix_current_get(&matrix);
            Model *model = effect->model;
            mesh_queue(model, model_node_find_inline(model, fading[j])->states,
                       fading[j], &matrix, alpha, DRAW_GROUP_FRAME);
        }
        for (unsigned int j = 0; j < sizeof steady / sizeof steady[0]; j++) {
            matrix_load(&placed);
            float angle = turns[counter];
            matrix_rotate_y_radians(angle);
            matrix_scale_by(&effect->zanba.scale.x);
            matrix_current_get(&matrix);
            Model *model = effect->model;
            mesh_queue(model, model_node_find_inline(model, steady[j])->states,
                       steady[j], &matrix, effect->zanba.scale.w,
                       DRAW_GROUP_FRAME);
        }
        for (int j = 0; j < EFFECT_ZANBA_COPIES; j++) {
            Vector grown = {j * 0.045F, j * 0.045F, 0.0F};
            matrix_load(&placed);
            float angle = turns[counter];
            // @hack redundant: the same turn and node lookup for each copy
            float c = cosf(angle);
            float s = sinf(angle);
            float x = matrix_current.m[8];
            float y = matrix_current.m[9];
            float z = matrix_current.m[10];
            matrix_current.m[8] = (matrix_current.m[0] * s) + (x * c);
            matrix_current.m[9] = (matrix_current.m[1] * s) + (y * c);
            matrix_current.m[10] = ((matrix_current.m[2] * s)) + (z * c);
            matrix_current.m[0] = ((-s) * x) + (matrix_current.m[0] * c);
            matrix_current.m[1] = ((-s) * y) + (matrix_current.m[1] * c);
            matrix_current.m[2] = ((-s) * z) + (matrix_current.m[2] * c);
            matrix_translate_xyz(0.0F, 0.0F, (j + 1) * EFFECT_ZANBA_COPY_STEP);
            vector_add(&grown, &effect->zanba.scale, &grown);
            matrix_scale_by(&grown.x);
            matrix_current_get(&matrix);
            Model *model = effect->model;
            mesh_queue(model, model_node_find_inline(model, 0x1b)->states, 0x1b,
                       &matrix, effect->zanba.scale.w, DRAW_GROUP_FRAME);
        }
    }
}

// with no screen spin, the glow of low health also goes into screen buffer 1
void effect_boku_draw(Effect *effect)
{
    switch (effect->boku_words.state) {
    case EFFECT_BOKU_BURST:
        effect_boku_burst_draw(effect);
        break;
    case EFFECT_BOKU_LOW_HEALTH: {
        float alpha = effect->unit->alpha * 0.2F;
        if (effect->unit->shown != 1 || !effect->boku_words.low_health) {
            break;
        }
        if (effect->unit->kind == ITEM_BOKUX ||
            effect->unit->kind == ITEM_E_BOKUX) {
            effect_boku_low_health_draw(effect);
        }
        // @hack redundant: low_health tested again
        if (!effect->boku_words.low_health) {
            break;
        }
        if (effect->unit->kind != ITEM_BOKU &&
            effect->unit->kind != ITEM_E_BOKU) {
            break;
        }
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        // @hack link: calls matrix_product directly. matrix_multiply expresses
        // this step, but the link would call it out of line here
        matrix_product(&matrix_current,
                       &effect->unit->matrices[UNIT_OWN_MATRICES + 0],
                       &matrix_current);
        // @hack redundant: a scale by 1
        matrix_scale(1.0F, 1.0F, 1.0F);
        __declspec(align(16)) Matrix matrix;
        matrix_current_get(&matrix);
        mesh_queue(effect->unit->model, 0, 0x13, &matrix, alpha,
                   DRAW_GROUP_FRAME);
        if (screen_spin_ticks < 0) {
            mesh_queue(effect->unit->model, 0, 0x13, &matrix, alpha,
                       DRAW_GROUP_BUFFER);
        }
        break;
    }
    default:
        effect_release(effect);
        break;
    }
}

// the model must have nodes of meshes 0x14 to 0x19 and 0x1c
void effect_boku_burst_draw(Effect *effect)
{
    short meshes[] = {0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1c, 0x1e};
    const short *mesh = meshes;
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0];
         i++, mesh++) {
        ModelNode *node = model_node_find_inline(effect->model, *mesh);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    // @hack redundant: the nodes found again after the loop
    ModelNode *node_14 = model_node_find_inline(effect->model, 0x14);
    ModelNode *node_15 = model_node_find_inline(effect->model, 0x15);
    ModelNode *node_16 = model_node_find_inline(effect->model, 0x16);
    ModelNode *node_17 = model_node_find_inline(effect->model, 0x17);
    ModelNode *node_18 = model_node_find_inline(effect->model, 0x18);
    ModelNode *node_19 = model_node_find_inline(effect->model, 0x19);
    ModelNode *node_1c = model_node_find_inline(effect->model, 0x1c);
    // align ground's y axis with the surface normal under other and offset the
    // origin 0.2 along that normal from the effect
    Vector normal;
    unit_ground_normals_get(0, &normal.x, effect->other - units);
    Vector turn_axis;
    vector_cross_inline(&turn_axis, &axis_y, &normal);
    vector_normalize(&turn_axis, &turn_axis);
    Vector reach;
    vector_set_length(&reach, &normal, 0.2F);
    Vector at;
    vector_add(&at, &reach, &effect->position);
    matrix_load_base();
    matrix_move(&at.x);
    float lean = angle_radians(vector_angle_units(&axis_y, &normal));
    matrix_rotate_axis_in(&matrix_current, &turn_axis.x, sin(lean), cos(lean));
    __declspec(align(16)) Matrix ground;
    matrix_current_get(&ground);
    __declspec(align(16)) Matrix matrix;

    // @hack redundant: alpha reloaded even for meshes that share it
    float alpha = effect->boku.ground_alpha;
    matrix_load(&ground);
    MATRIX_SCALE_BY_ROWS(&effect->boku.ground_scale);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x1a, &matrix, alpha, DRAW_GROUP_FRAME);
    if (effect->age < EFFECT_BOKU_BURST_EARLY_STEPS) {
        alpha = effect->boku.early_ground_alpha;
        matrix_load(&ground);
        matrix_rotate_x_radians(QUARTER_TURN_RADIANS);
        matrix_rotate_z_radians(effect->boku.early_ground_turns.x);
        matrix_scale_by(&effect->boku.early_ground_scale.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0x1f, &matrix, alpha, DRAW_GROUP_FRAME);
        alpha = effect->boku.early_ground_alpha;
        matrix_load(&ground);
        matrix_rotate_x_radians(QUARTER_TURN_RADIANS);
        matrix_rotate_z_radians(effect->boku.early_ground_turns.y);
        MATRIX_SCALE_BY_ROWS(&effect->boku.early_ground_scale);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0x1f, &matrix, alpha, DRAW_GROUP_FRAME);
    }
    alpha = effect->boku.wide_ground_alpha;
    Vector wide;
    wide.x = effect->boku.ground_scale.x * 2.5F;
    wide.y = effect->boku.ground_scale.z * 2.5F;
    wide.z = 1.0F;
    matrix_load(&ground);
    matrix_rotate_x_radians(QUARTER_TURN_RADIANS);
    matrix_scale_by(&wide.x);
    matrix_current_get(&matrix);
    Model *model = effect->model;
    mesh_queue(model, 0, 0x1d, &matrix, alpha, DRAW_GROUP_FRAME);
    if (effect->age <= EFFECT_BOKU_BURST_LATE_AGE) {
        return;
    }

    alpha = effect->boku.pair_alpha;
    matrix_load(&ground);
    matrix_scale_by(&effect->boku.pair_scale_x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, node_19->states, 0x19, &matrix, alpha,
               DRAW_GROUP_FRAME);
    matrix_load(&ground);
    matrix_rotate_y_radians(HALF_TURN_RADIANS);
    matrix_scale_by(&effect->boku.pair_scale_x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, node_19->states, 0x19, &matrix, alpha,
               DRAW_GROUP_FRAME);
    alpha = effect->boku.pair_alpha;
    matrix_load(&ground);
    matrix_scale(1.0F, 4.0F, 1.0F);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, node_19->states, 0x19, &matrix, alpha,
               DRAW_GROUP_FRAME);
    matrix_load(&ground);
    matrix_rotate_y_radians(HALF_TURN_RADIANS);
    matrix_scale(1.0F, 4.0F, 1.0F);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, node_19->states, 0x19, &matrix, alpha,
               DRAW_GROUP_FRAME);

    Vector above;
    vector_copy3(&above, &effect->position);
    above.y += 0.2F;
    float scale_x, scale_y, scale_z;
    scale_x = effect->boku.upright_scale * 2.0F;
    scale_y = effect->boku.upright_scale * 4.5F;
    scale_z = effect->boku.upright_scale * 2.0F;
    alpha = effect->boku.upright_alpha;
    Camera *view = &camera;
    matrix_load_base();
    matrix_rotate_y(view->angle_y);
    matrix_move(&above.x);
    matrix_scale(scale_x, scale_y, scale_z);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x1b, &matrix, alpha, DRAW_GROUP_FRAME);
    // @hack redundant: rebuild the matrix already computed for mesh 0x1b
    scale_x = effect->boku.upright_scale * 2.0F;
    scale_y = effect->boku.upright_scale * 4.5F;
    scale_z = effect->boku.upright_scale * 2.0F;
    alpha = effect->boku.upright_alpha;
    matrix_load_base();
    matrix_rotate_y(view->angle_y);
    matrix_move(&above.x);
    matrix_scale(scale_x, scale_y, scale_z);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, node_1c->states, 0x1c, &matrix, alpha,
               DRAW_GROUP_FRAME);
    alpha = effect->boku.upright_alpha;
    scale_x = effect->boku.upright_scale;
    scale_y = effect->boku.upright_scale;
    scale_z = effect->boku.upright_scale;
    matrix_load_base();
    matrix_move(&above.x);
    matrix_scale(scale_x, scale_y, scale_z);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, node_15->states, 0x15, &matrix, alpha,
               DRAW_GROUP_FRAME);
    if (units[0].stage == STG_MAKAI_21) {
        return;
    }
    // @hack redundant: the matrix of 0x15 made again for 0x14 and 0x16
    alpha = effect->boku.upright_alpha;
    matrix_load_base();
    matrix_move(&above.x);
    matrix_scale(scale_x, scale_y, scale_z);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, node_14->states, 0x14, &matrix, alpha,
               DRAW_GROUP_FRAME);
    alpha = effect->boku.upright_alpha;
    matrix_load_base();
    matrix_move(&above.x);
    matrix_scale(scale_x, scale_y, scale_z);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, node_16->states, 0x16, &matrix, alpha,
               DRAW_GROUP_FRAME);

    alpha = effect->boku.upright_alpha;
    scale_x = effect->boku.upright_widths.x * effect->boku.upright_scale;
    scale_y = effect->boku.upright_scale * 1.5F;
    scale_z = effect->boku.upright_widths.x * effect->boku.upright_scale;
    matrix_load_base();
    matrix_move(&above.x);
    matrix_rotate_y_radians(effect->boku.upright_turns.x);
    matrix_scale(scale_x, scale_y, scale_z);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, node_17->states, 0x17, &matrix, alpha,
               DRAW_GROUP_FRAME);
    alpha = effect->boku.upright_alpha;
    scale_x = effect->boku.upright_widths.y * effect->boku.upright_scale;
    scale_y = effect->boku.upright_scale * 1.5F;
    scale_z = effect->boku.upright_widths.y * effect->boku.upright_scale;
    matrix_load_base();
    matrix_move(&above.x);
    matrix_rotate_y_radians(effect->boku.upright_turns.y);
    matrix_scale(scale_x, scale_y, scale_z);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, node_18->states, 0x18, &matrix, alpha,
               DRAW_GROUP_FRAME);
    alpha = effect->boku.upright_alpha;
    scale_x = effect->boku.upright_widths.z * effect->boku.upright_scale;
    scale_y = effect->boku.upright_scale * 1.5F;
    scale_z = effect->boku.upright_widths.z * effect->boku.upright_scale;
    matrix_load_base();
    matrix_move(&above.x);
    matrix_rotate_y_radians(effect->boku.upright_turns.z);
    matrix_scale(scale_x, scale_y, scale_z);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, node_17->states, 0x17, &matrix, alpha,
               DRAW_GROUP_FRAME);
    alpha = effect->boku.upright_alpha;
    scale_x = effect->boku.upright_widths.w * effect->boku.upright_scale;
    scale_y = effect->boku.upright_scale * 1.5F;
    scale_z = effect->boku.upright_widths.w * effect->boku.upright_scale;
    matrix_load_base();
    matrix_move(&above.x);
    matrix_rotate_y_radians(effect->boku.upright_turns.w);
    matrix_scale(scale_x, scale_y, scale_z);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, node_18->states, 0x18, &matrix, alpha,
               DRAW_GROUP_FRAME);
}
