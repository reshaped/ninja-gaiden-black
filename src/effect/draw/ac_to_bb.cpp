// the draws of EFFECT_SWAT_FLASH, EFFECT_ARMY, EFFECT_UFO, EFFECT_TANK,
// EFFECT_HELI, EFFECT_TRUCK_SHOT and EFFECT_HITODAMA

#include <math.h>
#include <stdlib.h>
#include "actor/actor.h"
#include "camera/view.h"
#include "character/player.h"
#include "collision/probe.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "effect/matrix.h"
#include "effect/trail.h"
#include "file/loaded.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/mesh_queue.h"
#include "render/point_set.h"
#include "render/texture_animation.h"
#include "render/vertex_draw.h"
#include "system/main.h"
#include "unit/unit.h"

void effect_tank_muzzle_flare_draw(Effect *effect);

// the flash is flat on the screen, over the unit's position
void effect_swat_flash_draw(Effect *effect)
{
    Model *model = (Model *)loaded_files[LOADED_MODEL].data;
    effect->fade = 1.0F - effect->age * (1.0F / effect->life);
    if (!world_paused) {
        // @hack spelling: random_around appears expanded, and each clamp
        // stores back through ?:. a random_around call and two ifs express the
        // same steps
        effect->fade += (random_fraction() - 0.5F) * 0.08F;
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
    float *position = effect->unit->position;
    point_transform_inline(&point.x, position, &to_screen);
    // @bug logic: no check for zero or negative w. behind the camera, a
    // negative w mirrors the flash across the centre of the screen
    vector_scale_all(&point, &point, 1.0F / point.w);
    int x = float_to_int(present_parameters.BackBufferWidth *
                         ((point.x + 1.0F) * 0.5F));
    int y = float_to_int(present_parameters.BackBufferHeight *
                         (1.0F - (point.y + 1.0F) * 0.5F));
    __declspec(align(16)) Matrix matrix;
    matrix_screen_point(&matrix, SCREEN_POINT_DISTANCE, 1.0F, x, y);
    mesh_queue(model, 0, 0x7f, &matrix, effect->fade * 0.8F, DRAW_GROUP_FRAME);
}

// the steps over which a burst's meshes on the ground grow and fade
#define EFFECT_ARMY_GROW_STEPS 30
// the steps through which EFFECT_ARMY_ROCKET_BURST's flash holds its alpha
#define EFFECT_ARMY_HOLD_STEPS 10

void effect_army_draw(Effect *effect)
{
    switch (effect->army_words.state) {
    case EFFECT_ARMY_GRENADE:
    case EFFECT_ARMY_ROCKET_BURST: {
        if (!effect->other) {
            return;
        }
        float t =
            effect->army_words.burst_steps * (1.0F / EFFECT_ARMY_GROW_STEPS);
        float alpha = 1.0F - t;
        // @hack redundant: the clamp at 1, which 1 - t never passes
        if (alpha > 1.0F) {
            alpha = 1.0F;
        } else if (alpha < 0.0F) {
            alpha = 0.0F;
        }
        Vector to;
        int tilt;
        int turn;
        camera_facing(&effect->position, &to, &tilt, &turn);
        matrix_load_base();
        matrix_rotate_y(turn);
        __declspec(align(16)) Matrix turned;
        matrix_current_get(&turned);
        Vector position;
        vector_copy3(&position, &effect->position);
        __declspec(align(16)) Matrix matrix;
        if (effect->army_words.ground_found) {
            float scale = t * 4.5F + 0.3F;
            matrix_load(&turned);
            matrix_move(&effect->position.x);
            matrix_scale(scale, scale, scale);
            matrix_current_get(&matrix);
            // @bug memory: here and for mesh 0x7f below, the node is read
            // untested. for a model with no node of the mesh, model_node_find
            // returns null, and the draw reads states through it
            mesh_queue_unculled(
                effect->other->model,
                model_node_find(effect->other->model, 0x27)->states, 0x27,
                &matrix, alpha);
            mesh_queue_unculled(
                effect->other->model,
                model_node_find(effect->other->model, 0x28)->states, 0x28,
                &matrix, alpha);
        }
        if (effect->army_words.state == EFFECT_ARMY_ROCKET_BURST) {
            Vector view;
            vector_subtract(&view, &camera.position, &camera.target);
            if (vector_dot(&to, &view) < 0.0F) {
                return;
            }
            if (probe_segment_any_sight(&position.x, &camera.position.x)) {
                return;
            }
            matrix_push_base();
            matrix_product(&matrix_current, &matrix_current,
                           &camera_matrices.view);
            matrix_product(&matrix_current, &matrix_current,
                           &camera_matrices.plain_projection);
            __declspec(align(16)) Matrix to_screen;
            matrix_current_get(&to_screen);
            matrix_pop(1);
            Vector point;
            point_transform(&point.x, &position.x, &to_screen);
            float inverse = 1.0F / point.w;
            vector_scale_all(&point, &point, inverse);
            // @hack type: x and y use short, though int fits their
            // float_to_int results
            short x = float_to_int(present_parameters.BackBufferWidth *
                                   ((point.x + 1.0F) * 0.5F));
            short y = float_to_int(present_parameters.BackBufferHeight *
                                   (1.0F - (point.y + 1.0F) * 0.5F));
            float size = inverse * 4.0F;
            float fade;
            if (effect->army_words.burst_steps < EFFECT_ARMY_HOLD_STEPS) {
                fade = 0.8F;
            } else {
                fade = (1.0F - (float)(effect->army_words.burst_steps -
                                       EFFECT_ARMY_HOLD_STEPS) /
                                   (effect->life - EFFECT_ARMY_HOLD_STEPS)) *
                       0.8F;
            }
            matrix_screen_point(&matrix, SCREEN_POINT_DISTANCE, size, x, y);
            // @hack redundant: a product with matrix_base, the identity
            matrix_load_base();
            matrix_product(&matrix_current, &matrix_current, &matrix);
            matrix_current_get(&matrix);
            Model *model = (Model *)loaded_files[LOADED_MODEL].data;
            mesh_queue_unculled(model, model_node_find(model, 0x7f)->states,
                                0x7f, &matrix, fade);
        }
        return;
    }
    case EFFECT_ARMY_ROCKET_FLIGHT: {
        if (effect->other->move == 6 || effect->other->move == 0x13) {
            return;
        }
        Vector to;
        int tilt;
        int turn;
        camera_facing(&effect->position, &to, &tilt, &turn);
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_rotate_x(tilt);
        matrix_scale_by(&effect->army_rocket_flight.facing_scale.x);
        matrix_move(&effect->position.x);
        __declspec(align(16)) Matrix facing;
        matrix_current_get(&facing);
        matrix_load_base();
        matrix_rotate_z_radians(effect->angles[2]);
        matrix_rotate_y_radians(effect->angles[1]);
        matrix_rotate_x_radians(effect->angles[0]);
        matrix_scale_by(&effect->army_rocket_flight.tail_scale.x);
        matrix_move(&effect->position.x);
        __declspec(align(16)) Matrix turned;
        matrix_current_get(&turned);
        mesh_queue(effect->model, 0, 4, &facing,
                   effect->army_rocket_flight.facing_scale.w, DRAW_GROUP_FRAME);
        // @bug memory: where no node was free for effect_army_start, nodes[0]
        // is null, and the draw reads through it
        if (effect->nodes[0]->animations && !world_paused) {
            texture_animations_tick(effect->nodes[0]->animations);
        }
        texture_animations_queue(&effect->nodes[0]->states,
                                 effect->nodes[0]->animations);
        mesh_queue(effect->model, effect->nodes[0]->states, 1, &turned,
                   effect->army_rocket_flight.tail_scale.w, DRAW_GROUP_FRAME);
        return;
    }
    case EFFECT_ARMY_MUZZLE_FLASH:
        effect_muzzle_flash_draw(effect);
        return;
    case EFFECT_ARMY_GUN_BURST:
        effect_army_gun_burst_draw(effect);
        return;
    case EFFECT_ARMY_GUN_SMOKE:
        effect_army_gun_smoke_draw(effect);
        return;
    }
}

// the kind of the trail whose buffer an EFFECT_UFO_BEAM builds its strip in
#define EFFECT_UFO_TRAIL_KIND TRAIL_BANDS
// the age from which an EFFECT_UFO_BEAM draws
#define EFFECT_UFO_FIRST_AGE 2

// the beam is a line to heads[0] and a strip that fans from the muzzle through
// the heads
void effect_ufo_draw(Effect *effect)
{
    switch (effect->ufo_words.state) {
    case EFFECT_UFO_TURNING_PAIR: {
        Vector to;
        int tilt;
        int turn;
        camera_facing(&effect->position, &to, &tilt, &turn);
        // @hack redundant: to normalized, which camera_facing made one long
        vector_normalize(&to, &to);
        Vector toward;
        vector_scale(&toward, &to, 0.1F);
        Vector point;
        vector_add(&point, &effect->position, &toward);
        // @hack type: narrow tilt from int to short before converting
        // to radians
        float roll = (short)tilt * ANGLE_TO_RADIANS;
        float width = effect->ufo_turning_pair.width;
        float length = effect->ufo_turning_pair.length;
        float turn_by = effect->ufo_turning_pair.turn;
        matrix_load_base();
        matrix_rotate_y_radians(QUARTER_TURN_RADIANS);
        matrix_rotate_y_radians(turn_by);
        matrix_rotate_z_radians(roll);
        Vector axis;
        matrix_current_transform_point(&axis.x, &axis_x.x);
        matrix_scale(width, width, length);
        matrix_move(&point.x);
        __declspec(align(16)) Matrix matrix;
        matrix_current_get(&matrix);
        vector_normalize(&axis, &axis);
        float face_on = fabs(vector_dot_inline(&to, &axis));
        float alpha = (face_on * effect->unit->alpha);
        mesh_queue(effect->model, 0, 0x20, &matrix, alpha, DRAW_GROUP_FRAME);
        mesh_queue(effect->model, 0, 0x20, &matrix, alpha, DRAW_GROUP_BUFFER);
        // @hack redundant: width and length read again, which they hold
        width = effect->ufo_turning_pair.width;
        length = effect->ufo_turning_pair.length;
        turn_by = (effect->ufo_turning_pair.turn - HALF_TURN_RADIANS);
        matrix_load_base();
        matrix_rotate_y_radians(QUARTER_TURN_RADIANS);
        matrix_rotate_y_radians(turn_by);
        matrix_rotate_z_radians(-roll);
        matrix_scale(width, width, length);
        matrix_move(&point.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0x20, &matrix, alpha, DRAW_GROUP_FRAME);
        mesh_queue(effect->model, 0, 0x20, &matrix, alpha, DRAW_GROUP_BUFFER);
        alpha = (1.0F - face_on) * effect->unit->alpha;
        width = effect->ufo_turning_pair.facing_size;
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_rotate_x(tilt);
        matrix_scale(width, width, width);
        matrix_move(&point.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0x1f, &matrix, alpha, DRAW_GROUP_FRAME);
        mesh_queue(effect->model, 0, 0x1f, &matrix, alpha, DRAW_GROUP_BUFFER);
        break;
    }
    case EFFECT_UFO_BEAM_HIT: {
        vector_copy3(&effect->position, &units[0].points[0]);
        float alpha = effect->ufo_beam_hit.alpha;
        Vector to;
        int tilt;
        int turn;
        camera_facing(&effect->position, &to, &tilt, &turn);
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_rotate_x(tilt);
        matrix_scale(2.0F, 2.0F, 2.0F);
        matrix_move(&effect->position.x);
        __declspec(align(16)) Matrix matrix;
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, 0, 0x1b, &matrix, alpha);
        break;
    }
    case EFFECT_UFO_BEAM: {
        float alphas[EFFECT_UFO_STRIP_POINTS_MOST] = {120.0F, 100.0F, 60.0F,
                                                      30.0F,  10.0F,  0.0F};
        // @bug arithmetic: the line's alphas, 400 and 300, pass 255. color_pack
        // keeps only their low eight bits. the line's ends draw at alphas of
        // 144 and 44
        Vector start_color = {0.0F, 192.0F, 255.0F, 400.0F};
        Vector end_color = {0.0F, 192.0F, 255.0F, 300.0F};
        // @hack redundant: the loop overwrites both colour vectors' w
        // components before reading them
        Vector near_color = {0.0F, 128.0F, 192.0F, 400.0F};
        Vector far_color = {0.0F, 128.0F, 192.0F, 300.0F};
        if (effect->age < EFFECT_UFO_FIRST_AGE) {
            break;
        }
        Vector seen;
        point_transform(&seen.x, &effect->position.x, &camera_matrices.view);
        Trail *trail = unit_trail_find(effect->unit, EFFECT_UFO_TRAIL_KIND);
        if (!trail) {
            break;
        }
        PointSet *set = point_set_add(2);
        if (!set) {
            break;
        }
        set->points[0].x = effect->position.x;
        set->points[0].y = effect->position.y;
        set->points[0].z = effect->position.z;
        set->points[0].color = color_pack(&start_color.x);
        set->points[1].x = effect->ufo.heads[0].x;
        set->points[1].y = effect->ufo.heads[0].y;
        set->points[1].z = effect->ufo.heads[0].z;
        set->points[1].color = color_pack(&end_color.x);
        set->blend_mode = BLEND_MODE_ADD_ALPHA;
        set->width = 2.0F;
        // @hack redundant: strip_length, which point_set_add set to 2
        set->strip_length = 2;
        set->depth_test = 1;
        set->kind = POINT_SET_STRIPS;
        DrawItem item;
        item.argument = (DrawArgument)set;
        item.function = DRAW_CALLBACK(point_set_draw);
        item.key.depth = seen.z;
        draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FAR_FIRST);
        draw_queue_add(DRAW_GROUP_BUFFER, &item, DRAW_FAR_FIRST);
        if (effect->ufo_words.strip_points > 1) {
            EffectVertex *vertices = (EffectVertex *)trail->buffer;
            EffectVertex *vertex = vertices;
            for (int i = 0; i < effect->ufo_words.strip_points; i++) {
                near_color.w = far_color.w = alphas[i];
                vertex->x = effect->position.x;
                vertex->y = effect->position.y;
                vertex->z = effect->position.z;
                vertex->color = color_pack(&near_color.x);
                // @hack spelling: here and below, the code writes v before u
                // and v1 before u1, against the field order
                vertex->v = 0.0F;
                vertex->u = 0.0F;
                vertex->v1 = 0.0F;
                vertex->u1 = 0.0F;
                vertex++;
                vertex->x = effect->ufo.heads[i].x;
                vertex->y = effect->ufo.heads[i].y;
                vertex->z = effect->ufo.heads[i].z;
                vertex->color = color_pack(&far_color.x);
                vertex->v = 0.0F;
                vertex->u = 0.0F;
                vertex->v1 = 0.0F;
                vertex->u1 = 0.0F;
                vertex++;
            }
            VertexDraw *draw = &trail->samples[0].draws[0];
            // @bug logic: strip_points pairs give strip_points * 2 - 2
            // triangles. count drops two more, omitting the last pair. two
            // pairs draw nothing
            draw->count = effect->ufo_words.strip_points * 2 - 4;
            draw->vertices = vertices;
            draw->matrix = &matrix_base;
            draw->texture = 0;
            draw->alpha_texture = 0;
            draw->blend_mode = BLEND_MODE_ADD_ALPHA;
            draw->combiner = COMBINER_TEXTURE;
            draw->depth_test = 1;
            draw->blend_op = BLEND_OP_ADD;
            item.argument = (DrawArgument)draw;
            item.function = DRAW_CALLBACK(vertex_strip_draw);
            // @hack redundant: item already holds this depth
            item.key.depth = seen.z;
            draw_queue_roots[DRAW_GROUP_FRAME][DRAW_FAR_FIRST] =
                draw_queue_node_add(
                    draw_queue_roots[DRAW_GROUP_FRAME][DRAW_FAR_FIRST], &item,
                    DRAW_FAR_FIRST);
            draw_queue_roots[DRAW_GROUP_BUFFER][DRAW_FAR_FIRST] =
                draw_queue_node_add(
                    draw_queue_roots[DRAW_GROUP_BUFFER][DRAW_FAR_FIRST], &item,
                    DRAW_FAR_FIRST);
        }
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 6]);
        __declspec(align(16)) Matrix matrix;
        matrix_current_get(&matrix);
        matrix.m[12] = effect->position.x;
        matrix.m[13] = effect->position.y;
        matrix.m[14] = effect->position.z;
        mesh_queue_unculled(effect->model, 0, 0x19, &matrix,
                            effect->ufo.muzzle_scale.w);
        mesh_queue(effect->model, 0, 0x19, &matrix, effect->ufo.muzzle_scale.w,
                   DRAW_GROUP_BUFFER);
        // @bug memory: where no node was free for effect_ufo_start, nodes[0] is
        // null, and the draw reads through it
        if (effect->nodes[0]->animations && !world_paused) {
            texture_animations_tick(effect->nodes[0]->animations);
        }
        texture_animations_queue(&effect->nodes[0]->states,
                                 effect->nodes[0]->animations);
        Vector to;
        int tilt;
        int turn;
        camera_facing(&effect->ufo.heads[0], &to, &tilt, &turn);
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_move(&effect->ufo.heads[0].x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, effect->nodes[0]->states, 0x1a,
                            &matrix, effect->ufo.end_scale.w);
        mesh_queue(effect->model, effect->nodes[0]->states, 0x1a, &matrix,
                   effect->ufo.end_scale.w, DRAW_GROUP_BUFFER);
        break;
    }
    }
}

