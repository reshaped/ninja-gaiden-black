// the draws of EFFECT_KASEK and EFFECT_WRECK_SPARKS

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "unit/kinds.h"
#include "unit/unit.h"

void effect_kasek_draw(Effect *effect)
{
    switch (effect->unit->kind) {
    case CHAR_KASEK:
        switch (effect->kasek_words.state) {
        case EFFECT_KASEK_FIRST_LIMB: {
            const unsigned short meshes[] = {0x6c, 0x4e, 0x68, 0x66,
                                             0x64, 0x62, 0x5e, 0x60};
            const unsigned short parts[] = {0xc,  0xd,  0xe,  0xf,
                                            0x12, 0x10, 0x11, 0x13};
            for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0];
                 i++) {
                matrix_load_at(&effect->unit->matrices[0],
                               effect->unit->position);
                matrix_multiply(
                    &effect->unit->matrices[UNIT_OWN_MATRICES + parts[i]]);
                __declspec(align(16)) Matrix matrix;
                matrix_current_get(&matrix);
                mesh_queue(effect->model, 0, meshes[i], &matrix,
                           effect->kasek.alpha, DRAW_GROUP_FRAME);
            }
            break;
        }
        case EFFECT_KASEK_SECOND_LIMB: {
            const unsigned short meshes[] = {0x6d, 0x4f, 0x69, 0x67,
                                             0x65, 0x63, 0x5f, 0x61};
            const unsigned short parts[] = {0x15, 0x16, 0x17, 0x18,
                                            0x1b, 0x19, 0x1a, 0x1c};
            for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0];
                 i++) {
                matrix_load_at(&effect->unit->matrices[0],
                               effect->unit->position);
                matrix_multiply(
                    &effect->unit->matrices[UNIT_OWN_MATRICES + parts[i]]);
                __declspec(align(16)) Matrix matrix;
                matrix_current_get(&matrix);
                mesh_queue(effect->model, 0, meshes[i], &matrix,
                           effect->kasek.alpha, DRAW_GROUP_FRAME);
            }
            break;
        }
        }
        break;
    case CHAR_KAS_F:
        switch (effect->kasek_words.state) {
        case EFFECT_KASEK_KAS_F_FIRST_LIMB: {
            const unsigned short meshes[] = {0x6e, 0x6a, 0x5c, 0x5a,
                                             0x58, 0x56, 0x52, 0x54};
            const unsigned short parts[] = {0xc,  0xd,  0xe,  0xf,
                                            0x12, 0x10, 0x11, 0x13};
            for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0];
                 i++) {
                matrix_load_at(&effect->unit->matrices[0],
                               effect->unit->position);
                matrix_multiply(
                    &effect->unit->matrices[UNIT_OWN_MATRICES + parts[i]]);
                __declspec(align(16)) Matrix matrix;
                matrix_current_get(&matrix);
                mesh_queue(effect->model, 0, meshes[i], &matrix,
                           effect->kasek.alpha, DRAW_GROUP_FRAME);
            }
            break;
        }
        case EFFECT_KASEK_KAS_F_SECOND_LIMB: {
            const unsigned short meshes[] = {0x6f, 0x6b, 0x5d, 0x5b,
                                             0x59, 0x57, 0x53, 0x55};
            const unsigned short parts[] = {0x14, 0x15, 0x16, 0x17,
                                            0x1a, 0x18, 0x19, 0x1b};
            for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0];
                 i++) {
                matrix_load_at(&effect->unit->matrices[0],
                               effect->unit->position);
                matrix_multiply(
                    &effect->unit->matrices[UNIT_OWN_MATRICES + parts[i]]);
                __declspec(align(16)) Matrix matrix;
                matrix_current_get(&matrix);
                mesh_queue(effect->model, 0, meshes[i], &matrix,
                           effect->kasek.alpha, DRAW_GROUP_FRAME);
            }
            break;
        }
        }
        break;
    }
}

// age and scale of the centre mesh when its fade ends
#define EFFECT_WRECK_SPARKS_FADE_STEPS 30
#define EFFECT_WRECK_SPARKS_FADE_SCALE 40.0F
// peak alpha below 1 keeps the centre mesh in DRAW_FAR_FIRST
#define EFFECT_WRECK_SPARKS_MOST_ALPHA 0.995F

void effect_wreck_sparks_draw(Effect *effect)
{
    float t = effect->age * (1.0F / EFFECT_WRECK_SPARKS_FADE_STEPS);
    float scale = t * EFFECT_WRECK_SPARKS_FADE_SCALE;
    float alpha = (1.0F - t) * 2.0F;
    if (alpha > EFFECT_WRECK_SPARKS_MOST_ALPHA) {
        alpha = EFFECT_WRECK_SPARKS_MOST_ALPHA;
    } else if (alpha < 0.0F) {
        alpha = 0.0F;
    }
    matrix_load_base();
    const Vector &origin = effect->position;
    matrix_move(&origin.x);
    matrix_scale(scale, scale, scale);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, effect->wreck_sparks_words.centre_mesh,
               &matrix, alpha, DRAW_GROUP_FRAME);
    matrix_rotate_z(ANGLE_HALF_TURN);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, effect->wreck_sparks_words.centre_mesh,
               &matrix, alpha, DRAW_GROUP_FRAME);
    for (int i = 0; i < EFFECT_WRECK_SPARKS_POINTS; i++) {
        Vector *point = &effect->wreck_sparks.points[i];
        Vector nearer;
        vector_subtract(&nearer, &camera.position, point);
        float lift = effect->wreck_sparks.point_meshes[i].lift;
        vector_set_length(&nearer, &nearer, lift);
        vector_add(&nearer, point, &nearer);
        matrix_load_base();
        matrix_move(&nearer.x);
        const float &point_scale =
            effect->wreck_sparks.point_meshes[i].drawn_scale;
        matrix_scale(point_scale, point_scale, point_scale);
        int turn = camera.angle_y;
        matrix_rotate_y(turn);
        int tilt = -camera.angle_x;
        matrix_rotate_x(tilt);
        matrix_current_get(&matrix);
        const float &point_alpha = effect->wreck_sparks.point_meshes[i].alpha;
        int mesh = effect->wreck_sparks_words.point_mesh;
        mesh_queue(effect->model, 0, mesh, &matrix, point_alpha,
                   DRAW_GROUP_FRAME);
    }
    matrix_load_base();
    matrix_move(&effect->wreck_sparks.below_point.x);
    const EffectWreckSparks &sparks = effect->wreck_sparks;
    const float &below_scale = sparks.below_drawn_scale;
    matrix_scale(below_scale, below_scale, below_scale);
    matrix_rotate_x(ANGLE_TURN * 3 / 4);
    matrix_current_get(&matrix);
    float below_alpha = sparks.below_alpha;
    int mesh = effect->wreck_sparks_words.point_mesh;
    mesh_queue(effect->model, 0, mesh, &matrix, below_alpha, DRAW_GROUP_FRAME);
}
