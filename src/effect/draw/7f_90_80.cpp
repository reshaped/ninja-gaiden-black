// draw functions for EFFECT_DEFEAT and kind 0x80, which use the second model of
// the unit, and for EFFECT_KAGE_PUFFS, which uses the first

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "file/loaded.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/distortion.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "stage/ids.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "effect/draw/7f_90_80/values.inc"

// mesh 0xb8 draws from this age. past it meshes 1 and 4 and the flattened
// copies fade
#define EFFECT_80_WHIRL_FADE_AGE 15
#define EFFECT_80_WHIRL_MESH_B8_FADE_STEPS 16

void effect_defeat_shapes_draw(Effect *effect);
void effect_defeat_mesh_runs_draw(Effect *effect);
void effect_defeat_spatter_draw(Effect *effect);
void effect_80_whirl_draw(Effect *effect);
void effect_80_whirl_mist_mimic_draw(Effect *effect);
void effect_80_ripple_draw(Effect *effect);

static inline int angle_from_degrees_copied(float degrees)
{
    float units = degrees;
    units *= ANGLE_TURN;
    units *= 1.0F / TURN_DEGREES;
    return (int)units & (ANGLE_TURN - 1);
}

// how far each of the whirl's copies of meshes 2 and 3 moves along its own y
// axis. on a CHAR_MIST or a CHAR_MIMIC they drop by 1 straight down instead
float effect_80_whirl_drop = EFFECT_80_WHIRL_DROP_INITIAL;

// defeat draws queue no meshes. shapes, mesh runs and spatter mark model nodes
// for subtractive blending this frame. flakes do nothing
void effect_defeat_draw(Effect *effect)
{
    // @hack redundant: the last case returns, as falling through would
    switch (effect->variant) {
    case EFFECT_DEFEAT_SHAPES:
        effect_defeat_shapes_draw(effect);
        break;
    case EFFECT_DEFEAT_MESH_RUNS:
        effect_defeat_mesh_runs_draw(effect);
        break;
    case EFFECT_DEFEAT_SPATTER:
        effect_defeat_spatter_draw(effect);
        break;
    case EFFECT_DEFEAT_FLAKES:
        return;
    }
}

void effect_defeat_shapes_draw(Effect *effect)
{
    model_node_subtractive_queue(effect->model, 8);
    model_node_subtractive_queue(effect->model, 0xe);
    model_node_subtractive_queue(effect->model, 0xd);
}

void effect_defeat_mesh_runs_draw(Effect *effect)
{
    model_node_subtractive_queue(effect->model, 0x63);
}

void effect_defeat_spatter_draw(Effect *effect)
{
    model_node_subtractive_queue(effect->model, 0x21);
}

#define EFFECT_KAGE_PUFFS_MESHES 16

