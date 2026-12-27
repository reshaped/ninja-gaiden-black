// the draws of EFFECT_ENMY_BL, EFFECT_ITEM_GLOW, EFFECT_DRAGN, EFFECT_ARW01_HIT
// and EFFECT_RAY_FLARE, and the draw that EFFECT_ARMY, EFFECT_TANK, EFFECT_HELI
// and EFFECT_TRUCK_SHOT share

#include <math.h>
#include "camera/view.h"
#include "collision/probe.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "effect/matrix.h"
#include "game/play.h"
#include "lighting/fog.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/float_cast.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/mesh_queue.h"
#include "stage/ids.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// meshes 0x34 and 0x35 follow the unit at a height of 0.1. their yaw faces the
// camera from the unit's starting position
void effect_enmy_bl_draw(Effect *effect)
{
    if (effect->unit->move != EFFECT_ENMY_BL_SOUND_MOVE &&
        effect->unit->move != EFFECT_ENMY_BL_SWING_MOVE_4 &&
        effect->unit->move != EFFECT_ENMY_BL_SWING_MOVE_5) {
        return;
    }
    ModelNode *node = model_node_find_inline(effect->model, 0x36);
    if (!node) {
        return;
    }
    node_texture_animations_tick_and_queue(node);
    Vector toward;
    int tilt;
    int turn;
    camera_facing(&effect->position, &toward, &tilt, &turn);
    Vector raised;
    vector_copy3(&raised, &effect->unit->positions[0]);
    raised.y += 0.1F;
    matrix_load_base();
    matrix_rotate_y(turn);
    matrix_move(&raised.x);
    __declspec(align(16)) Matrix facing;
    matrix_current_get(&facing);
    // @hack redundant: facing loaded, which the current matrix holds already
    matrix_load(&facing);
    matrix_rotate_z_radians(effect->enmy_bl.first_turn);
    matrix_scale_by(&effect->enmy_bl.first_facing_scale.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x34, &matrix,
                        effect->enmy_bl.first_facing_scale.w);
    matrix_load(&facing);
    matrix_rotate_z_radians(effect->enmy_bl.second_turn);
    matrix_scale_by(&effect->enmy_bl.second_facing_scale.x);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x35, &matrix,
                        effect->enmy_bl.second_facing_scale.w);
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_scale_by(&effect->enmy_bl.animated_scale.x);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, node->states, 0x36, &matrix,
                        effect->enmy_bl.animated_scale.w);
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_scale_by(&effect->enmy_bl.still_scale.x);
    matrix_current_get(&matrix);
    mesh_queue_unculled(effect->model, 0, 0x33, &matrix,
                        effect->enmy_bl.still_scale.w);
}

void effect_item_glow_draw(Effect *effect)
{
    if (!effect->unit->shown) {
        return;
    }
    float visibility = fog_visibility(&effect->unit->positions[0]);
    float alpha = effect->unit->alpha * visibility;
    __declspec(align(16)) Matrix matrix;
    switch (effect->item_glow_words.state) {
    case EFFECT_ITEM_GLOW_HAMMER:
    case EFFECT_ITEM_GLOW_ZANBA:
        effect_glint_draw(effect);
        break;
    case EFFECT_ITEM_GLOW_SKATA: {
        // @hack redundant: part 0's matrix is built inside the test and again
        // after it, not once before the test
        if (effect->item_glow_words.meshes_shown) {
            matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
            matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 0]);
            matrix_current_get(&matrix);
            mesh_queue(effect->model, 0, 0x11, &matrix, alpha,
                       DRAW_GROUP_FRAME);
            mesh_queue(effect->model, 0, 0x12, &matrix, alpha,
                       DRAW_GROUP_FRAME);
        }
        Vector back = {0.0F, 0.0F, -0.2F, 1.0F};
        matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
        matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 0]);
        Vector point;
        matrix_current_transform_point(&point.x, &back.x);
        matrix_load_at(&camera_matrices.rotation, &point.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0x13, &matrix, alpha, DRAW_GROUP_FRAME);
        break;
    }
    case EFFECT_ITEM_GLOW_SSABE:
        if (effect->item_glow_words.meshes_shown) {
            matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
            matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + 0]);
            matrix_current_get(&matrix);
            mesh_queue(effect->unit->model, 0, effect->frame, &matrix, alpha,
                       DRAW_GROUP_FRAME);
        }
        break;
    }
}