// an EFFECT_UFO_TURNING_PAIR as effect_ufo_draw draws it, but at the effect's
// own point, and without the unit's alpha
void effect_ufo_immediate_draw(Effect *effect)
{
    switch (effect->ufo_turning_pair_words.state) {
    case EFFECT_UFO_TURNING_PAIR: {
        Vector to;
        int tilt;
        int turn;
        camera_facing(&effect->position, &to, &tilt, &turn);
        // @hack redundant: toward, which nothing reads
        Vector toward;
        vector_scale(&toward, &to, 0.1F);
        Vector position;
        vector_copy3(&position, &effect->position);
        // @hack type: narrow tilt from int to short before converting
        // to radians
        float roll = (short)tilt * ANGLE_TO_RADIANS;
        const EffectUfoTurningPair *pair = &effect->ufo_turning_pair;
        float width = pair->width;
        float length = pair->length;
        float turn_by = pair->turn;

        matrix_load_base();
        matrix_rotate_y_radians(QUARTER_TURN_RADIANS);
        matrix_rotate_y_radians(turn_by);
        matrix_rotate_z_radians(roll);
        matrix_scale(width, width, length);
        Vector axis;
        matrix_current_transform_point(&axis.x, &axis_x.x);
        matrix_move(&position.x);
        __declspec(align(16)) Matrix matrix;
        matrix_current_get(&matrix);
        vector_normalize(&axis, &axis);
        float alpha = fabsf(vector_dot_inline(&to, &axis));
        // @bug memory: nodes[0], [1] or [2] is null if no node was free for
        // effect_ufo_start. the draw reads through it here and below
        ModelNode *first_copy = effect->nodes[0];
        first_copy->alpha = alpha;
        // @bug memory: here and below, where matrix_pool is spent, the node's
        // matrix is null. mesh_draw can hand it to D3DDevice::SetTransform,
        // which reads the world matrix through it
        first_copy->matrix = matrix_pool_add(&matrix);
        mesh_draw(first_copy->mesh, first_copy->matrix, 0, first_copy->alpha);

        turn_by = pair->turn - HALF_TURN_RADIANS;
        // @hack redundant: width and length read again, which they hold
        width = pair->width;
        length = pair->length;
        matrix_load_base();
        matrix_rotate_y_radians(QUARTER_TURN_RADIANS);
        matrix_rotate_y_radians(turn_by);
        matrix_rotate_z_radians(-roll);
        matrix_scale(width, width, length);
        matrix_move(&position.x);
        matrix_current_get(&matrix);
        ModelNode *second_copy = effect->nodes[1];
        second_copy->alpha = alpha;
        second_copy->matrix = matrix_pool_add(&matrix);
        mesh_draw(second_copy->mesh, second_copy->matrix, 0,
                  second_copy->alpha);

        width = pair->facing_size;
        float rest = 1.0F - alpha;
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_rotate_x(tilt);
        matrix_scale(width, width, width);
        matrix_move(&position.x);
        matrix_current_get(&matrix);
        ModelNode *facing_node = effect->nodes[2];
        facing_node->alpha = rest;
        facing_node->matrix = matrix_pool_add(&matrix);
        mesh_draw(facing_node->mesh, facing_node->matrix, 0,
                  facing_node->alpha);
        break;
    }
    }
}