// advance one camera-facing mesh per step through the sequence for this unit
// kind. CHAR_KAGE on STG_CAVE_02 has a separate sequence at fourteen times the
// scale. the family is unchecked
void effect_kage_puffs_draw(Effect *effect)
{
    if (effect->kage_puffs.alpha <= 0.0F) {
        return;
    }
    Unit *unit = effect->unit;
    short mesh;
    switch (unit->kind) {
    case CHAR_S_KAG:
        mesh = 0x1a;
        break;
    case CHAR_KAGE:
        mesh = 0x1e;
        break;
    case CHAR_KAGEX:
        mesh = 0x14;
        break;
    case CHAR_ARIO:
        mesh = 0x2b;
        break;
    default:
        effect_release(effect);
        return;
    }
    float scale = 0.3F;
    if (unit->kind == CHAR_KAGE && unit->stage == STG_CAVE_02) {
        mesh = 0x45;
        scale = 4.2F;
    }
    mesh += effect->age % EFFECT_KAGE_PUFFS_MESHES;
    int tilt;
    int turn;
    Vector toward_camera;
    camera_facing(&unit->positions[0], &toward_camera, &tilt, &turn);
    vector_set_length(&toward_camera, &toward_camera, 0.3F);
    Vector position;
    vector_add(&position, &effect->unit->positions[0], &toward_camera);
    scale = effect->kage_puffs.scale * scale;
    matrix_load_base();
    // @bug logic: start and update store z rotation in turn. drawn_turn stays
    // zero, so the mesh never rotates about z
    matrix_rotate_z_radians(effect->kage_puffs.drawn_turn);
    matrix_rotate_y(turn);
    matrix_rotate_x(tilt);
    matrix_scale(scale, scale, scale);
    matrix_move(&position.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    Model *model = effect->unit->model;
    ModelNode *node = model_node_find(model, mesh);
    if (node) {
        mesh_queue(model, node->states, mesh, &matrix, effect->kage_puffs.alpha,
                   DRAW_GROUP_FRAME);
    }
}

void effect_80_draw(Effect *effect)
{
    // @hack redundant: three variants return, as falling through would
    switch (effect->variant) {
    case EFFECT_80_WHIRL:
        if (effect->unit->kind == CHAR_MIST ||
            effect->unit->kind == CHAR_MIMIC) {
            effect_80_whirl_mist_mimic_draw(effect);
        } else {
            effect_80_whirl_draw(effect);
        }
        break;
    case EFFECT_80_FLAKES:
        return;
    case EFFECT_80_PILLAR:
        return;
    case EFFECT_80_RIPPLE:
        effect_80_ripple_draw(effect);
        break;
    case EFFECT_80_PUFFS:
        return;
    }
}

// each mesh is queued for DRAW_GROUP_FRAME and again for DRAW_GROUP_BUFFER.
// mesh 0xb8 is the effects' file's
void effect_80_whirl_draw(Effect *effect)
{
    Model *effects_model = (Model *)loaded_files[LOADED_MODEL].data;
    // @bug memory: a model with no node for one of meshes 1 to 4 or 0xb8 leaves
    // a null here, and the queues below read states through it
    ModelNode *node_4 = model_node_find_inline(effect->model, 4);
    // @hack redundant: a lookup of mesh 0, whose node nothing reads
    int mesh_0 = 0;
    model_node_find_inline(effect->model, mesh_0);
    ModelNode *node_1 = model_node_find_inline(effect->model, 1);
    ModelNode *node_2 = model_node_find_inline(effect->model, 2);
    ModelNode *node_3 = model_node_find_inline(effect->model, 3);
    ModelNode *node_b8 = model_node_find_inline(effects_model, 0xb8);
    // mesh 4 fades in over 4 steps. mesh 1 and the flattened copies start at an
    // alpha of 0.9
    float alpha_4;
    if (effect->age < 4) {
        alpha_4 = effect->age * 0.25F;
    } else if (effect->age > EFFECT_80_WHIRL_FADE_AGE) {
        alpha_4 = 1.0F - (effect->age - EFFECT_80_WHIRL_FADE_AGE) * 0.1F;
        if (alpha_4 > 1.0F) {
            alpha_4 = 1.0F;
        } else if (alpha_4 < 0.0F) {
            alpha_4 = 0.0F;
        }
    } else {
        alpha_4 = 1.0F;
    }
    // @hack redundant: the test of an age below 8, whose arm gives the 0.9 that
    // the last arm gives
    float alpha;
    if (effect->age < 8) {
        alpha = 0.9F;
    } else if (effect->age > EFFECT_80_WHIRL_FADE_AGE) {
        alpha = (1.0F - (effect->age - EFFECT_80_WHIRL_FADE_AGE) * 0.1F) * 0.9F;
        if (alpha > 0.9F) {
            alpha = 0.9F;
        } else if (alpha < 0.0F) {
            alpha = 0.0F;
        }
    } else {
        alpha = 0.9F;
    }
    Vector point;
    __declspec(align(16)) Matrix matrix;
    // four copies of mesh 4 stand about mesh 1. two grow, and two at the same
    // turns about y keep their size
    if (alpha > 0.0F) {
        point.x = effect->position.x;
        point.y = effect->position.y;
        point.z = effect->position.z;
        matrix_load_base();
        matrix_rotate_y(
            angle_from_degrees_copied(effect->kind_80_whirl.upright_copy.y));
        matrix_scale(effect->kind_80_whirl.upright_copy.w, 1.0F,
                     effect->kind_80_whirl.upright_copy.w);
        matrix_move(&point.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node_4->states, 4, &matrix, alpha_4,
                   DRAW_GROUP_FRAME);
        mesh_queue(effect->model, node_4->states, 4, &matrix, alpha_4,
                   DRAW_GROUP_BUFFER);
        point.x = effect->position.x;
        point.y = effect->position.y;
        point.z = effect->position.z;
        matrix_load_base();
        matrix_rotate_y(angle_from_degrees_copied(
            effect->kind_80_whirl.opposite_upright_copy.y));
        matrix_scale_inline(effect->kind_80_whirl.opposite_upright_copy.w, 1.0F,
                            effect->kind_80_whirl.opposite_upright_copy.w);
        matrix_move(&point.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node_4->states, 4, &matrix, alpha_4,
                   DRAW_GROUP_FRAME);
        mesh_queue(effect->model, node_4->states, 4, &matrix, alpha_4,
                   DRAW_GROUP_BUFFER);
        Vector raised;
        floats3_copy(&raised.x, &effect->position.x);
        raised.y += 0.1F;
        matrix_load_base();
        matrix_scale_inline(0.8F, 0.8F, 0.8F);
        matrix_move(&raised.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node_1->states, 1, &matrix, alpha,
                   DRAW_GROUP_FRAME);
        mesh_queue(effect->model, node_1->states, 1, &matrix, alpha,
                   DRAW_GROUP_BUFFER);
        point.x = effect->position.x;
        point.y = effect->position.y;
        point.z = effect->position.z;
        matrix_load_base();
        matrix_rotate_y(
            angle_from_degrees_copied(effect->kind_80_whirl.upright_copy.y));
        matrix_move(&point.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node_4->states, 4, &matrix, alpha_4,
                   DRAW_GROUP_FRAME);
        mesh_queue(effect->model, node_4->states, 4, &matrix, alpha_4,
                   DRAW_GROUP_BUFFER);
        point.x = effect->position.x;
        point.y = effect->position.y;
        point.z = effect->position.z;
        matrix_load_base();
        matrix_rotate_y(angle_from_degrees_copied(
            effect->kind_80_whirl.opposite_upright_copy.y));
        matrix_move(&point.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node_4->states, 4, &matrix, alpha_4,
                   DRAW_GROUP_FRAME);
        mesh_queue(effect->model, node_4->states, 4, &matrix, alpha_4,
                   DRAW_GROUP_BUFFER);
    }
    // the slow, middle and fast copies, of mesh 2 and of mesh 3 by turns
    for (int i = 2; i < 8; i++) {
        Vector raised;
        floats3_copy(&raised.x, &effect->position.x);
        raised.y += 1.0F;
        matrix_load_base();
        matrix_move(&raised.x);
        matrix_rotate_z(angle_from_degrees_copied(effect->vectors[i].z));
        matrix_rotate_x(angle_from_degrees_copied(effect->vectors[i].x));
        matrix_rotate_y(angle_from_degrees_copied(effect->vectors[i].y));
        matrix_scale_inline(effect->vectors[i].w, effect->vectors[i].w,
                            effect->vectors[i].w);
        matrix_translate_xyz(0.0F, effect_80_whirl_drop, 0.0F);
        matrix_current_get(&matrix);
        int odd = i & 1;
        ModelNode *node = odd ? node_3 : node_2;
        short mesh = odd ? 3 : 2;
        // @hack redundant: copy_alpha's first value, which every case replaces
        float copy_alpha = 0.9F;
        switch (i) {
        case 2:
            copy_alpha = effect->kind_80_whirl.slow_copy_alpha;
            break;
        case 3:
            copy_alpha = effect->kind_80_whirl.slow_copy_back_alpha;
            break;
        case 4:
            copy_alpha = effect->kind_80_whirl.middle_copy_alpha;
            break;
        case 5:
            copy_alpha = effect->kind_80_whirl.middle_copy_back_alpha;
            break;
        case 6:
            copy_alpha = effect->kind_80_whirl.fast_copy_alpha;
            break;
        case 7:
            copy_alpha = effect->kind_80_whirl.fast_copy_back_alpha;
            break;
        }
        if (copy_alpha > 0.9F) {
            copy_alpha = 0.9F;
        } else if (copy_alpha < 0.0F) {
            copy_alpha = 0.0F;
        }
        mesh_queue(effect->model, node->states, mesh, &matrix, copy_alpha,
                   DRAW_GROUP_FRAME);
        mesh_queue(effect->model, node->states, mesh, &matrix, copy_alpha,
                   DRAW_GROUP_BUFFER);
    }
    // two pairs of flattened copies. those of a pair turn opposite ways about
    // y
    if (alpha > 0.0F) {
        // @hack redundant: a matrix facing the camera, which no draw takes
        floats3_copy(&point.x, &effect->position.x);
        point.y += 1.0F;
        matrix_load_base();
        matrix_scale_inline(0.25F, 0.25F, 0.25F);
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        matrix_move(&point.x);
        matrix_current_get(&matrix);
        floats3_copy(&point.x, &effect->position.x);
        point.y += 0.4F;
        matrix_load_base();
        matrix_move(&point.x);
        matrix_rotate_y(
            angle_from_degrees_copied(effect->kind_80_whirl.fast_copy.y));
        float size = (effect->kind_80_whirl.slow_copy.w - 0.6F) * 0.4F + 0.6F;
        matrix_scale_inline(size, 0.3F, size);
        matrix_translate_xyz(0.0F, effect_80_whirl_drop, 0.0F);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node_2->states, 2, &matrix, alpha,
                   DRAW_GROUP_FRAME);
        mesh_queue(effect->model, node_2->states, 2, &matrix, alpha,
                   DRAW_GROUP_BUFFER);
        matrix_load_base();
        matrix_move(&point.x);
        matrix_rotate_y(
            angle_from_degrees_copied(-effect->kind_80_whirl.fast_copy.y));
        size = (effect->kind_80_whirl.slow_copy_back.w - 0.6F) * 0.4F + 0.6F;
        matrix_scale_inline(size, 0.3F, size);
        matrix_translate_xyz(0.0F, effect_80_whirl_drop, 0.0F);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node_3->states, 3, &matrix, alpha,
                   DRAW_GROUP_FRAME);
        mesh_queue(effect->model, node_3->states, 3, &matrix, alpha,
                   DRAW_GROUP_BUFFER);
        floats3_copy(&point.x, &effect->position.x);
        point.y += 0.6F;
        matrix_load_base();
        matrix_move(&point.x);
        matrix_rotate_y(angle_from_degrees_copied(
            effect->kind_80_whirl.fast_copy.y * -1.3F));
        size = (effect->kind_80_whirl.middle_copy.w - 0.5F) * 0.4F + 0.5F;
        matrix_scale_inline(size, 0.3F, size);
        matrix_translate_xyz(0.0F, effect_80_whirl_drop, 0.0F);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node_2->states, 2, &matrix, alpha,
                   DRAW_GROUP_FRAME);
        mesh_queue(effect->model, node_2->states, 2, &matrix, alpha,
                   DRAW_GROUP_BUFFER);
        matrix_load_base();
        matrix_move(&point.x);
        matrix_rotate_y(angle_from_degrees_copied(
            effect->kind_80_whirl.fast_copy.y * 1.3F));
        size = (effect->kind_80_whirl.middle_copy_back.w - 0.5F) * 0.4F + 0.5F;
        matrix_scale_inline(size, 0.3F, size);
        matrix_translate_xyz(0.0F, effect_80_whirl_drop, 0.0F);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node_3->states, 3, &matrix, alpha,
                   DRAW_GROUP_FRAME);
        mesh_queue(effect->model, node_3->states, 3, &matrix, alpha,
                   DRAW_GROUP_BUFFER);
    }
    if (effect->age < EFFECT_80_WHIRL_FADE_AGE) {
        return;
    }
    // mesh 0xb8 sits above the effect and closer to the camera
    float fade = 1.0F - (effect->age - EFFECT_80_WHIRL_FADE_AGE) *
                            (1.0F / EFFECT_80_WHIRL_MESH_B8_FADE_STEPS);
    if (fade > 0.95F) {
        fade = 0.95F;
    } else if (fade < 0.0F) {
        fade = 0.0F;
    }
    if (fade > 0.0F) {
        floats3_copy(&point.x, &effect->position.x);
        Vector toward_camera;
        vector_subtract(&toward_camera, &camera.position, &point);
        vector_set_length(&toward_camera, &toward_camera, 0.8F);
        vector_add(&point, &toward_camera, &point);
        point.y += 1.0F;
        matrix_load_base();
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        matrix_scale_inline(1.75F, 1.75F, 1.75F);
        matrix_move(&point.x);
        matrix_current_get(&matrix);
        mesh_queue(effects_model, node_b8->states, 0xb8, &matrix, fade,
                   DRAW_GROUP_FRAME);
        mesh_queue(effects_model, node_b8->states, 0xb8, &matrix, fade,
                   DRAW_GROUP_BUFFER);
    }
    // @hack redundant: the age tested again
    if (effect->age < EFFECT_80_WHIRL_FADE_AGE) {
        return;
    }
    floats3_copy(&point.x, &effect->position.x);
    point.y += 0.1F;
    matrix_load_base();
    matrix_rotate_y(
        angle_from_degrees_copied(-effect->kind_80_whirl.mesh_1_late_turn));
    matrix_scale_inline(effect->kind_80_whirl.mesh_1_late_size,
                        effect->kind_80_whirl.mesh_1_late_size,
                        effect->kind_80_whirl.mesh_1_late_size);
    matrix_move(&point.x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, node_1->states, 1, &matrix, alpha,
               DRAW_GROUP_FRAME);
    mesh_queue(effect->model, node_1->states, 1, &matrix, alpha,
               DRAW_GROUP_BUFFER);
    // @hack redundant: the matrix with a quarter turn about x and four times
    // the scale of mesh 1 is never used
    floats3_copy(&point.x, &effect->position.x);
    point.y += 0.5F;
    matrix_load_base();
    matrix_rotate_x(ANGLE_TURN / 4);
    matrix_scale(effect->kind_80_whirl.mesh_1_late_size * 4.0F,
                 effect->kind_80_whirl.mesh_1_late_size * 4.0F,
                 effect->kind_80_whirl.mesh_1_late_size * 4.0F);
    matrix_move(&point.x);
    matrix_current_get(&matrix);
    float size = effect->kind_80_whirl.mesh_1_late_size;
    // @bug logic: this takes a distortion and queues nothing with it, so later
    // draws of the frame have one fewer. nothing draws with the matrix made
    // after it either
    Distortion *distortion = distortion_new();
    if (!distortion) {
        return;
    }
    floats3_copy(&point.x, &effect->position.x);
    point.y += 0.5F;
    matrix_load_base();
    matrix_rotate_y(camera.angle_y);
    matrix_rotate_x(-camera.angle_x);
    matrix_scale(size * 4.0F, size * 4.0F, size * 4.0F);
    matrix_move(&point.x);
    matrix_current_get(&matrix);
}

