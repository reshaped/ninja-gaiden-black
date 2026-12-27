#include <d3d8.h>
#include <d3d8types.h>
#include <stdlib.h>
#include "camera/view.h"
#include "game/frame.h"
#include "game/play.h"
#include "math/float.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "object/drift.h"
#include "object/feature.h"
#include "render/draw_queue.h"
#include "render/state_cache.h"
#include "unit/unit.h"

#define DRIFT_COLORS 32

// all objects queue the same drifts. drawn prevents a second pass
struct DriftDraw {
    D3DTexture *texture;
    int drawn;
};

// spawn position in object coordinates
Vector drift_origin = {
#include "object/drift/drift_origin.inc"
};

// 0xRRGGBB each
int drift_colors[DRIFT_COLORS] = {
#include "object/drift/drift_colors.inc"
};

DriftDraw drift_draw;

DriftVertex *drift_vertices;

Drift *drifts;

void drift_wander(Drift *drift);
void drift_start(Drift *drift, const float *position, const float *velocity,
                 int limit, int kind);
void drifts_draw(DriftDraw *draw);

// a float from -0.5 to just below 0.5
static inline float random_about_zero(void)
{
    return rand() / (RAND_MAX + 1.0F) - 0.5F;
}

#define DRIFT_FADE_STEPS (steps_per_second / 4)
#define DRIFT_WANDER_STEPS 4

// @hack spelling: each branch decrements life separately
static __forceinline void drifts_move(Drift *table)
{
    for (int i = 0; i < DRIFTS; i++) {
        if (table[i].life < 0) {
            continue;
        }
        if (table[i].life > table[i].move_life) {
            table[i].life--;
        } else {
            int pick = rand();
            table[i].color = drift_colors[pick & (DRIFT_COLORS - 1)];
            table[i].position[0] += table[i].velocity[0] * frame_step;
            table[i].position[1] += table[i].velocity[1] * frame_step;
            table[i].position[2] += table[i].velocity[2] * frame_step;
            switch (table[i].kind) {
            case DRIFT_ACCELERATED:
                table[i].velocity[0] += table[i].acceleration[0] * frame_step;
                table[i].velocity[1] += table[i].acceleration[1] * frame_step;
                table[i].velocity[2] += table[i].acceleration[2] * frame_step;
                break;
            case DRIFT_DRAGGED:
                table[i].velocity[0] += (table[i].acceleration[0] -
                                         table[i].drag * table[i].velocity[0]) *
                                        frame_step;
                table[i].velocity[1] += (table[i].acceleration[1] -
                                         table[i].drag * table[i].velocity[1]) *
                                        frame_step;
                table[i].velocity[2] += (table[i].acceleration[2] -
                                         table[i].drag * table[i].velocity[2]) *
                                        frame_step;
                break;
            }
            if (DRIFT_FADE_STEPS < table[i].life) {
                table[i].alpha = 1.0F;
            } else {
                table[i].alpha = (float)table[i].life / (float)DRIFT_FADE_STEPS;
            }
            if (table[i].life % DRIFT_WANDER_STEPS == 0) {
                drift_wander(&table[i]);
            }
            table[i].life--;
        }
    }
}

#define DRIFTS_SECTION 4
#define DRIFT_VERTICES_SECTION 5

int *drifts_feature_take(int index, int *feature)
{
    ModelFile *file = units[index].file;
    drifts = (Drift *)model_file_section(file, DRIFTS_SECTION);
    drift_vertices =
        (DriftVertex *)model_file_section(file, DRIFT_VERTICES_SECTION);
    Drift *drift = drifts;
    // @bug memory: a missing DRIFTS_SECTION leaves the loop writing through
    // null
    for (int i = 0; i < DRIFTS; i++, drift++) {
        drift->life = -1;
    }
    return feature + FEATURE_WORDS;
}

int *drifts_feature_step(int index, int *feature)
{
    if (!world_paused) {
        drifts_move(drifts);
    }
    return feature + FEATURE_WORDS;
}

static void do_nothing(void)
{
}

int *drifts_feature_queue(int index, int *feature)
{
    // @hack redundant: empty function call
    do_nothing();
    int texture_index = feature[1];
    // sort all drifts at a single depth. ignore the object's rotation when
    // adding drift_origin
    Vector position;
    position.x = units[index].position[0] + drift_origin.x;
    position.y = units[index].position[1] + drift_origin.y;
    position.z = units[index].position[2] + drift_origin.z;
    Vector seen;
    point_transform_inline(&seen.x, &position.x, &camera_matrices.view);
    drift_draw.texture =
        model_file_texture(units[index].model->file, texture_index);
    drift_draw.drawn = 0;
    DrawItem item;
    item.argument = (DrawArgument)&drift_draw;
    item.function = DRAW_CALLBACK(drifts_draw);
    item.key.depth = seen.z;
    draw_queue_roots[DRAW_GROUP_FRAME][DRAW_FAR_FIRST] =
        draw_queue_node_add(draw_queue_roots[DRAW_GROUP_FRAME][DRAW_FAR_FIRST],
                            &item, DRAW_FAR_FIRST);
    return feature + FEATURE_WORDS;
}