// the sizes go by age - 1, as Effect.fade does, and the alphas by age. so the
// alphas are below 0 in the last draw, at age life + 1
void effect_muzzle_flash_draw(Effect *effect)
{
    float per_step = 1.0F / effect->life;
    float spent = (effect->age - 1) * per_step;
    float fade = 1.0F - spent;
    short mesh = effect->muzzle_flash_words.flash_mesh;
    short glow = effect->muzzle_flash_words.glow_mesh;
    float alpha = 1.0F - effect->age * per_step;
    short part;
    switch (effect->kind) {
    case EFFECT_TANK:
    case EFFECT_HELI:
    case EFFECT_TRUCK_SHOT:
        part = 1;
        break;
    case EFFECT_ARMY:
        part = 2;
        break;
    default:
        effect_release(effect);
        return;
    }
    __declspec(align(16)) Matrix placed;
    __declspec(align(16)) Matrix matrix;
    // @hack redundant: the switch above leaves only EFFECT_TRUCK_SHOT and
    // EFFECT_ARMY for the else branch
    if (effect->kind == EFFECT_HELI || effect->kind == EFFECT_TANK) {
        matrix_load_base();
        matrix_rotate_z_radians(effect->angles[2]);
        matrix_rotate_y_radians(effect->angles[1]);
        matrix_rotate_x_radians(effect->angles[0]);
        matrix_rotate_y_radians(QUARTER_TURN_RADIANS);
        matrix_move(&effect->position.x);
        matrix_current_get(&placed);
        if (effect->kind == EFFECT_HELI) {
            // @hack redundant: placed loaded, which the current matrix holds
            matrix_load(&placed);
            matrix_rotate_y_radians(-QUARTER_TURN_RADIANS);
            matrix_rotate_z(-camera.angle_x);
            matrix_scale_by(&effect->muzzle_flash.flash_scale.x);
            matrix_current_get(&matrix);
            mesh_queue(effect->model, 0, mesh, &matrix, alpha,
                       DRAW_GROUP_FRAME);
        }
    } else if (effect->kind == EFFECT_TRUCK_SHOT ||
               effect->kind == EFFECT_ARMY) {
        // use muzzle_offset in node space if part names an existing mesh node
        ModelNode *node = model_node_find(effect->model, part);
        // @hack spelling: both branches assign placed._41 to _43. a single copy
        // can follow the if and else
        if (node) {
            // @bug memory: the node's matrix is null where matrix_pool was
            // spent as the node was placed. matrix_load reads through it
            matrix_load(node->matrix);
            matrix_current_transform_point(
                &effect->position.x, &effect->muzzle_flash.muzzle_offset.x);
            matrix_current_get(&placed);
            placed._41 = effect->position.x;
            placed._42 = effect->position.y;
            placed._43 = effect->position.z;
        } else {
            matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
            matrix_product(&matrix_current,
                           &effect->unit->matrices[UNIT_OWN_MATRICES + part],
                           &matrix_current);
            matrix_current_get(&placed);
            placed._41 = effect->position.x;
            placed._42 = effect->position.y;
            placed._43 = effect->position.z;
        }
        if (effect->kind == EFFECT_ARMY) {
            matrix_load(&placed);
            matrix_rotate_z(-camera.angle_x);
            matrix_scale_by(&effect->muzzle_flash.flash_scale.x);
            matrix_current_get(&matrix);
            mesh_queue(effect->model, 0, mesh, &matrix, alpha,
                       DRAW_GROUP_FRAME);
        }
    }
    Vector nearer;
    vector_subtract(&nearer, &camera.position, &camera.target);
    vector_set_length(&nearer, &nearer, 0.1F);
    Vector at;
    vector_add(&at, &effect->position, &nearer);
    float scale = spent * 0.8F + 0.5F;
    matrix_load_at(&camera_matrices.rotation, &at.x);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, glow, &matrix, alpha * 0.6F, DRAW_GROUP_FRAME);
    scale = fade * 0.5F;
    scale += 0.5F;
    matrix_load_at(&camera_matrices.rotation, &at.x);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, glow, &matrix, alpha * 0.4F, DRAW_GROUP_FRAME);
}

// the variants throw particles, and draw nothing
void effect_dragn_draw(Effect *effect)
{
    switch (effect->dragn_variant) {
    case 0:
        effect_release(effect);
        return;
    case EFFECT_DRAGN_PLUME:
        return;
    case EFFECT_DRAGN_BODY:
        return;
    case EFFECT_DRAGN_BURST:
        return;
    default:
        effect_release(effect);
        return;
    }
}

// the steps of EFFECT_ARW01_HIT's flare, counted from the effect's start
#define EFFECT_ARW01_HIT_FLARE_STEPS 16