// the CHAR_MIST and CHAR_MIMIC whirl omits meshes 1 and 4. its smaller copies
// of meshes 2 and 3 skip effect_80_whirl_drop
void effect_80_whirl_mist_mimic_draw(Effect *effect)
{
    Model *effects_model = (Model *)loaded_files[LOADED_MODEL].data;
    // @bug memory: a model with no node for mesh 2, 3 or 0xb8 leaves a null
    // here, as in effect_80_whirl_draw
    ModelNode *node_2 = model_node_find_inline(effect->model, 2);
    ModelNode *node_3 = model_node_find_inline(effect->model, 3);
    ModelNode *node_b8 = model_node_find_inline(effects_model, 0xb8);
    // @hack redundant: the test of an age below 8, whose arm gives the 0.9 that
    // the last arm gives
    float alpha;
    if (effect->age < 8) {
        alpha = 0.9F;
    } else if (effect->age > EFFECT_80_WHIRL_FADE_AGE) {
        alpha = (1.0F - (effect->age - EFFECT_80_WHIRL_FADE_AGE) * 0.1F) * 0.9F;
        if (alpha > 0.9F) {
            alpha = 0.9F;
        } else if (alpha < 0.0F) {
            alpha = 0.0F;
        }
    } else {
        alpha = 0.9F;
    }
    for (int i = 2; i < 8; i++) {
        Vector point;
        point.x = effect->position.x;
        point.y = effect->position.y;
        point.z = effect->position.z;
        // @hack redundant: the point raised by 1 and the matrix lowered by 1
        point.y += 1.0F;
        matrix_load_base();
        matrix_move(&point.x);
        matrix_current.m[13] -= 1.0F;
        matrix_rotate_z(angle_from_degrees_copied(effect->vectors[i].z));
        matrix_rotate_x(angle_from_degrees_copied(effect->vectors[i].x));
        matrix_rotate_y(angle_from_degrees_copied(effect->vectors[i].y));
        matrix_scale(effect->vectors[i].w, effect->vectors[i].w,
                     effect->vectors[i].w);
        matrix_scale(0.7F, 0.7F, 0.7F);
        int odd = i & 1;
        ModelNode *node = odd ? node_3 : node_2;
        short mesh = odd ? 3 : 2;
        // @hack redundant: copy_alpha's first value, which every case replaces
        float copy_alpha = 0.9F;
        switch (i) {
        case 2:
            copy_alpha = effect->kind_80_whirl.slow_copy_alpha;
            break;
        case 3:
            copy_alpha = effect->kind_80_whirl.slow_copy_back_alpha;
            break;
        case 4:
            copy_alpha = effect->kind_80_whirl.middle_copy_alpha;
            break;
        case 5:
            copy_alpha = effect->kind_80_whirl.middle_copy_back_alpha;
            break;
        case 6:
            copy_alpha = effect->kind_80_whirl.fast_copy_alpha;
            break;
        case 7:
            copy_alpha = effect->kind_80_whirl.fast_copy_back_alpha;
            break;
        }
        if (copy_alpha > 0.9F) {
            copy_alpha = 0.9F;
        } else if (copy_alpha < 0.0F) {
            copy_alpha = 0.0F;
        }
        mesh_queue(effect->model, node->states, mesh, &matrix_current,
                   copy_alpha, DRAW_GROUP_FRAME);
        mesh_queue(effect->model, node->states, mesh, &matrix_current,
                   copy_alpha, DRAW_GROUP_BUFFER);
    }
    Vector point;
    float size;
    if (alpha > 0.0F) {
        vector_copy3(&point, &effect->position);
        point.y += 0.4F;
        matrix_load_base();
        matrix_move(&point.x);
        matrix_current.m[13] -= 1.0F;
        matrix_rotate_y(
            angle_from_degrees_copied(effect->kind_80_whirl.fast_copy.y));
        size = (effect->kind_80_whirl.slow_copy.w - 0.6F) * 0.4F + 0.6F;
        matrix_scale(size, 0.3F, size);
        matrix_scale(0.7F, 0.7F, 0.7F);
        mesh_queue(effect->model, node_2->states, 2, &matrix_current, alpha,
                   DRAW_GROUP_FRAME);
        mesh_queue(effect->model, node_2->states, 2, &matrix_current, alpha,
                   DRAW_GROUP_BUFFER);

        matrix_load_base();
        matrix_move(&point.x);
        matrix_current.m[13] -= 1.0F;
        matrix_rotate_y(
            angle_from_degrees_copied(-effect->kind_80_whirl.fast_copy.y));
        size = (effect->kind_80_whirl.slow_copy_back.w - 0.6F) * 0.4F + 0.6F;
        matrix_scale(size, 0.3F, size);
        matrix_scale(0.7F, 0.7F, 0.7F);
        mesh_queue(effect->model, node_3->states, 3, &matrix_current, alpha,
                   DRAW_GROUP_FRAME);
        mesh_queue(effect->model, node_3->states, 3, &matrix_current, alpha,
                   DRAW_GROUP_BUFFER);

        vector_copy3(&point, &effect->position);
        point.y += 0.6F;
        matrix_load_base();
        matrix_move(&point.x);
        matrix_current.m[13] -= 1.0F;
        matrix_rotate_y(angle_from_degrees_copied(
            effect->kind_80_whirl.fast_copy.y * -1.3F));
        size = (effect->kind_80_whirl.middle_copy.w - 0.5F) * 0.4F + 0.5F;
        matrix_scale(size, 0.3F, size);
        matrix_scale(0.7F, 0.7F, 0.7F);
        mesh_queue(effect->model, node_2->states, 2, &matrix_current, alpha,
                   DRAW_GROUP_FRAME);
        mesh_queue(effect->model, node_2->states, 2, &matrix_current, alpha,
                   DRAW_GROUP_BUFFER);

        matrix_load_base();
        matrix_move(&point.x);
        matrix_current.m[13] -= 1.0F;
        matrix_rotate_y(angle_from_degrees_copied(
            effect->kind_80_whirl.fast_copy.y * 1.3F));
        size = (effect->kind_80_whirl.middle_copy_back.w - 0.5F) * 0.4F + 0.5F;
        matrix_scale(size, 0.3F, size);
        matrix_scale(0.7F, 0.7F, 0.7F);
        mesh_queue(effect->model, node_3->states, 3, &matrix_current, alpha,
                   DRAW_GROUP_FRAME);
        mesh_queue(effect->model, node_3->states, 3, &matrix_current, alpha,
                   DRAW_GROUP_BUFFER);
    }
    if (effect->age < EFFECT_80_WHIRL_FADE_AGE) {
        return;
    }
    float fade = 1.0F - (effect->age - EFFECT_80_WHIRL_FADE_AGE) *
                            (1.0F / EFFECT_80_WHIRL_MESH_B8_FADE_STEPS);
    if (fade > 0.95F) {
        fade = 0.95F;
    } else if (fade < 0.0F) {
        fade = 0.0F;
    }
    if (fade > 0.0F) {
        vector_copy3(&point, &effect->position);
        Vector toward_camera;
        vector_subtract(&toward_camera, &camera.position, &point);
        vector_set_length(&toward_camera, &toward_camera, 0.8F);
        point.x += toward_camera.x;
        point.y += toward_camera.y;
        point.z += toward_camera.z;
        point.y += 1.0F;
        matrix_load_base();
        matrix_product(&matrix_current, &camera_matrices.rotation,
                       &matrix_current);
        matrix_scale(1.75F, 1.75F, 1.75F);
        matrix_move(&point.x);
        mesh_queue(effects_model, node_b8->states, 0xb8, &matrix_current, fade,
                   DRAW_GROUP_FRAME);
        mesh_queue(effects_model, node_b8->states, 0xb8, &matrix_current, fade,
                   DRAW_GROUP_BUFFER);
    }
    // @hack redundant: the age tested again
    if (effect->age < EFFECT_80_WHIRL_FADE_AGE) {
        return;
    }
    size = effect->kind_80_whirl.mesh_1_late_size;
    // @bug logic: a distortion taken and unused, as in effect_80_whirl_draw
    if (!distortion_new()) {
        return;
    }
    vector_copy3(&point, &effect->position);
    point.y += 0.5F;
    matrix_load_base();
    matrix_product(&matrix_current, &camera_matrices.rotation, &matrix_current);
    matrix_scale(size * 4.0F, size * 4.0F, size * 4.0F);
    matrix_move(&point.x);
}