#define DRIFT_START_SPREAD 0.5F
#define DRIFT_START_STEPS (steps_per_second * 3 / 2)

int *drifts_feature_start_one(int index, int *feature)
{
    if (!world_paused) {
        Vector position = drift_origin;
        position.x += random_about_zero() * DRIFT_START_SPREAD;
        position.z += random_about_zero() * DRIFT_START_SPREAD;
        matrix_current_transform_point_in_place(&position.x);
        Drift *drift = drifts;
        int count = 1;
        int limit = DRIFT_START_STEPS;
        for (int i = 0; i < DRIFTS; i++, drift++) {
            if (drift->life < 0) {
                drift_start(drift, &position.x, 0, limit, DRIFT_ACCELERATED);
                if (--count <= 0) {
                    break;
                }
            }
        }
    }
    return feature + FEATURE_WORDS;
}

#define DRIFT_WANDER_SPAN 0.01F
#define DRIFT_WANDER_SPEED 0.015F

// randomize acceleration on x and z. on either axis, reverse it if it has the
// velocity's sign and their sum is past DRIFT_WANDER_SPEED
void drift_wander(Drift *drift)
{
    drift->acceleration[0] = random_about_zero() * DRIFT_WANDER_SPAN;
    drift->acceleration[2] = random_about_zero() * DRIFT_WANDER_SPAN;
    if ((drift->acceleration[0] + drift->velocity[0] >= 0.0F
             ? drift->acceleration[0] + drift->velocity[0]
             : -(drift->acceleration[0] + drift->velocity[0])) >
            DRIFT_WANDER_SPEED &&
        drift->acceleration[0] * drift->velocity[0] > 0.0F) {
        drift->acceleration[0] *= -1.0F;
    }
    if ((drift->acceleration[2] + drift->velocity[2] >= 0.0F
             ? drift->acceleration[2] + drift->velocity[2]
             : -(drift->acceleration[2] + drift->velocity[2])) >
            DRIFT_WANDER_SPEED &&
        drift->acceleration[2] * drift->velocity[2] > 0.0F) {
        drift->acceleration[2] *= -1.0F;
    }
}

#define DRIFT_DRAGGED_SPREAD 0.2F

void drifts_start(const float *position, int limit, int count, int kind,
                  const float *velocity)
{
    Drift *drift = drifts;
#ifdef NGB_ARM64
    // these outlive the pass that sets them, as the next one reads them
    Vector near_position;
    Vector scaled_velocity;
#endif
    for (int i = 0; i < DRIFTS; i++, drift++) {
        if (drift->life >= 0) {
            continue;
        }
        switch (kind) {
        case DRIFT_ACCELERATED:
            drift_start(drift, position, velocity, limit, DRIFT_ACCELERATED);
            break;
        case DRIFT_DRAGGED: {
#ifndef NGB_ARM64
            Vector near_position;
            Vector scaled_velocity;
#endif
            if (position) {
                near_position.x =
                    random_about_zero() * DRIFT_DRAGGED_SPREAD + position[0];
                near_position.y =
                    random_about_zero() * DRIFT_DRAGGED_SPREAD + position[1];
                near_position.z =
                    random_about_zero() * DRIFT_DRAGGED_SPREAD + position[2];
                // @bug logic: position and velocity now point at this drift, so
                // the next one inherits its motion and starting point
                position = &near_position.x;
            }
            if (velocity) {
                scaled_velocity.x = (random_about_zero() + 1.0F) * velocity[0];
                scaled_velocity.y = (random_about_zero() + 1.0F) * velocity[1];
                scaled_velocity.z = (random_about_zero() + 1.0F) * velocity[2];
                velocity = &scaled_velocity.x;
            }
            drift_start(drift, position, velocity, limit, DRIFT_DRAGGED);
            break;
        }
        default:
            drift_start(drift, position, velocity, limit, kind);
            break;
        }
        if (--count <= 0) {
            break;
        }
    }
}

#define DRIFT_DRAG 0.13F
#define DRIFT_FALL (-0.005F)
#define DRIFT_RISE 0.02F
#define DRIFT_HOLD_STEPS 15

