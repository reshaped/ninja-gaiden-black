// the draws of EFFECT_YOKU_BEAM, EFFECT_OK_LASER_BEAM, EFFECT_BEAM_BURST,
// EFFECT_OK_LASER_BURST, EFFECT_BURST_FLARE, EFFECT_GUN_BLAST,
// EFFECT_BLAST_SCATTER, EFFECT_ARMY_GUN_BURST and EFFECT_ARMY_GUN_SMOKE

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "effect/matrix.h"
#include "file/loaded.h"
#include "game/play.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/mesh_queue.h"
#include "render/point_set.h"
#include "render/vertex_draw.h"
#include "system/compiler.h"
#include "unit/unit.h"

// the strip's pairs, and the distance from one pair's far end to the next's
#define STRIP_PAIRS 10
#define STRIP_VERTICES (2 * STRIP_PAIRS)
#define STRIP_STEP 0.3F

// @bug logic: EFFECT_YOKU_BEAM and EFFECT_OK_LASER_BEAM share these vertices
// and effect_strip_draw. the queue reads them at draw time. two beams in one
// frame draw the last strip twice and lose the first
EffectVertex effect_strip_vertices[STRIP_VERTICES];

VertexDraw effect_strip_draw;

Vector effect_burst_point;

#define EFFECT_YOKU_BEAM_DRAWN_FROM 2