// only the distorted ripple mesh draws at or above this age
#define EFFECT_80_RIPPLE_MESHES_END_AGE 55

// offset the meshes along the normal of the last surface the unit rested on.
// move meshes 8 and 9 another 0.3 toward the camera. behind the camera, stop
// before mesh 8
void effect_80_ripple_draw(Effect *effect)
{
    int tilt;
    int turn;
    Vector toward_camera;
    camera_facing(&effect->position, &toward_camera, &tilt, &turn);
    // @hack redundant: side, square to y and the normal, which nothing reads
    Vector side;
    vector_cross_inline(&side, &axis_y, &effect->kind_80_ripple.rest_normal);
    vector_normalize(&side, &side);
    __declspec(align(16)) Matrix matrix;
    if (effect->age < EFFECT_80_RIPPLE_MESHES_END_AGE) {
        Vector offset;
        matrix_load_base();
        matrix_move(&effect->position.x);
        matrix_rotate_y(turn);
        __declspec(align(16)) Matrix turned;
        matrix_current_get(&turned);

        matrix_scale_by(effect->kind_80_ripple.meshes_2_5_scale);
        matrix_current_get(&matrix);
        vector_scale(&offset, &effect->kind_80_ripple.rest_normal, 0.07F);
        matrix.m[12] += offset.x;
        matrix.m[13] += offset.y;
        matrix.m[14] += offset.z;
        mesh_queue(effect->model, 0, 5, &matrix,
                   effect->kind_80_ripple.meshes_1_5_alpha, DRAW_GROUP_FRAME);

        matrix_load(&turned);
        matrix_scale_by(effect->kind_80_ripple.meshes_2_5_scale);
        matrix_current_get(&matrix);
        vector_scale(&offset, &effect->kind_80_ripple.rest_normal, 0.05F);
        matrix.m[12] += offset.x;
        matrix.m[13] += offset.y;
        matrix.m[14] += offset.z;
        mesh_queue(effect->model, 0, 2, &matrix,
                   effect->kind_80_ripple.mesh_2_alpha, DRAW_GROUP_FRAME);

        matrix_load(&turned);
        matrix_scale_by(effect->kind_80_ripple.meshes_1_4_8_9_scale);
        matrix_current_get(&matrix);
        vector_scale(&offset, &effect->kind_80_ripple.rest_normal, 0.05F);
        matrix.m[12] += offset.x;
        matrix.m[13] += offset.y;
        matrix.m[14] += offset.z;
        mesh_queue(effect->model, 0, 1, &matrix,
                   effect->kind_80_ripple.meshes_1_5_alpha, DRAW_GROUP_FRAME);

        matrix_load(&turned);
        matrix_scale_by(effect->kind_80_ripple.meshes_1_4_8_9_scale);
        matrix_current_get(&matrix);
        vector_scale(&offset, &effect->kind_80_ripple.rest_normal, 0.05F);
        {
            Vector from_target;
            Vector from_point;
            vector_subtract(&from_target, &camera.position, &camera.target);
            vector_subtract(&from_point, &camera.position, &effect->position);
            if (vector_dot_inline(&from_target, &from_point) < 0.0F) {
                return;
            }
            vector_set_length(&from_point, &from_point, 0.3F);
            vector_add(&offset, &from_point, &offset);
        }
        matrix.m[12] += offset.x;
        matrix.m[13] += offset.y;
        matrix.m[14] += offset.z;
        mesh_queue(effect->model, 0, 8, &matrix,
                   effect->kind_80_ripple.meshes_3_4_8_9_alpha,
                   DRAW_GROUP_FRAME);

        matrix_load(&turned);
        matrix_scale_by(effect->kind_80_ripple.meshes_1_4_8_9_scale);
        matrix_current_get(&matrix);
        vector_scale(&offset, &effect->kind_80_ripple.rest_normal, 0.05F);
        {
            Vector from_target;
            Vector from_point;
            vector_subtract(&from_target, &camera.position, &camera.target);
            vector_subtract(&from_point, &camera.position, &effect->position);
            if (vector_dot_inline(&from_target, &from_point) < 0.0F) {
                return;
            }
            vector_set_length(&from_point, &from_point, 0.3F);
            vector_add(&offset, &from_point, &offset);
        }
        matrix.m[12] += offset.x;
        matrix.m[13] += offset.y;
        matrix.m[14] += offset.z;
        mesh_queue(effect->model, 0, 9, &matrix,
                   effect->kind_80_ripple.meshes_3_4_8_9_alpha,
                   DRAW_GROUP_FRAME);

        matrix_load(&turned);
        matrix_scale_by(effect->kind_80_ripple.meshes_1_4_8_9_scale);
        matrix_current_get(&matrix);
        vector_scale(&offset, &effect->kind_80_ripple.rest_normal, 0.05F);
        {
            Vector from_target;
            Vector from_point;
            vector_subtract(&from_target, &camera.position, &camera.target);
            vector_subtract(&from_point, &camera.position, &effect->position);
            if (vector_dot_inline(&from_target, &from_point) < 0.0F) {
                return;
            }
            vector_set_length(&from_point, &from_point, 0.3F);
            vector_add(&offset, &from_point, &offset);
        }
        matrix.m[12] += offset.x;
        matrix.m[13] += offset.y;
        matrix.m[14] += offset.z;
        mesh_queue(effect->model, 0, 9, &matrix,
                   effect->kind_80_ripple.meshes_3_4_8_9_alpha,
                   DRAW_GROUP_FRAME);

        matrix_load(&turned);
        matrix_scale_by(effect->kind_80_ripple.meshes_0_3_scale);
        matrix_current_get(&matrix);
        vector_scale(&offset, &effect->kind_80_ripple.rest_normal, 0.05F);
        matrix.m[12] += offset.x;
        matrix.m[13] += offset.y;
        matrix.m[14] += offset.z;
        mesh_queue(effect->model, 0, 0, &matrix,
                   effect->kind_80_ripple.first_copy.w, DRAW_GROUP_FRAME);

        matrix_load(&turned);
        matrix_scale_by(effect->kind_80_ripple.meshes_0_3_scale);
        matrix_current_get(&matrix);
        vector_scale(&offset, &effect->kind_80_ripple.rest_normal, 0.05F);
        matrix.m[12] += offset.x;
        matrix.m[13] += offset.y;
        matrix.m[14] += offset.z;
        mesh_queue(effect->model, 0, 3, &matrix,
                   effect->kind_80_ripple.meshes_3_4_8_9_alpha,
                   DRAW_GROUP_FRAME);

        matrix_load(&turned);
        matrix_scale_by(effect->kind_80_ripple.meshes_1_4_8_9_scale);
        matrix_current_get(&matrix);
        vector_scale(&offset, &effect->kind_80_ripple.rest_normal, 0.05F);
        matrix.m[12] += offset.x;
        matrix.m[13] += offset.y;
        matrix.m[14] += offset.z;
        mesh_queue(effect->model, 0, 4, &matrix,
                   effect->kind_80_ripple.meshes_3_4_8_9_alpha,
                   DRAW_GROUP_FRAME);

        if (effect->age > effect->kind_80_ripple_words.first_copy_after_age) {
            matrix_load(&turned);
            matrix_rotate_y_radians(QUARTER_TURN_RADIANS);
            matrix_rotate_x_radians(1.6493361F); // 94.5 degrees
            matrix_scale_by(&effect->kind_80_ripple.first_copy.x);
            matrix_current_get(&matrix);
            vector_scale(&offset, &effect->kind_80_ripple.rest_normal, 1.0F);
            matrix.m[12] += offset.x;
            matrix.m[13] += offset.y;
            matrix.m[14] += offset.z;
            mesh_queue(effect->model, 0, 6, &matrix,
                       effect->kind_80_ripple.first_copy.w, DRAW_GROUP_FRAME);
        }
        if (effect->age > effect->kind_80_ripple_words.second_copy_after_age) {
            matrix_load(&turned);
            matrix_rotate_y_radians(1.7453293F); // 100 degrees
            matrix_rotate_x_radians(TURN_RADIANS * 3 / 16);
            matrix_scale_by(&effect->kind_80_ripple.second_copy.x);
            matrix_current_get(&matrix);
            vector_scale(&offset, &effect->kind_80_ripple.rest_normal, 1.0F);
            matrix.m[12] += offset.x;
            matrix.m[13] += offset.y;
            matrix.m[14] += offset.z;
            mesh_queue(effect->model, 0, 6, &matrix,
                       effect->kind_80_ripple.second_copy.w, DRAW_GROUP_FRAME);
        }
        if (effect->age > effect->kind_80_ripple_words.third_copy_after_age) {
            matrix_load(&turned);
            matrix_rotate_y_radians(1.3962635F); // 80 degrees
            matrix_rotate_x_radians(2.277655F); // 130.5 degrees
            matrix_scale_by(&effect->kind_80_ripple.third_copy.x);
            matrix_current_get(&matrix);
            vector_scale(&offset, &effect->kind_80_ripple.rest_normal, 1.0F);
            matrix.m[12] += offset.x;
            matrix.m[13] += offset.y;
            matrix.m[14] += offset.z;
            mesh_queue(effect->model, 0, 6, &matrix,
                       effect->kind_80_ripple.third_copy.w, DRAW_GROUP_FRAME);
        }
    }
    if (!system_state.unk_f4) {
        Distortion *distortion = distortion_new();
        if (distortion) {
            Vector point;
            vector_scale(&point, &effect->kind_80_ripple.rest_normal, 1.2F);
            vector_add(&point, &point, &effect->position);
            // @bug logic: a point behind the camera or too close to it returns
            // after reserving a distortion. both paths leave an empty
            // distortion in the queue
            Vector from_target;
            Vector from_point;
            vector_subtract(&from_target, &camera.position, &camera.target);
            vector_subtract(&from_point, &camera.position, &point);
            if (vector_dot_inline(&from_target, &from_point) < 0.0F) {
                return;
            }
            if (vector_length(&from_point) <
                effect->kind_80_ripple.meshes_2_5_scale[0] * 1.5F) {
                return;
            }
            vector_set_length(&from_point, &from_point,
                              -effect->kind_80_ripple.meshes_2_5_scale[0]);
            vector_add(&point, &from_point, &point);
            camera_facing(&point, &toward_camera, &tilt, &turn);
            matrix_load_base();
            matrix_move(&point.x);
            matrix_rotate_y(turn);
            matrix_rotate_x(tilt);
            matrix_scale(6.0F, 6.0F, 6.0F);
            matrix_current_get(&matrix);
            distortion->alpha = effect->fade;
            ModelNode *node = model_node_distortion_queue(
                effect->model, effect->kind_80_ripple_words.ripple_mesh,
                distortion);
            if (node && node->states) {
                mesh_queue(effect->model, node->states,
                           effect->kind_80_ripple_words.ripple_mesh, &matrix,
                           0.9F, DRAW_GROUP_FRAME);
            }
        }
    }
}