void effect_tank_draw(Effect *effect)
{
    switch (effect->tank_words.state) {
    case EFFECT_TANK_MUZZLE_FLASH:
        effect_muzzle_flash_draw(effect);
        break;
    case EFFECT_TANK_MUZZLE_FLARE:
        effect_tank_muzzle_flare_draw(effect);
        break;
    }
}

#define EFFECT_TANK_FADE_IN_STEPS 6

// the flare is flat on the screen, over the effect's point
void effect_tank_muzzle_flare_draw(Effect *effect)
{
    Vector point;
    vector_copy3(&point, &effect->position);
    Vector to_camera;
    vector_subtract(&to_camera, &camera.position, &point);
    Vector facing;
    vector_subtract(&facing, &camera.position, &camera.target);
    if (vector_dot_inline(&to_camera, &facing) < 0.0F) {
        return;
    }
    if (probe_segment_any_sight(&point.x, &camera.position.x)) {
        return;
    }
    matrix_push_base();
    matrix_product(&matrix_current, &matrix_current, &camera_matrices.view);
    matrix_product(&matrix_current, &matrix_current,
                   &camera_matrices.plain_projection);
    __declspec(align(16)) Matrix to_screen;
    matrix_current_get(&to_screen);
    matrix_pop(1);
    Vector screen;
    point_transform_inline(&screen.x, &point.x, &to_screen);
    float inverse = 1.0F / screen.w;
    vector_scale_all(&screen, &screen, inverse);
    // @hack type: x and y hold screen coordinates as short rather than int
    short x = float_to_int(present_parameters.BackBufferWidth *
                           ((screen.x + 1.0F) * 0.5F));
    short y = float_to_int(present_parameters.BackBufferHeight *
                           (1.0F - (screen.y + 1.0F) * 0.5F));
    float scale = inverse * 25.0F;
    float alpha;
    if (effect->age < EFFECT_TANK_FADE_IN_STEPS) {
        alpha = effect->age * (1.0F / EFFECT_TANK_FADE_IN_STEPS);
    } else {
        // @bug logic: fade uses the full age divided by the 18 steps left after
        // fade-in. at age 6 alpha jumps from 5/6 to 2/3. the flare disappears
        // at age 18, six steps early
        alpha = 1.0F -
                effect->age / (float)(effect->life - EFFECT_TANK_FADE_IN_STEPS);
    }
    __declspec(align(16)) Matrix matrix;
    matrix_screen_point(&matrix, SCREEN_POINT_DISTANCE, scale, x, y);
    // @hack redundant: a product with matrix_base, the identity
    matrix_load_base();
    matrix_product(&matrix_current, &matrix_current, &matrix);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x11, &matrix, alpha, DRAW_GROUP_FRAME);
}