void drift_start(Drift *drift, const float *position, const float *velocity,
                 int limit, int kind)
{
    floats3_copy(drift->position, position);
    drift->kind = kind;
    drift->alpha = 1.0F;
    drift->move_life = drift->life = rand() % (limit + 1);
    drift->life += rand() % (DRIFT_HOLD_STEPS + 1);
    drift->drag = DRIFT_DRAG;
    drift->drag += random_about_zero() * DRIFT_DRAG;
    switch (kind) {
    case DRIFT_DRAGGED:
        if (!velocity) {
            drift->velocity[0] = 0.0F;
            drift->velocity[1] = 0.0F;
            drift->velocity[2] = 0.0F;
        } else {
            floats3_copy(drift->velocity, velocity);
        }
        drift->acceleration[0] = 0.0F;
        drift->acceleration[1] = DRIFT_FALL;
        drift->acceleration[2] = 0.0F;
        // @hack spelling: every case ends with a call to drift_wander
        drift_wander(drift);
        break;
    default:
        drift->velocity[0] = 0.0F;
        drift->velocity[1] = DRIFT_RISE;
        drift->velocity[2] = 0.0F;
        drift->acceleration[0] = 0.0F;
        drift->acceleration[1] = 0.0F;
        drift->acceleration[2] = 0.0F;
        drift_wander(drift);
        break;
    }
}

// divide by the field of view so drifts shrink as the view widens
#define DRIFT_POINT_SIZE 0.062F

#define DRIFT_TEXTURE_STAGE 3

// blend drifts additively using their alpha. restore only vertex blending. keep
// the new world matrix, vertex shader, point sizes and scales, stage arguments,
// texture transform and coordinate index. reset the other modified states to
// fixed values
void drifts_draw(DriftDraw *draw)
{
    if (draw->drawn) {
        return;
    }
    unsigned int count = drifts_fill_vertices(drift_vertices, drifts);
    if (count > 0) {
        // @hack redundant: the enclosed code never changes the current matrix
        matrix_stack_push();
        __declspec(align(16)) Matrix world;
        matrix_base_get(&world);
        world_set_cached(&world);
        texture_set_cached(DRIFT_TEXTURE_STAGE, draw->texture);
        vertex_shader_set_cached_inline(D3DFVF_XYZ | D3DFVF_DIFFUSE);
        render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_ONE);
        render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
        render_state_set_cached_inline(D3DRS_LIGHTING, 0);
        render_state_set_cached_inline(D3DRS_FOGENABLE, 0);
        render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 0);
        texture_stage_state_set_cached_inline(
            DRIFT_TEXTURE_STAGE, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        texture_stage_state_set_cached_inline(DRIFT_TEXTURE_STAGE,
                                              D3DTSS_COLORARG1, D3DTA_DIFFUSE);
        texture_stage_state_set_cached_inline(DRIFT_TEXTURE_STAGE,
                                              D3DTSS_ALPHAOP, D3DTOP_MODULATE);
        texture_stage_state_set_cached_inline(DRIFT_TEXTURE_STAGE,
                                              D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        texture_stage_state_set_cached_inline(DRIFT_TEXTURE_STAGE,
                                              D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
        texture_stage_state_set_cached_inline(
            DRIFT_TEXTURE_STAGE, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
        texture_stage_state_set_cached_inline(DRIFT_TEXTURE_STAGE,
                                              D3DTSS_TEXCOORDINDEX, 0);
        render_state_set_cached_inline(D3DRS_POINTSPRITEENABLE, 1);
        render_state_set_cached_inline(D3DRS_POINTSCALEENABLE, 1);
        render_state_set_cached_inline(
            D3DRS_POINTSIZE, float_bits(DRIFT_POINT_SIZE / camera.view_angle));
        render_state_set_cached_inline(D3DRS_POINTSIZE_MAX, float_bits(64.0F));
        render_state_set_cached_inline(D3DRS_POINTSIZE_MIN, float_bits(3.0F));
        render_state_set_cached(D3DRS_POINTSCALE_A, float_bits(6.0F));
        render_state_set_cached(D3DRS_POINTSCALE_B, float_bits(6.0F));
        render_state_set_cached(D3DRS_POINTSCALE_C, float_bits(6.0F));
        unsigned int vertex_blend =
            state_cache.render_states[D3DRS_VERTEXBLEND];
        render_state_set_cached(D3DRS_VERTEXBLEND, D3DVBF_DISABLE);
        D3DDevice_DrawVerticesUP(D3DPT_POINTLIST, count, drift_vertices,
                                 sizeof(DriftVertex));
        texture_set_cached(DRIFT_TEXTURE_STAGE, 0);
        texture_stage_state_set_cached(DRIFT_TEXTURE_STAGE, D3DTSS_COLOROP,
                                       D3DTOP_DISABLE);
        texture_stage_state_set_cached(DRIFT_TEXTURE_STAGE, D3DTSS_ALPHAOP,
                                       D3DTOP_DISABLE);
        render_state_set_cached(D3DRS_POINTSPRITEENABLE, 0);
        render_state_set_cached(D3DRS_POINTSCALEENABLE, 0);
        render_state_set_cached(D3DRS_ALPHABLENDENABLE, 0);
        render_state_set_cached(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        render_state_set_cached(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        render_state_set_cached(D3DRS_LIGHTING, 1);
        render_state_set_cached(D3DRS_FOGENABLE, 1);
        render_state_set_cached(D3DRS_ZWRITEENABLE, 1);
        render_state_set_cached(D3DRS_VERTEXBLEND, vertex_blend);
        matrix_pop(1);
    }
    draw->drawn = 1;
}
