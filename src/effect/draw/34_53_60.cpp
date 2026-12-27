// the draws of EFFECT_WALL_BLOOD, EFFECT_GROUND_BLOOD and
// EFFECT_RYU_HIT_FLASH

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// advance one blood mesh per step and hold the last
#define SET_MESHES 3

// after the sequence, draw the effect mesh alongside the final mesh
void effect_wall_blood_draw(Effect *effect)
{
    // @hack redundant: 12 bytes set to 0 that nothing reads
    short unused[6] = {0, 0, 0, 0, 0, 0};
    short first_meshes[SET_MESHES] = {0x49, 0x4a, 0x4b};
    short second_meshes[SET_MESHES] = {0x25, 0x26, 0x27};
    // @hack redundant: own_scale[3], which nothing reads
    float own_scale[4];
    // @hack redundant: scale[3] is unused
    float scale[4];
    short *meshes;
    switch (effect->unit->kind) {
    case CHAR_KAGE:
    case CHAR_KAGEX:
    case CHAR_S_KAG:
        meshes = second_meshes;
        own_scale[0] = 0.6F;
        own_scale[1] = 0.6F * 0.7F;
        own_scale[2] = 0.6F;
        own_scale[3] = 0.0F;
        scale[0] = 1.2F;
        scale[1] = 0.8F;
        scale[2] = 0.8F;
        break;
    case CHAR_HAIKI:
        meshes = second_meshes;
        own_scale[0] = 0.4F;
        own_scale[1] = 0.6F * 0.7F;
        own_scale[2] = 0.4F;
        own_scale[3] = 0.0F;
        scale[0] = 1.0F;
        scale[1] = 0.6F;
        scale[2] = 0.6F;
        break;
    default:
        meshes = first_meshes;
        own_scale[0] = 0.6F;
        own_scale[1] = 0.6F * 0.7F;
        own_scale[2] = 0.6F;
        own_scale[3] = 0.0F;
        scale[0] = 1.2F;
        scale[1] = 0.8F;
        scale[2] = 0.8F;
        break;
    }
    __declspec(align(16)) Matrix matrix;
    if (effect->age >= SET_MESHES) {
        matrix_load_base();
        matrix_scale_by(own_scale);
        matrix_rotate_z_radians(effect->angles[2]);
        matrix_rotate_y_radians(effect->angles[1]);
        matrix_rotate_x_radians(effect->angles[0]);
        matrix_move(&effect->position.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, effect->frame, &matrix, 1.0F,
                   DRAW_GROUP_FRAME);
    }
    unsigned short age = effect->age;
    int shown = age < SET_MESHES ? age : SET_MESHES - 1;
    matrix_load_base();
    matrix_scale(scale[0], scale[1], scale[2]);
    matrix_rotate_z_radians(effect->angles[2]);
    matrix_rotate_y_radians(effect->angles[1]);
    matrix_rotate_x_radians(effect->angles[0]);
    matrix_move(&effect->position.x);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, meshes[shown], &matrix, 1.0F,
               DRAW_GROUP_FRAME);
}

void effect_ground_blood_draw(Effect *effect)
{
    short first_meshes[SET_MESHES] = {0x49, 0x4a, 0x4b};
    short second_meshes[SET_MESHES] = {0x25, 0x26, 0x27};
    short *meshes;
    float width;
    float height;
    float depth;
    switch (effect->unit->kind) {
    case CHAR_KAGE:
    case CHAR_KAGEX:
    case CHAR_S_KAG:
        meshes = second_meshes;
        width = 1.2F;
        height = 0.8F;
        depth = 0.8F;
        break;
    case CHAR_HAIKI:
        meshes = second_meshes;
        width = 1.0F;
        height = 0.6F;
        depth = 0.6F;
        break;
    default:
        meshes = first_meshes;
        width = 1.2F;
        height = 0.8F;
        depth = 0.8F;
        break;
    }
    int shown = effect->age < SET_MESHES ? effect->age : SET_MESHES - 1;
    matrix_load_base();
    matrix_scale(width, height, depth);
    matrix_rotate_z_radians(effect->angles[2]);
    matrix_rotate_y_radians(effect->angles[1]);
    matrix_rotate_x_radians(effect->angles[0]);
    matrix_move(&effect->position.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, meshes[shown], &matrix, effect->unit->alpha,
               DRAW_GROUP_FRAME);
}

void effect_ryu_hit_flash_draw(Effect *effect)
{
    float size = effect->age * (1.0F / effect->life) * 0.7F + 0.5F;
    float alpha;
    if (effect->age > 5) {
        alpha = 0.35F - (effect->age - 5) * 0.0875F;
    } else {
        alpha = 0.35F;
    }
    float scale[3] = {size, size, 1.0F};
    matrix_load_base();
    matrix_product(&matrix_current, &camera_matrices.rotation, &matrix_current);
    matrix_move(&effect->position.x);
    matrix_scale_by(scale);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0xb7, &matrix, alpha, DRAW_GROUP_FRAME);
    mesh_queue(effect->model, 0, 0xb9, &matrix, alpha, DRAW_GROUP_FRAME);
    if (effect->age > 3) {
        alpha = 1.0F - (effect->age - 3) * 0.25F;
        if (alpha > 1.0F) {
            alpha = 1.0F;
        } else if (alpha < 0.0F) {
            alpha = 0.0F;
        }
    } else {
        alpha = 1.0F;
    }
    mesh_queue(effect->model, 0, 0xbb, &matrix, alpha, DRAW_GROUP_FRAME);
    mesh_queue(effect->model, 0, 0xb8, &matrix, alpha, DRAW_GROUP_FRAME);
}