// draw a line from the effect to the beam tip, mesh 0x6f at the tip and a strip
// fanning out from the effect. the strip's far edge runs straight from the tip
// toward the tip a step before, STRIP_STEP a pair
void effect_yoku_beam_draw(Effect *effect)
{
    // @bug arithmetic: the line's alphas, 400 and 300, lie past color_pack's
    // 255. it keeps their low eight bits, 0x90 and 0x2c
    Vector color_from = {255.0F, 128.0F, 0.0F, 400.0F};
    Vector color_to = {255.0F, 128.0F, 0.0F, 300.0F};
    float alphas[STRIP_PAIRS] = {120.0F, 100.0F, 80.0F, 60.0F, 50.0F,
                                 40.0F,  20.0F,  10.0F, 5.0F,  0.0F};
    if (effect->age < EFFECT_YOKU_BEAM_DRAWN_FROM) {
        return;
    }
    matrix_push_base();
    matrix_product(&matrix_current, &matrix_current, &camera_matrices.view);
    Vector in_view;
    matrix_transform_point(&matrix_current, &in_view.x, &effect->position.x);
    matrix_pop(1);
    PointSet *line = point_set_add(2);
    if (!line) {
        return;
    }
    line->points[0].x = effect->position.x;
    line->points[0].y = effect->position.y;
    line->points[0].z = effect->position.z;
    line->points[0].color = color_pack(&color_from.x);
    line->points[1].x = effect->yoku_beam.ends[0].x;
    line->points[1].y = effect->yoku_beam.ends[0].y;
    line->points[1].z = effect->yoku_beam.ends[0].z;
    line->points[1].color = color_pack(&color_to.x);
    line->blend_mode = BLEND_MODE_ADD_ALPHA;
    line->depth_test = 1;
    line->width = 2.0F;
    line->kind = POINT_SET_STRIPS;
    line->strip_length = 2;
    DrawItem item;
    item.argument = (DrawArgument)line;
    item.function = DRAW_CALLBACK(point_set_draw);
    item.key.depth = in_view.z;
    draw_queue_roots[DRAW_GROUP_FRAME][DRAW_FAR_FIRST] =
        draw_queue_node_add(draw_queue_roots[DRAW_GROUP_FRAME][DRAW_FAR_FIRST],
                            &item, DRAW_FAR_FIRST);
    Vector step;
    EffectVertex *vertex = effect_strip_vertices;
    vector_subtract(&step, &effect->yoku_beam.ends[1],
                    &effect->yoku_beam.ends[0]);
    vector_set_length(&step, &step, STRIP_STEP);
    Vector point;
    vector_copy3(&point, &effect->yoku_beam.ends[0]);
    for (int i = 0; i < STRIP_PAIRS; i++) {
        vertex->x = effect->position.x;
        vertex->y = effect->position.y;
        vertex->z = effect->position.z;
        // red
        unsigned int color = ((int)alphas[i] << 24) | 0xff0000;
        vertex->color = color;
        vertex->u = vertex->v = 0.0F;
        vertex->u1 = vertex->v1 = 0.0F;
        vertex++;
        vertex->x = point.x;
        vertex->y = point.y;
        vertex->z = point.z;
        vertex->color = color;
        vertex->u = vertex->v = 0.0F;
        vertex->u1 = vertex->v1 = 0.0F;
        vertex++;
        vector_add(&point, &point, &step);
    }
    matrix_load_at(&camera_matrices.rotation, &effect->yoku_beam.ends[0].x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    matrix.m[13] -= 0.2F;
    mesh_queue(effect->model, 0, 0x6f, &matrix, 1.0F, DRAW_GROUP_FRAME);
    effect_strip_draw.count = STRIP_VERTICES - 2;
    effect_strip_draw.vertices = effect_strip_vertices;
    effect_strip_draw.matrix = &matrix_base;
    effect_strip_draw.texture = 0;
    effect_strip_draw.alpha_texture = 0;
    effect_strip_draw.blend_mode = BLEND_MODE_ADD_ALPHA;
    effect_strip_draw.combiner = COMBINER_TEXTURE;
    effect_strip_draw.depth_test = 1;
    effect_strip_draw.blend_op = BLEND_OP_ADD;
    item.argument = (DrawArgument)&effect_strip_draw;
    item.function = DRAW_CALLBACK(vertex_strip_draw);
    item.key.depth = in_view.z;
    draw_queue_roots[DRAW_GROUP_FRAME][DRAW_FAR_FIRST] =
        draw_queue_node_add(draw_queue_roots[DRAW_GROUP_FRAME][DRAW_FAR_FIRST],
                            &item, DRAW_FAR_FIRST);
}

// squared camera distances. fade reaches zero inside the nearer limit
#define EFFECT_BEAM_BURST_FADE_FROM 20.0F
#define EFFECT_BEAM_BURST_GONE_WITHIN 15.0F

void effect_beam_burst_draw(Effect *effect)
{
    Model *model = effect->unit->model;
    if (effect->age > EFFECT_BEAM_BURST_START) {
        // @bug logic: the draws run on a frame's last step alone. this test
        // passes at one age, which a frame of more than one step can leave
        // undrawn. EFFECT_BURST_FLARE then aims at a point an earlier effect
        // kept
        if (effect->age - EFFECT_BEAM_BURST_START <= 1) {
            effect_burst_point.x = effect->position.x;
            effect_burst_point.y = effect->position.y;
            effect_burst_point.z = effect->position.z;
        }
        float distance_squared =
            vector_distance_squared(&camera.position, &effect->position);
        float alpha = 1.0F;
        if (distance_squared < EFFECT_BEAM_BURST_GONE_WITHIN) {
            effect->fade = 0.0F;
        }
        if (distance_squared < EFFECT_BEAM_BURST_FADE_FROM) {
            alpha = 1.0F - (EFFECT_BEAM_BURST_FADE_FROM - distance_squared) *
                               (1.0F / (EFFECT_BEAM_BURST_FADE_FROM -
                                        EFFECT_BEAM_BURST_GONE_WITHIN));
            if (alpha > 1.0F) {
                alpha = 1.0F;
            } else if (alpha < 0.0F) {
                alpha = 0.0F;
            }
            if (alpha <= 0.0F) {
                return;
            }
        }
        // @hack redundant: away, which nothing reads
        Vector away;
        away.x = camera.position.x - camera.target.x;
        away.y = camera.position.y - camera.target.y;
        away.z = camera.position.z - camera.target.z;
        vector_set_length(&away, &away, 0.1F);
        matrix_load_at(&camera_matrices.rotation,
                       &effect->beam_burst.mesh_point.x);
        matrix_current.m[13] -= 0.5F;
        matrix_scale_by(&effect->beam_burst.mesh_scale.x);
        __declspec(align(16)) Matrix matrix;
        matrix_current_get(&matrix);
        mesh_queue(model, 0, effect->frame, &matrix, alpha, DRAW_GROUP_FRAME);
    }
    // @bug logic: as above, this test passes at one age. if no draw runs at
    // that age, nothing asks for the rumble
    if (effect->age == EFFECT_BEAM_BURST_START) {
        rumble_request_set(player_pads[0], EFFECT_BEAM_BURST_RUMBLE_KIND,
                           EFFECT_BEAM_BURST_RUMBLE_PRIORITY,
                           effect->unit - units, &effect->position.x);
    }
}

#define EFFECT_OK_LASER_BEAM_DRAWN_FROM 5

// use the same line and strip as effect_yoku_beam_draw with different colours
// and mesh 0x28 at the tip
void effect_ok_laser_beam_draw(Effect *effect)
{
    // @bug arithmetic: the line's alphas, 400 and 300, lie past color_pack's
    // 255. it keeps their low eight bits, 0x90 and 0x2c
    Vector color_from = {255.0F, 64.0F, 0.0F, 400.0F};
    Vector color_to = {255.0F, 64.0F, 0.0F, 300.0F};
    float alphas[STRIP_PAIRS] = {120.0F, 100.0F, 80.0F, 60.0F, 50.0F,
                                 40.0F,  20.0F,  10.0F, 5.0F,  0.0F};
    if (effect->age < EFFECT_OK_LASER_BEAM_DRAWN_FROM) {
        return;
    }
    matrix_push_base();
    matrix_product(&matrix_current, &matrix_current, &camera_matrices.view);
    Vector in_view;
    matrix_transform_point(&matrix_current, &in_view.x, &effect->position.x);
    matrix_pop(1);
    PointSet *line = point_set_add(2);
    if (!line) {
        return;
    }
    line->points[0].x = effect->position.x;
    line->points[0].y = effect->position.y;
    line->points[0].z = effect->position.z;
    line->points[0].color = color_pack(&color_from.x);
    line->points[1].x = effect->ok_laser_beam.ends[0].x;
    line->points[1].y = effect->ok_laser_beam.ends[0].y;
    line->points[1].z = effect->ok_laser_beam.ends[0].z;
    line->points[1].color = color_pack(&color_to.x);
    line->blend_mode = BLEND_MODE_ADD_ALPHA;
    line->depth_test = 1;
    line->width = 2.0F;
    line->kind = POINT_SET_STRIPS;
    line->strip_length = 2;
    DrawItem item;
    item.argument = (DrawArgument)line;
    item.function = DRAW_CALLBACK(point_set_draw);
    item.key.depth = in_view.z;
    draw_queue_roots[DRAW_GROUP_FRAME][DRAW_FAR_FIRST] =
        draw_queue_node_add(draw_queue_roots[DRAW_GROUP_FRAME][DRAW_FAR_FIRST],
                            &item, DRAW_FAR_FIRST);
    Vector step;
    EffectVertex *vertex = effect_strip_vertices;
    vector_subtract(&step, &effect->ok_laser_beam.ends[1],
                    &effect->ok_laser_beam.ends[0]);
    vector_set_length(&step, &step, STRIP_STEP);
    Vector point;
    vector_copy3(&point, &effect->ok_laser_beam.ends[0]);
    for (int i = 0; i < STRIP_PAIRS; i++) {
        vertex->x = effect->position.x;
        vertex->y = effect->position.y;
        vertex->z = effect->position.z;
        // dark orange
        unsigned int color = ((int)alphas[i] << 24) | 0x802000;
        vertex->color = color;
        vertex->u = vertex->v = 0.0F;
        vertex->u1 = vertex->v1 = 0.0F;
        vertex++;
        vertex->x = point.x;
        vertex->y = point.y;
        vertex->z = point.z;
        vertex->color = color;
        vertex->u = vertex->v = 0.0F;
        vertex->u1 = vertex->v1 = 0.0F;
        vertex++;
        vector_add(&point, &point, &step);
    }
    matrix_load_at(&camera_matrices.rotation, &effect->ok_laser_beam.ends[0].x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    matrix.m[13] -= 0.2F;
    mesh_queue(effect->model, 0, 0x28, &matrix, 1.0F, DRAW_GROUP_FRAME);
    effect_strip_draw.count = STRIP_VERTICES - 2;
    effect_strip_draw.vertices = effect_strip_vertices;
    effect_strip_draw.matrix = &matrix_base;
    effect_strip_draw.texture = 0;
    effect_strip_draw.alpha_texture = 0;
    effect_strip_draw.blend_mode = BLEND_MODE_ADD_ALPHA;
    effect_strip_draw.combiner = COMBINER_TEXTURE;
    effect_strip_draw.depth_test = 1;
    effect_strip_draw.blend_op = BLEND_OP_ADD;
    item.argument = (DrawArgument)&effect_strip_draw;
    item.function = DRAW_CALLBACK(vertex_strip_draw);
    item.key.depth = in_view.z;
    draw_queue_roots[DRAW_GROUP_FRAME][DRAW_FAR_FIRST] =
        draw_queue_node_add(draw_queue_roots[DRAW_GROUP_FRAME][DRAW_FAR_FIRST],
                            &item, DRAW_FAR_FIRST);
}

// squared distances from the camera, as EFFECT_BEAM_BURST's are
#define EFFECT_OK_LASER_BURST_FADE_FROM 8.0F
#define EFFECT_OK_LASER_BURST_GONE_WITHIN 5.0F

#define EFFECT_OK_LASER_BURST_FADE_STEPS 8

void effect_ok_laser_burst_draw(Effect *effect)
{
    if (effect->ok_laser_burst_words.item_move !=
        EFFECT_OK_LASER_BURST_DRAWING) {
        return;
    }
    // @bug logic: the first draw sees age - burst_age equal to 1. skip that
    // draw and EFFECT_BURST_FLARE uses a point left by a previous effect
    if (effect->age - effect->ok_laser_burst_words.burst_age <= 1) {
        effect_burst_point.x = effect->position.x;
        effect_burst_point.y = effect->position.y;
        effect_burst_point.z = effect->position.z;
    }
    float distance_squared =
        vector_distance_squared(&camera.position, &effect->position);
    float near_alpha = 1.0F;
    if (distance_squared < EFFECT_OK_LASER_BURST_GONE_WITHIN) {
        effect->fade = 0.0F;
    }
    if (distance_squared < EFFECT_OK_LASER_BURST_FADE_FROM) {
        near_alpha =
            1.0F - (EFFECT_OK_LASER_BURST_FADE_FROM - distance_squared) *
                       (1.0F / (EFFECT_OK_LASER_BURST_FADE_FROM -
                                EFFECT_OK_LASER_BURST_GONE_WITHIN));
        if (near_alpha > 1.0F) {
            near_alpha = 1.0F;
        } else if (near_alpha < 0.0F) {
            near_alpha = 0.0F;
        }
    }
    // @hack redundant: away, which nothing reads
    Vector away;
    away.x = camera.position.x - camera.target.x;
    away.y = camera.position.y - camera.target.y;
    away.z = camera.position.z - camera.target.z;
    vector_set_length(&away, &away, 0.1F);
    float left;
    if (effect->age < effect->life - EFFECT_OK_LASER_BURST_FADE_STEPS) {
        left = 1.0F;
    } else {
        left = (effect->life - effect->age) *
               (1.0F / EFFECT_OK_LASER_BURST_FADE_STEPS);
    }
    matrix_load_at(&camera_matrices.rotation,
                   &effect->ok_laser_burst.upper_point.x);
    matrix_scale(effect->ok_laser_burst.upper_scale,
                 effect->ok_laser_burst.upper_scale * 1.6F,
                 effect->ok_laser_burst.upper_scale);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    float alpha = left * near_alpha;
    mesh_queue((Model *)loaded_files[LOADED_MODEL].data, 0, 0x15, &matrix,
               alpha, DRAW_GROUP_FRAME);
    matrix_load_at(&camera_matrices.rotation, &effect->position.x);
    matrix_scale(effect->ok_laser_burst.lower_scale,
                 effect->ok_laser_burst.lower_scale * 0.8F,
                 effect->ok_laser_burst.lower_scale);
    matrix_current_get(&matrix);
    mesh_queue((Model *)loaded_files[LOADED_MODEL].data, 0, 0x16, &matrix,
               alpha, DRAW_GROUP_FRAME);
}

#define EFFECT_BURST_FLARE_START 30

void effect_burst_flare_draw(Effect *effect)
{
    if (effect->age > EFFECT_BURST_FLARE_START) {
        Model *model = effect->unit->model;
        effect->fade =
            1.0F - (effect->age - EFFECT_BURST_FLARE_START) *
                       (1.0F / (effect->life - EFFECT_BURST_FLARE_START));
        if (!world_paused) {
            effect->fade += (random_fraction() - 0.5F) * 0.08F;
            // @hack spelling: writes each clamp with ?:. an if statement can
            // apply the same bound
            effect->fade = effect->fade > 1.0F ? 1.0F : effect->fade;
            effect->fade = effect->fade < 0.0F ? 0.0F : effect->fade;
        }
        matrix_push_base();
        matrix_product(&matrix_current, &matrix_current, &camera_matrices.view);
        matrix_product(&matrix_current, &matrix_current,
                       &camera_matrices.plain_projection);
        __declspec(align(16)) Matrix to_screen;
        matrix_current_get(&to_screen);
        matrix_pop(1);
        Vector point;
        point_transform_inline(&point.x, &effect_burst_point.x, &to_screen);
        vector_scale_all(&point, &point, 1.0F / point.w);
        int x = float_to_int(present_parameters.BackBufferWidth *
                             ((point.x + 1.0F) * 0.5F));
        int y = float_to_int(present_parameters.BackBufferHeight *
                             (1.0F - (point.y + 1.0F) * 0.5F));
        __declspec(align(16)) Matrix matrix;
        matrix_screen_point(&matrix, SCREEN_POINT_DISTANCE, 1.0F, x, y);
        mesh_queue(model, 0, 0x2a, &matrix, effect->fade, DRAW_GROUP_FRAME);
    }
}

// both gun blast draws calculate per_step from the old lifetime before
// replacing it with this one
#define EFFECT_GUN_BLAST_LIFE 40
// the steps from the start that each mesh shows for. the growing mesh begins to
// fade after EFFECT_GUN_BLAST_GROW_OPAQUE_STEPS
#define EFFECT_GUN_BLAST_BURST_STEPS 6
#define EFFECT_GUN_BLAST_GROW_STEPS 36
#define EFFECT_GUN_BLAST_GROW_OPAQUE_STEPS 10
#define EFFECT_GUN_BLAST_SHRINK_STEPS 30

// also draws EFFECT_BLAST_SCATTER, whose point_sizes it reads as copy_turns.
// mesh 0x13 is of the unit's model, and the other meshes are of other's
void effect_gun_blast_draw(Effect *effect)
{
    Model *model = effect->unit->model;
    Vector *position = &effect->position;
    float per_step = 1.0F / effect->life;
    float gone = (effect->age - 1) * per_step;
    effect->life = EFFECT_GUN_BLAST_LIFE;
    __declspec(align(16)) Matrix matrix;
    if (effect->age < EFFECT_GUN_BLAST_BURST_STEPS) {
        float t = effect->age * (1.0F / EFFECT_GUN_BLAST_BURST_STEPS);
        float alpha = (1.0F - t) * 0.6F;
        float scale = t * 2.5F + 1.0F;
        float *angles = &effect->gun_blast.copy_turns[0];
        for (int i = 0; i < EFFECT_GUN_BLAST_COPIES; i++) {
            matrix_load_at(&effect->unit->matrices[0], &position->x);
            matrix_rotate_z_radians(angles[0]);
            matrix_rotate_x_radians(angles[1]);
            matrix_scale(1.0F, scale, 1.0F);
            matrix_current_get(&matrix);
            Vector toward;
            // @bug logic: transforming the y axis as a point adds the
            // translation. far from the origin, this sends all copies in nearly
            // the same direction
            point_transform_inline(&toward.x, &axis_y.x, &matrix);
            vector_set_length(&toward, &toward, t * 0.5F);
            Vector at;
            vector_add(&at, &toward, position);
            matrix.m[12] = at.x;
            matrix.m[13] = at.y;
            matrix.m[14] = at.z;
            mesh_queue(model, 0, 0x13, &matrix, alpha, DRAW_GROUP_FRAME);
            angles += 2;
        }
    }
    if (effect->age < EFFECT_GUN_BLAST_GROW_STEPS) {
        float scale = effect->age * (1.0F / EFFECT_GUN_BLAST_GROW_STEPS);
        float alpha;
        if (effect->age < EFFECT_GUN_BLAST_GROW_OPAQUE_STEPS) {
            alpha = 1.0F;
        } else {
            alpha = 1.0F - (effect->age - EFFECT_GUN_BLAST_GROW_OPAQUE_STEPS) *
                               (1.0F / (EFFECT_GUN_BLAST_GROW_STEPS -
                                        EFFECT_GUN_BLAST_GROW_OPAQUE_STEPS));
        }
        scale = (scale * 1.2F + 0.1F) * 3.0F;
        matrix_load_at(&camera_matrices.rotation, &position->x);
        matrix_scale(scale, scale, scale);
        matrix_current_get(&matrix);
        mesh_queue(effect->other->model, 0, 0x1c, &matrix, alpha,
                   DRAW_GROUP_FRAME);
    }
    if (effect->age < EFFECT_GUN_BLAST_SHRINK_STEPS) {
        float scale =
            ((1.0F - effect->age * (1.0F / EFFECT_GUN_BLAST_SHRINK_STEPS)) *
                 1.2F +
             0.9F) *
            1.5F;
        matrix_load_at(&camera_matrices.rotation, &position->x);
        matrix_scale(scale, scale, scale);
        matrix_current_get(&matrix);
        mesh_queue(effect->other->model, 0, 0x1c, &matrix, 1.0F,
                   DRAW_GROUP_FRAME);
    }
    if (effect->age < EFFECT_GUN_BLAST_BURST_STEPS) {
        float alpha =
            1.0F - effect->age * (1.0F / EFFECT_GUN_BLAST_BURST_STEPS);
        for (short pass = 0; pass < 2; pass++) {
            float x, y, z;
            if (pass > 0) {
                x = gone * (TURN_RADIANS / 8);
                y = gone * (TURN_RADIANS / 12);
                z = gone * QUARTER_TURN_RADIANS;
            } else {
                x = gone * (TURN_RADIANS / 12);
                y = gone * QUARTER_TURN_RADIANS;
                z = gone * (TURN_RADIANS / 8);
            }
            matrix_load_at(&effect->unit->matrices[0], &position->x);
            matrix_rotate_z_radians(z);
            matrix_rotate_y_radians(y);
            matrix_rotate_x_radians(x);
            matrix_scale(4.0F, 4.0F, 4.0F);
            matrix_current_get(&matrix);
            mesh_queue(effect->other->model, 0, 0x1d, &matrix, alpha,
                       DRAW_GROUP_FRAME);
        }
    }
}

// use the gun blast pattern with the effect model's meshes. mesh 0x17 stands in
// part 0's space, mesh 0x16 faces the camera and mesh 2 stands in the unit's
void effect_army_gun_burst_draw(Effect *effect)
{
    float per_step = 1.0F / effect->life;
    float gone = (effect->age - 1) * per_step;
    effect->life = EFFECT_GUN_BLAST_LIFE;
    __declspec(align(16)) Matrix matrix;
    if (effect->age < EFFECT_GUN_BLAST_BURST_STEPS) {
        float t = effect->age * (1.0F / EFFECT_GUN_BLAST_BURST_STEPS);
        float alpha = (1.0F - t) * 0.6F;
        float scale = t * 2.5F + 1.0F;
        float *angles = &effect->army_gun_burst.copy_turns[0];
        for (int i = 0; i < EFFECT_GUN_BLAST_COPIES; i++) {
            matrix_load_at(&effect->unit->matrices[0], &effect->position.x);
            matrix_product(&matrix_current,
                           &effect->unit->matrices[UNIT_OWN_MATRICES + 0],
                           &matrix_current);
            Vector toward;
            // @bug logic: transforming z as a point adds translation to the
            // direction. toward then points away from the world origin
            matrix_transform_point(&matrix_current, &toward.x, &axis_z.x);
            matrix_rotate_x_radians(angles[0]);
            matrix_rotate_z_radians(angles[1]);
            matrix_scale(1.0F, scale, 1.0F);
            matrix_current_get(&matrix);
            vector_set_length(&toward, &toward, t * 0.5F);
            Vector at;
            vector_add(&at, &toward, &effect->position);
            matrix.m[12] = at.x;
            matrix.m[13] = at.y;
            matrix.m[14] = at.z;
            mesh_queue(effect->model, 0, 0x17, &matrix, alpha,
                       DRAW_GROUP_FRAME);
            angles += 2;
        }
    }
    if (effect->age < EFFECT_GUN_BLAST_GROW_STEPS) {
        float scale = effect->age * (1.0F / EFFECT_GUN_BLAST_GROW_STEPS);
        float alpha;
        if (effect->age < EFFECT_GUN_BLAST_GROW_OPAQUE_STEPS) {
            alpha = 1.0F;
        } else {
            alpha = 1.0F - (effect->age - EFFECT_GUN_BLAST_GROW_OPAQUE_STEPS) *
                               (1.0F / (EFFECT_GUN_BLAST_GROW_STEPS -
                                        EFFECT_GUN_BLAST_GROW_OPAQUE_STEPS));
        }
        scale = (scale * 1.2F + 0.1F) * 3.0F;
        matrix_load_at(&camera_matrices.rotation, &effect->position.x);
        matrix_scale(scale, scale, scale);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0x16, &matrix, alpha, DRAW_GROUP_FRAME);
    }
    if (effect->age < EFFECT_GUN_BLAST_SHRINK_STEPS) {
        float scale =
            ((1.0F - effect->age * (1.0F / EFFECT_GUN_BLAST_SHRINK_STEPS)) *
                 1.2F +
             0.9F) *
            1.5F;
        matrix_load_at(&camera_matrices.rotation, &effect->position.x);
        matrix_scale(scale, scale, scale);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0x16, &matrix, 1.0F, DRAW_GROUP_FRAME);
    }
    if (effect->age < EFFECT_GUN_BLAST_BURST_STEPS) {
        float alpha =
            1.0F - effect->age * (1.0F / EFFECT_GUN_BLAST_BURST_STEPS);
        for (short pass = 0; pass < 2; pass++) {
            float x, y, z;
            if (pass > 0) {
                x = gone * (TURN_RADIANS / 8);
                y = gone * (TURN_RADIANS / 12);
                z = gone * QUARTER_TURN_RADIANS;
            } else {
                x = gone * (TURN_RADIANS / 12);
                y = gone * QUARTER_TURN_RADIANS;
                z = gone * (TURN_RADIANS / 8);
            }
            matrix_load_at(&effect->unit->matrices[0], &effect->position.x);
            matrix_rotate_z_radians(z);
            matrix_rotate_y_radians(y);
            matrix_rotate_x_radians(x);
            matrix_scale(4.0F, 4.0F, 4.0F);
            matrix_current_get(&matrix);
            mesh_queue(effect->model, 0, 2, &matrix, alpha, DRAW_GROUP_FRAME);
        }
    }
}