// draw mesh 0x39 one unit beyond hit_point along direction. EFFECT_BLOOD_SPARKS
// adds a screen flare (0xbb) one unit before the hit and 0.15 up, for the first
// EFFECT_ARW01_HIT_FLARE_STEPS steps. skip the flare if its point is behind the
// camera or hidden from it, or if other is not a character or is a CHAR_TRUCK,
// CHAR_TRU_K or CHAR_UFO
void effect_arw01_hit_draw(Effect *effect)
{
    matrix_load_base();
    matrix_rotate_z_radians(effect->angles[2]);
    matrix_rotate_y_radians(effect->angles[1]);
    matrix_rotate_x_radians(effect->angles[0]);
    __declspec(align(16)) Matrix turned;
    matrix_current_get(&turned);
    matrix_load_base();
    matrix_rotate_x_radians(QUARTER_TURN_RADIANS);
    matrix_product(&matrix_current, &matrix_current, &turned);
    matrix_move(&effect->arw01_hit.hit_point.x);
    matrix_move(&effect->arw01_hit.direction.x);
    matrix_scale_by(&effect->arw01_hit.mesh_scale.x);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x39, &matrix, effect->arw01_hit.mesh_scale.w,
               DRAW_GROUP_FRAME);
    if (effect->arw01_hit_words.struck_variant != EFFECT_BLOOD_SPARKS ||
        effect->age >= EFFECT_ARW01_HIT_FLARE_STEPS) {
        return;
    }
    {
        Unit *other = effect->other;
        if (!other || other->family != UNIT_CHARACTER) {
            return;
        }
        if (other->kind == CHAR_TRUCK || other->kind == CHAR_TRU_K ||
            other->kind == CHAR_UFO) {
            return;
        }
        float scale = 1.0F;
        Vector point;
        vector_subtract(&point, &effect->arw01_hit.hit_point,
                        &effect->arw01_hit.direction);
        point.y += 0.15F;
        Vector to_camera;
        vector_subtract(&to_camera, &camera.position, &point);
        Vector from_target;
        vector_subtract(&from_target, &camera.position, &camera.target);
        if (vector_dot(&to_camera, &from_target) < 0.0F) {
            return;
        }
        if (probe_segment_any_sight(&point.x, &camera.position.x)) {
            return;
        }
        float alpha =
            1.0F - effect->age * (1.0F / EFFECT_ARW01_HIT_FLARE_STEPS);
        if (!world_paused) {
            alpha = random_around(alpha, 0.08F);
            if (alpha > 1.0F) {
                alpha = 1.0F;
            } else if (alpha < 0.0F) {
                alpha = 0.0F;
            }
        }
        alpha *= 0.6F;
        matrix_push_base();
        matrix_product(&matrix_current, &matrix_current, &camera_matrices.view);
        matrix_product(&matrix_current, &matrix_current,
                       &camera_matrices.plain_projection);
        __declspec(align(16)) Matrix to_screen;
        matrix_current_get(&to_screen);
        matrix_pop(1);
        Vector screen;
        point_transform(&screen.x, &point.x, &to_screen);
        if (effect->other->kind == CHAR_HELI) {
            scale = 1.8F;
        }
        // @hack redundant: size and vector_scale_all each compute 1 / screen.w.
        // one local can hold the result
        float size = scale * (1.0F / screen.w);
        vector_scale_all(&screen, &screen, 1.0F / screen.w);
        int x = float_to_int(present_parameters.BackBufferWidth *
                             ((screen.x + 1.0F) * 0.5F));
        int y = float_to_int(present_parameters.BackBufferHeight *
                             (1.0F - (screen.y + 1.0F) * 0.5F));
        __declspec(align(16)) Matrix flare;
        matrix_screen_point(&flare, SCREEN_POINT_DISTANCE, size * 9.0F, x, y);
        mesh_queue(effect->model, 0, 0xbb, &flare, alpha, DRAW_GROUP_FRAME);
    }
}

#define EFFECT_RAY_FLARE_PART 11 // the unit's part that the flare is over