// an EFFECT_HELI_ROCKET_BURST ends once the sphere of this radius about its
// unit is out of view
#define EFFECT_HELI_VIEW_RADIUS 3.0F
// from this age a burst can also end while the game is busy: while a frame's
// load passes EFFECT_HELI_BUSY_LOAD percent and more bursts run than the
// maximum below. the burst that would end soonest goes
#define EFFECT_HELI_BUSY_AGE 5
#define EFFECT_HELI_BUSY_LOAD 97.0F
#define EFFECT_HELI_BUSY_MOST 3
#define EFFECT_HELI_BUSY_MOST_DOWN 1 // with the player down
// the squared distance from the camera past which a burst doesn't draw
#define EFFECT_HELI_FAR_SQUARED 400.0F

// the draw can release an EFFECT_HELI_ROCKET_BURST, with its unit's actors
void effect_heli_draw(Effect *effect)
{
    switch (effect->heli_words.state) {
    case EFFECT_HELI_MUZZLE_FLASH:
        effect_muzzle_flash_draw(effect);
        break;
    case EFFECT_HELI_ROCKET_FLIGHT: {
        Vector to;
        int tilt;
        int turn;
        camera_facing(&effect->position, &to, &tilt, &turn);
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_rotate_x(tilt);
        matrix_scale_by(&effect->heli_rocket_flight.facing_scale.x);
        matrix_move(&effect->position.x);
        __declspec(align(16)) Matrix facing;
        matrix_current_get(&facing);
        matrix_load_base();
        matrix_rotate_z_radians(effect->angles[2]);
        matrix_rotate_y_radians(effect->angles[1]);
        matrix_rotate_x_radians(effect->angles[0]);
        matrix_scale_by(&effect->heli_rocket_flight.tail_scale.x);
        matrix_move(&effect->position.x);
        __declspec(align(16)) Matrix turned;
        matrix_current_get(&turned);
        mesh_queue(effect->model, 0, 0x22, &facing,
                   effect->heli_rocket_flight.facing_scale.w, DRAW_GROUP_FRAME);
        // @bug memory: where no node was free for effect_heli_start, nodes[0]
        // is null, and the draw reads through it
        if (effect->nodes[0]->animations && !world_paused) {
            texture_animations_tick(effect->nodes[0]->animations);
        }
        texture_animations_queue(&effect->nodes[0]->states,
                                 effect->nodes[0]->animations);
        mesh_queue(effect->model, effect->nodes[0]->states, 0x1e, &turned,
                   effect->heli_rocket_flight.tail_scale.w, DRAW_GROUP_FRAME);
        break;
    }
    case EFFECT_HELI_ROCKET_BURST: {
        Vector point;
        vector_copy3(&point, &effect->unit->positions[0]);
        point.w = EFFECT_HELI_VIEW_RADIUS;
        if (!camera_sphere_visible(&point)) {
            actors_release_unit(effect->unit);
            effect_release(effect);
            return;
        }
        if (effect->age >= EFFECT_HELI_BUSY_AGE) {
            int most;
            if (player_down()) {
                most = EFFECT_HELI_BUSY_MOST_DOWN;
            } else {
                most = EFFECT_HELI_BUSY_MOST;
            }
            if (most < effects_count_timed(EFFECT_HELI,
                                           EFFECT_HELI_ROCKET_BURST) &&
                (system_state.cpu_load > EFFECT_HELI_BUSY_LOAD ||
                 system_state.gpu_load > EFFECT_HELI_BUSY_LOAD) &&
                effect_find_soonest_ending(
                    EFFECT_HELI, EFFECT_HELI_ROCKET_BURST) == effect) {
                actors_release_unit(effect->unit);
                effect_release(effect);
                return;
            }
        }
        // @hack redundant: the point copied again, which holds it already
        vector_copy3(&point, &effect->unit->positions[0]);
        point.y += 0.15F;
        Vector to_camera;
        vector_subtract(&to_camera, &camera.position, &point);
        Vector facing;
        vector_subtract(&facing, &camera.position, &camera.target);
        if (vector_dot(&to_camera, &facing) < 0.0F) {
            return;
        }
        if (vector_length_squared(&to_camera) > EFFECT_HELI_FAR_SQUARED) {
            return;
        }
        if (probe_segment_any_sight(&point.x, &camera.position.x)) {
            return;
        }
        float alpha = 1.0F - (1.0F / effect->life) * effect->age;
        if (!world_paused) {
            alpha = random_around(alpha, 0.08F);
            if (alpha > 1.0F) {
                alpha = 1.0F;
            } else if (alpha < 0.0F) {
                alpha = 0.0F;
            }
        }
        matrix_push_base();
        matrix_product(&matrix_current, &matrix_current, &camera_matrices.view);
        matrix_product(&matrix_current, &matrix_current,
                       &camera_matrices.plain_projection);
        __declspec(align(16)) Matrix to_screen;
        matrix_current_get(&to_screen);
        matrix_pop(1);
        Vector screen;
        point_transform(&screen.x, &point.x, &to_screen);
        // @hack redundant: inverse already holds 1 / screen.w
        float inverse = 1.0F / screen.w;
        vector_scale_all(&screen, &screen, 1.0F / screen.w);
        int x = float_to_int(present_parameters.BackBufferWidth *
                             ((screen.x + 1.0F) * 0.5F));
        int y = float_to_int(present_parameters.BackBufferHeight *
                             (1.0F - (screen.y + 1.0F) * 0.5F));
        __declspec(align(16)) Matrix matrix;
        matrix_screen_point(&matrix, SCREEN_POINT_DISTANCE, inverse * 4.0F, x,
                            y);
        mesh_queue(effect->model, 0, 0x13, &matrix, alpha * 0.9F,
                   DRAW_GROUP_FRAME);
        break;
    }
    case EFFECT_HELI_ROUND: {
        if (effect->life <= 0) {
            return;
        }
        // the mesh shows over the unit's position, but only while the camera
        // sees this point above it
        Vector point;
        vector_copy3(&point, &effect->unit->positions[0]);
        point.y += 0.5F;
        Vector to_camera;
        vector_subtract(&to_camera, &camera.position, &point);
        Vector facing;
        vector_subtract(&facing, &camera.position, &camera.target);
        if (vector_dot(&to_camera, &facing) < 0.0F) {
            return;
        }
        if (probe_segment_any_sight(&point.x, &camera.position.x)) {
            return;
        }
        float alpha = 1.0F - (1.0F / effect->life) * effect->age;
        if (!world_paused) {
            alpha = random_around(alpha, 0.08F);
            if (alpha > 1.0F) {
                alpha = 1.0F;
            } else if (alpha < 0.0F) {
                alpha = 0.0F;
            }
        }
        matrix_push_base();
        matrix_product(&matrix_current, &matrix_current, &camera_matrices.view);
        matrix_product(&matrix_current, &matrix_current,
                       &camera_matrices.plain_projection);
        __declspec(align(16)) Matrix to_screen;
        matrix_current_get(&to_screen);
        matrix_pop(1);
        Vector screen;
        point_transform(&screen.x, effect->unit->position, &to_screen);
        // @hack redundant: inverse holds 1 / screen.w, but the scale call
        // divides again
        float inverse = 1.0F / screen.w;
        vector_scale_all(&screen, &screen, 1.0F / screen.w);
        int x = float_to_int(present_parameters.BackBufferWidth *
                             ((screen.x + 1.0F) * 0.5F));
        int y = float_to_int(present_parameters.BackBufferHeight *
                             (1.0F - (screen.y + 1.0F) * 0.5F));
        __declspec(align(16)) Matrix matrix;
        matrix_screen_point(&matrix, SCREEN_POINT_DISTANCE, inverse * 6.0F, x,
                            y);
        mesh_queue(effect->model, 0, 0x13, &matrix, alpha * 0.9F,
                   DRAW_GROUP_FRAME);
        break;
    }
    default:
        return;
    }
}

void effect_truck_shot_draw(Effect *effect)
{
    switch (effect->truck_shot_words.state) {
    case EFFECT_TRUCK_SHOT_MUZZLE_FLASH:
        effect_muzzle_flash_draw(effect);
        break;
    }
}

void effect_hitodama_draw(Effect *effect)
{
    // @hack spelling: cases 1 and 2 have separate break statements. case 1:
    // case 2: can share one
    switch (effect->hitodama_words.state) {
    case EFFECT_HITODAMA_PULSE:
        effect_hitodama_pulse_draw(effect);
        break;
    case 1:
        break;
    case 2:
        break;
    default:
        effect_release(effect);
        break;
    }
}