#define EFFECT_ARMY_GUN_PUFFS_FADE_AGE 16

void effect_army_gun_smoke_draw(Effect *effect)
{
    float t = effect->age * (1.0F / effect->life);
    float alpha;
    if (effect->age < EFFECT_ARMY_GUN_PUFFS_FADE_AGE) {
        alpha = 1.0F;
    } else {
        // @hack redundant: a barrier, which orders nothing the code needs
        _ReadWriteBarrier();
        alpha =
            1.0F - (effect->age - EFFECT_ARMY_GUN_PUFFS_FADE_AGE) *
                       (1.0F / (effect->life - EFFECT_ARMY_GUN_PUFFS_FADE_AGE));
    }
    float grow = t * 0.3F + 1.0F;
    unsigned short *meshes = &effect->army_gun_puffs_words.puff_meshes[0];
    const float *angles = &effect->army_gun_puffs.puff_turns[0];
    for (unsigned i = 0; i < EFFECT_ARMY_GUN_SMOKE_PUFFS;
         i++, angles++, meshes++) {
        Vector *size = &effect->army_gun_puffs.puff_sizes[i];
        Vector scale;
        Vector &scale_alias = scale;
        scale.x = size->x;
        scale.y = size->y;
        scale_alias.z = size->z;
        vector_scale(&scale, &scale, grow);
        matrix_load_at(&camera_matrices.rotation,
                       &effect->army_gun_puffs.puff_points[i].x);
        matrix_rotate_z_radians(*angles);
        matrix_scale_by(&scale.x);
        __declspec(align(16)) Matrix matrix;
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, *meshes, &matrix, alpha, DRAW_GROUP_FRAME);
    }
}