// a flare on the screen. each glow and each ray runs through cycles. a cycle
// whose step is below 0 is yet to begin
void effect_ray_flare_draw(Effect *effect)
{
    Vector point;
    vector_copy3(&point, &effect->unit->points[EFFECT_RAY_FLARE_PART]);
    Vector to_camera;
    vector_subtract(&to_camera, &camera.position, &point);
    Vector backward;
    vector_subtract(&backward, &camera.position, &camera.target);
    if (vector_dot_inline(&to_camera, &backward) < 0.0F) {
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
    // @hack type: x, y, dx and dy are short, not int
    short x = float_to_int(present_parameters.BackBufferWidth *
                           ((screen.x + 1.0F) * 0.5F));
    short y = float_to_int(present_parameters.BackBufferHeight *
                           (1.0F - (screen.y + 1.0F) * 0.5F));
    float alpha;
    float size;
    for (int i = 0; i < EFFECT_RAY_FLARE_GLOWS; i++) {
        EffectRayFlareCycle *glow = &effect->ray_flare.glows[i];
        if (glow->step < 0.0F) {
            continue;
        }
        size = (glow->step / glow->steps + 1.0F) * glow->scale * inverse;
        if (glow->steps * 0.5F > glow->step) {
            alpha = glow->step / glow->steps * 0.9F;
        } else {
            alpha = (1.0F - glow->step / glow->steps) * 0.9F;
        }
        __declspec(align(16)) Matrix matrix;
        matrix_screen_point(&matrix, SCREEN_POINT_DISTANCE, size, x, y);
        matrix_load_base();
        matrix_rotate_z_radians(glow->turn);
        matrix_product(&matrix_current, &matrix_current, &matrix);
        matrix_current_get(&matrix);
        if (i % 3 == 0) {
            mesh_queue(effect->model, 0, 0x35, &matrix, alpha,
                       DRAW_GROUP_FRAME);
        } else {
            matrix_load_base();
            matrix_rotate_x_radians(QUARTER_TURN_RADIANS);
            matrix_scale(0.2F, 0.2F, 0.2F);
            matrix_product(&matrix_current, &matrix_current, &matrix);
            matrix_current_get(&matrix);
            mesh_queue(effect->model, 0, 0x38, &matrix, alpha,
                       DRAW_GROUP_FRAME);
        }
    }
    for (int i = 0; i < EFFECT_RAY_FLARE_RAYS; i++) {
        EffectRayFlareCycle *ray = &effect->ray_flare.rays[i];
        if (ray->step < 0.0F) {
            continue;
        }
        // @hack type: angle is a double for cos and sin, instead of passing
        // turn to cosf and sinf
        double angle = ray->turn;
        short dx = float_to_int(FLOAT_UNROUNDED(cos(angle)) * inverse * 90.0F);
        short dy = float_to_int(FLOAT_UNROUNDED(sin(angle)) * inverse * 60.0F);
        size = (ray->step / ray->steps * 2.5F + 0.5F) * ray->scale * inverse;
        if (ray->steps * 0.5F > ray->step) {
            alpha = ray->step / ray->steps * 2.0F;
        } else {
            alpha = (1.0F - ray->step / ray->steps) * 2.0F;
        }
        __declspec(align(16)) Matrix matrix;
        matrix_screen_point(&matrix, SCREEN_POINT_DISTANCE, size, x + dx,
                            y + dy);
        matrix_load_base();
        matrix_rotate_z_radians(ray->turn);
        matrix_product(&matrix_current, &matrix_current, &matrix);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0x84, &matrix, alpha, DRAW_GROUP_FRAME);
        matrix_screen_point(&matrix, SCREEN_POINT_DISTANCE, size, x - dx,
                            y - dy);
        matrix_load_base();
        matrix_rotate_z_radians(ray->turn + HALF_TURN_RADIANS);
        matrix_product(&matrix_current, &matrix_current, &matrix);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0x85, &matrix, alpha, DRAW_GROUP_FRAME);
        unsigned short stage = effect->unit->stage;
        if (stage == STG_CHRCH_02 || stage == STG_TOMB_13 ||
            stage == STG_CAVE_04) {
            matrix_screen_point(&matrix, SCREEN_POINT_DISTANCE, size, x - dy,
                                y + dx);
            // @hack redundant: 11 floats set to 0 in a block that never runs
            if (false) {
                float unread[11] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
            }
            matrix_load_base();
            {
                float radians = ray->turn + QUARTER_TURN_RADIANS;
                float cosine = cosf(radians);
                float sine = sinf(radians);
                float row_x = matrix_current.m[0];
                float row_y = matrix_current.m[1];
                float back_sine = sine;
                float row_z = matrix_current.m[2];
                matrix_current.m[0] =
                    matrix_current.m[4] * sine + row_x * cosine;
                matrix_current.m[1] =
                    matrix_current.m[5] * sine + row_y * cosine;
                matrix_current.m[2] =
                    matrix_current.m[6] * sine + row_z * cosine;
                back_sine = -back_sine;
                matrix_current.m[4] =
                    back_sine * row_x + matrix_current.m[4] * cosine;
                matrix_current.m[5] =
                    back_sine * row_y + matrix_current.m[5] * cosine;
                matrix_current.m[6] =
                    back_sine * row_z + matrix_current.m[6] * cosine;
            }
            matrix_product(&matrix_current, &matrix_current, &matrix);
            matrix_current_get(&matrix);
            mesh_queue(effect->model, 0, 0x85, &matrix, alpha,
                       DRAW_GROUP_FRAME);
            matrix_screen_point(&matrix, SCREEN_POINT_DISTANCE, size, x + dy,
                                y - dx);
            matrix_load_base();
            matrix_rotate_z_radians(ray->turn - QUARTER_TURN_RADIANS);
            matrix_product(&matrix_current, &matrix_current, &matrix);
            matrix_current_get(&matrix);
            mesh_queue(effect->model, 0, 0x85, &matrix, alpha,
                       DRAW_GROUP_FRAME);
        }
    }
}
