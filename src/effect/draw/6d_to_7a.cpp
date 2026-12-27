// sohei item magic, Da rail and stamp, part flicker and standing ice

#include <d3d8types.h>
#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "collision/probe.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "effect/matrix.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/texture_animation.h"
#include "unit/unit.h"

// fade the sohei meshes between these distances and hide them inside the nearer
// limit
#define EFFECT_SOHEI_MAGIC_FADE_FROM 4.0F
#define EFFECT_SOHEI_MAGIC_GONE_WITHIN 2.0F

void effect_sohei_magic_ground_mark_draw(Effect *effect);

// matrix_scale, on matrix rather than the current matrix
static inline void matrix_scale_in(Matrix *matrix, float x, float y, float z)
{
    float *m = matrix->m;
    for (int i = 0; i < 3; i++, m++) {
        m[0] *= x;
        m[4] *= y;
        m[8] *= z;
    }
}

// node_texture_animations_tick_and_queue without its test of animations
static inline void node_animations_step(ModelNode *node)
{
    if (!world_paused) {
        // @bug memory: for a mesh without texture animations, node->animations
        // is null, and texture_animations_tick reads through it
        texture_animations_tick(node->animations);
    }
    texture_animations_queue(&node->states, node->animations);
}

// the steps EFFECT_SOHEI_MAGIC_BURST's flash and its marks fade out over
#define EFFECT_SOHEI_MAGIC_BURST_STEPS 10
#define EFFECT_SOHEI_MAGIC_MARKS_STEPS 16

// the effect moves to the first point of other, or of the player while other is
// null. meshes 0x19, 0x26, 0x1c and 0x25 take the subtractive blend, though
// this draw queues none of them
void effect_sohei_magic_item_draw(Effect *effect)
{
    short meshes[3] = {0x1e, 0x1d, 0x1c};
    short blends[2] = {0x19, 0x26};
    float alpha = 1.0F;
    Unit *unit = effect->other ? effect->other : &units[0];
    model_node_subtractive_queue(effect->model, blends[0]);
    model_node_subtractive_queue(effect->model, blends[1]);
    model_node_subtractive_queue(effect->model, meshes[2]);
    model_node_subtractive_queue(effect->model, 0x25);
    Vector at;
    vector_copy3(&at, &unit->points[0]);
    vector_copy3(&effect->position, &at);
    Vector nearer;
    vector_subtract(&nearer, &camera.position, &camera.target);
    vector_set_length(&nearer, &nearer, 0.5F);
    Vector front;
    vector_add(&front, &at, &nearer);
    {
        Vector to_camera;
        Vector backward;
        vector_subtract(&to_camera, &camera.position, &effect->position);
        // @hack redundant: computes again the difference that nearer started
        // from. a copy saved before setting its length keeps that value
        vector_subtract(&backward, &camera.position, &camera.target);
        if (vector_dot_inline(&to_camera, &backward) < 0.0F) {
            return;
        }
        float distance = sqrt(vector_dot_inline(&to_camera, &to_camera));
        if (distance < EFFECT_SOHEI_MAGIC_GONE_WITHIN) {
            return;
        }
        if (distance < EFFECT_SOHEI_MAGIC_FADE_FROM) {
            alpha = (distance - EFFECT_SOHEI_MAGIC_GONE_WITHIN) *
                    (1.0F / (EFFECT_SOHEI_MAGIC_FADE_FROM -
                             EFFECT_SOHEI_MAGIC_GONE_WITHIN));
        }
    }
    if (effect->age > 0) {
        effect_sohei_magic_ground_mark_draw(effect);
    }
    if (effect->variant != EFFECT_SOHEI_MAGIC_BURST) {
        return;
    }
    int steps = effect->age - (int)effect->sohei_magic_item.change_age;
    float fade = 1.0F - steps * (1.0F / EFFECT_SOHEI_MAGIC_BURST_STEPS);
    float grow = steps * 0.15F + 0.5F;
    // @hack redundant: fades and grows each hold two copies of the
    // corresponding scalar, fade or grow
    float fades[2] = {fade, fade};
    float grows[2] = {grow, grow};
    __declspec(align(16)) Matrix matrix;
    for (int i = 0; i < 2; i++) {
        matrix_load_base();
        matrix_multiply(&camera_matrices.rotation);
        matrix_move(&front.x);
        matrix_scale(grows[i], grows[i], grows[i]);
        matrix_current_get(&matrix);
        if (fades[i] < 0.0F) {
            fades[i] = 0.0F;
        }
        mesh_queue(effect->model, 0, meshes[i], &matrix, fades[i] * alpha,
                   DRAW_GROUP_FRAME);
    }
    float dim = 1.0F - steps * (1.0F / EFFECT_SOHEI_MAGIC_MARKS_STEPS);
    const Vector *mark = &effect->sohei_magic_item.marks[0];
    float tall = steps * 0.125F + 3.0F;
    for (int n = 0; n < EFFECT_SOHEI_MAGIC_MARKS; n++, mark++) {
        Vector point;
        point.x = mark->x + at.x;
        point.y = at.y;
        point.z = mark->y + at.z;
        matrix_load_base();
        matrix_move(&point.x);
        matrix_rotate_z_radians(mark->z);
        matrix_rotate_x_radians(mark->w);
        matrix_scale(0.6F, tall, 1.0F);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, 0x1b, &matrix, dim * alpha,
                   DRAW_GROUP_FRAME);
    }
}

// the ground mark reaches this alpha and scale over these steps. in
// EFFECT_SOHEI_MAGIC_FADING it fades out over as many, and grows on at 0.6 of
// its first rate
#define EFFECT_SOHEI_MAGIC_GROUND_STEPS 16
#define EFFECT_SOHEI_MAGIC_GROUND_ALPHA 0.4F
#define EFFECT_SOHEI_MAGIC_GROUND_SCALE 1.4F
// the steps mesh 0x27 rises to its full height over
#define EFFECT_SOHEI_MAGIC_RISE_STEPS 20

void effect_sohei_magic_ground_mark_draw(Effect *effect)
{
    float alpha;
    float scale;
    switch (effect->variant) {
    case EFFECT_SOHEI_MAGIC_FADING: {
        float steps = effect->age - (int)effect->sohei_magic_item.change_age;
        alpha = EFFECT_SOHEI_MAGIC_GROUND_ALPHA -
                steps * (EFFECT_SOHEI_MAGIC_GROUND_ALPHA /
                         EFFECT_SOHEI_MAGIC_GROUND_STEPS);
        scale = steps * (EFFECT_SOHEI_MAGIC_GROUND_SCALE /
                         EFFECT_SOHEI_MAGIC_GROUND_STEPS * 0.6F) +
                EFFECT_SOHEI_MAGIC_GROUND_SCALE;
        break;
    }
    case EFFECT_SOHEI_MAGIC_SHOWN:
    case EFFECT_SOHEI_MAGIC_BURST: {
        int age = effect->age;
        if (effect->age < EFFECT_SOHEI_MAGIC_GROUND_STEPS) {
            alpha = age * (EFFECT_SOHEI_MAGIC_GROUND_ALPHA /
                           EFFECT_SOHEI_MAGIC_GROUND_STEPS);
        } else {
            alpha = EFFECT_SOHEI_MAGIC_GROUND_ALPHA;
        }
        if (effect->age < EFFECT_SOHEI_MAGIC_GROUND_STEPS) {
            scale = age * (EFFECT_SOHEI_MAGIC_GROUND_SCALE /
                           EFFECT_SOHEI_MAGIC_GROUND_STEPS);
        } else {
            scale = EFFECT_SOHEI_MAGIC_GROUND_SCALE;
        }
        break;
    }
    }
    {
        Vector to_camera;
        vector_subtract(&to_camera, &camera.position, &effect->position);
        Vector backward;
        vector_subtract(&backward, &camera.position, &camera.target);
        if (vector_dot_inline(&to_camera, &backward) < 0.0F) {
            return;
        }
        float distance = sqrt(vector_dot_inline(&to_camera, &to_camera));
        if (distance < EFFECT_SOHEI_MAGIC_GONE_WITHIN) {
            return;
        }
        if (distance < EFFECT_SOHEI_MAGIC_FADE_FROM) {
            alpha = (distance - EFFECT_SOHEI_MAGIC_GONE_WITHIN) * alpha *
                    (1.0F / (EFFECT_SOHEI_MAGIC_FADE_FROM -
                             EFFECT_SOHEI_MAGIC_GONE_WITHIN));
        }
    }
    ModelNode **node = &effect->nodes[0];
    for (int i = 0; i < 2; i++, node++) {
        if (*node) {
            // @hack spelling: node_texture_animations_tick_and_queue by hand
            if ((*node)->animations && !world_paused) {
                texture_animations_tick((*node)->animations);
            }
            texture_animations_queue(&(*node)->states, (*node)->animations);
        }
    }
    float tall = effect->age * (1.0F / EFFECT_SOHEI_MAGIC_RISE_STEPS);
    // @hack redundant: the clamp below 0, as tall comes from an unsigned age
    if (tall > 1.0F) {
        tall = 1.0F;
    } else if (tall < 0.0F) {
        tall = 0.0F;
    }
    Vector start;
    vector_copy3(&start, &effect->position);
    Vector below;
    vector_copy3(&below, &effect->position);
    below.y -= 10.0F;
    Vector met;
    Vector normal;
    float along;
    unsigned short surface;
    if (!probe_segment(0, &start.x, &below.x, &met, &normal, &along,
                       &surface)) {
        return;
    }
    Vector ground;
    vector_copy3(&ground, &met);
    {
        Vector sphere;
        vector_copy3(&sphere, &met);
        sphere.w = 0.8F;
        if (!camera_sphere_visible(&sphere)) {
            return;
        }
    }
    Vector up;
    vector_normalize(&up, &normal);
    Vector side;
    vector_cross_inline(&side, &axis_y, &up);
    vector_normalize(&side, &side);
    matrix_load_base();
    matrix_move(&ground.x);
    matrix_rotate_axis_angle_in_inline(&matrix_current, &side.x,
                                       vector_angle_units(&axis_y, &up));
    __declspec(align(16)) Matrix laid;
    matrix_current_get(&laid);
    // @hack redundant: a load of laid, which the current matrix holds
    matrix_load(&laid);
    matrix_scale(scale, scale, scale);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    Vector offset;
    vector_scale(&offset, &up, 0.1F);
    floats3_add(&matrix.m[12], &matrix.m[12], &offset.x);
    mesh_queue(effect->model, 0, 0x28, &matrix, alpha, DRAW_GROUP_FRAME);
    // @hack redundant: repeats matrix_load(&laid) and matrix_scale here
    // and below. the current matrix still holds that transform, ready to
    // read out again
    matrix_load(&laid);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    vector_scale(&offset, &up, 0.09F);
    floats3_add(&matrix.m[12], &matrix.m[12], &offset.x);
    mesh_queue(effect->model, 0, 0x29, &matrix, alpha, DRAW_GROUP_FRAME);
    matrix_load(&laid);
    matrix_scale(scale, scale, scale);
    matrix_current_get(&matrix);
    vector_scale(&offset, &up, 0.08F);
    floats3_add(&matrix.m[12], &matrix.m[12], &offset.x);
    mesh_queue(effect->model, 0, 0x2a, &matrix, alpha, DRAW_GROUP_FRAME);
    if (!effect->nodes[0]) {
        return;
    }
    for (int j = 0; j < 2; j++) {
        matrix_load_base();
        matrix_move(&ground.x);
        matrix_rotate_y_radians(j * (TURN_RADIANS / 8));
        float wide = scale * 1.5F;
        matrix_scale(wide, wide * tall * 1.2F, wide);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, effect->nodes[0]->states, 0x27, &matrix,
                   alpha, DRAW_GROUP_FRAME);
    }
}

// EFFECT_DA_RAIL fades in over these steps, and out if its life is above 0
#define EFFECT_DA_RAIL_EDGE_STEPS 5
#define EFFECT_DA_RAIL_PART 11

// place meshes 0x2e through 0x30 one unit from EFFECT_DA_RAIL_PART. during
// EFFECT_DA_RAIL_TIMED_MOTION, mesh 0x43 flickers over the projected point.
// otherwise stretch nodes[0] from that point to ITEM_DA_RAIL or along z if the
// item is absent
void effect_da_rail_draw(Effect *effect)
{
    // @hack redundant: 37 pointers nothing reads
    void *unread[37] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    float alpha;
    float spread;
    float size;
    if (effect->life > 0 &&
        effect->age > effect->life - EFFECT_DA_RAIL_EDGE_STEPS) {
        float left = effect->life - effect->age;
        spread = left * 0.3F;
        alpha = left * (1.0F / EFFECT_DA_RAIL_EDGE_STEPS);
        size = (1.0F - spread) + 1.0F;
    } else if (effect->age < EFFECT_DA_RAIL_EDGE_STEPS) {
        spread = effect->age * 0.2F + 0.5F;
        alpha = effect->age * (1.0F / EFFECT_DA_RAIL_EDGE_STEPS);
        size = spread;
    } else {
        spread = 1.0F;
        alpha = 1.0F;
        size = 1.0F;
    }
    Unit *unit = effect->unit;
    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_multiply(
        &effect->unit->matrices[UNIT_OWN_MATRICES + EFFECT_DA_RAIL_PART]);
    matrix_rotate_y_radians(-QUARTER_TURN_RADIANS);
    matrix_translate_xyz(0.0F, 0.0F, 1.0F);
    __declspec(align(16)) Matrix base;
    matrix_current_get(&base);
    Vector position;
    const float *elements = matrix_current.m;
    position.x = elements[12];
    position.y = elements[13];
    position.z = elements[14];
    float wide = size * 1.5F;
    __declspec(align(16)) Matrix matrix;
    for (int i = 0; i < 2; i++) {
        // @hack redundant: copies base into matrix and loads the copy.
        // matrix_load could take base directly
        matrix_copy_inline(&matrix, &base);
        matrix_load(&matrix);
        matrix_rotate_z_radians(effect->da_rail.turns[i].z);
        matrix_rotate_x_radians(effect->da_rail.turns[i].x);
        matrix_scale(wide, wide, 1.0F);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->unit->model, 0, 0x2e, &matrix, alpha);
    }
    ModelNode *node_2f = model_node_find(effect->unit->model, 0x2f);
    if (node_2f) {
        node_animations_step(node_2f);
    }
    float size_2f = size * 0.8F;
    matrix_load_at(&camera_matrices.rotation, &position.x);
    matrix_scale(size_2f, size_2f, size_2f);
    matrix_current_get(&matrix);
    // @bug memory: node_2f, tested for the step above, is read untested here.
    // for a model with no node of mesh 0x2f, the draw reads states through
    // null
    mesh_queue_unculled(effect->unit->model, node_2f->states, 0x2f, &matrix,
                        alpha);
    ModelNode *node_30 = model_node_find(effect->unit->model, 0x30);
    if (node_30) {
        node_animations_step(node_30);
    }
    float alpha_30 = alpha * 8.0F;
    matrix_copy_inline(&matrix, &base);
    matrix_scale_in(&matrix, spread, spread, spread);
    if (node_30) {
        mesh_queue_unculled(effect->unit->model, node_30->states, 0x30, &matrix,
                            alpha_30);
    }
    // @hack redundant: kept, which both arms of the variant test write and
    // nothing reads
    __declspec(align(16)) Matrix kept;
    if (effect->unit->motion != EFFECT_DA_RAIL_TIMED_MOTION) {
        float length;
        if (effect->variant != EFFECT_DA_RAIL_NONE) {
            // @hack redundant: scales apart by 1 and adds it back to
            // position to form end. rail_position names the same point
            // except for rounding
            Vector apart;
            vector_subtract(&apart, &effect->da_rail.rail_position, &position);
            vector_scale(&apart, &apart, 1.0F);
            Vector end;
            vector_add(&end, &apart, &position);
            length =
                sqrtf(vector_distance_squared_inline(&end, &position)) * 0.5F;
            matrix_along_facing_camera(
                &position.x, &effect->da_rail.rail_position.x, &matrix, AXIS_Z);
            matrix.m[12] = position.x;
            matrix.m[13] = position.y;
            matrix.m[14] = position.z;
            // @hack redundant: both branches finish with the same scale and
            // copy
            matrix_scale_in(&matrix, spread, spread, length);
            matrix_copy_inline(&kept, &matrix);
        } else {
            length = 10.0F;
            matrix_copy_inline(&matrix, &base);
            matrix_scale_in(&matrix, spread, spread, length);
            matrix_copy_inline(&kept, &matrix);
        }
        // @bug memory: a full matrix_pool gives the node a null matrix.
        // node_mesh_queue dereferences it
        effect->nodes[0]->matrix = matrix_pool_add(&matrix);
        effect->nodes[0]->alpha = alpha;
        ModelNode *node = effect->nodes[0];
        Model *model = effect->model;
        float scale = length;
        if (scale < NODE_SCALE_LEAST) {
            scale = NODE_SCALE_LEAST;
        }
        node_mesh_queue_scaled(model, node, scale);
    } else {
        float fade = 1.0F - (1.0F / effect->life) * effect->age;
        if (!world_paused) {
            fade += (rand() * (1.0F / (RAND_MAX + 1)) - 0.5F) * 0.08F;
            if (fade > 1.0F) {
                fade = 1.0F;
            } else if (fade < 0.0F) {
                fade = 0.0F;
            }
        }
        matrix_push_base();
        matrix_product(&matrix_current, &matrix_current, &camera_matrices.view);
        matrix_product(&matrix_current, &matrix_current,
                       &camera_matrices.plain_projection);
        __declspec(align(16)) Matrix view_projection;
        matrix_current_get(&view_projection);
        matrix_pop(1);
        Vector projected;
        const Matrix *to_clip = &view_projection;
        point_transform(&projected.x, &position.x, to_clip);
        vector_scale_all(&projected, &projected, 1.0F / projected.w);
        const D3DPRESENT_PARAMETERS *parameters = &present_parameters;
        int x = float_to_int(((projected.x + 1.0F) * 0.5F) *
                             parameters->BackBufferWidth);
        int y = float_to_int((1.0F - ((projected.y + 1.0F) * 0.5F)) *
                             parameters->BackBufferHeight);
        matrix_screen_point(&matrix, SCREEN_POINT_DISTANCE, 1.0F, x, y);
        mesh_queue(effect->model, 0, 0x43, &matrix, fade, DRAW_GROUP_FRAME);
    }
}

// queue the effect mesh using its first node's states
//
// @hack link: converting this macro to a static inline function changes
// effects_queue in effect/effect.cpp
//
// @bug memory: a missing mesh node makes model_node_find_inline return null.
// the macro still reads states through it
#define EFFECT_MESH_QUEUE(effect, mesh, matrix, alpha)                         \
    do {                                                                       \
        ModelNode *node = model_node_find_inline((effect)->model, (mesh));     \
        mesh_queue((effect)->model, node->states, (mesh), (matrix), (alpha),   \
                   DRAW_GROUP_FRAME);                                          \
    } while (0)

// other is the ITEM_DA_STAMP that effect_da_stamp_start found. meshes 0x3c and
// 0x3d are animated, but not drawn
void effect_da_stamp_draw(Effect *effect)
{
    if (!effect->other) {
        effect_release(effect);
        return;
    }
    short meshes[] = {0x32, 0x33, 0x34, 0x39, 0x3a, 0x3b,
                      0x3c, 0x3d, 0x3e, 0x3f, 0x40, 0x41};
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
        }
    }
    Vector toward;
    int tilt;
    int turn;
    camera_facing(&effect->other->positions[0], &toward, &tilt, &turn);
    Vector at;
    at.x = effect->other->positions[0].x;
    at.y = effect->other->positions[0].y;
    at.z = effect->other->positions[0].z;
    at.y += 0.3F;
    __declspec(align(16)) Matrix matrix;
    matrix_load_at(&effect->other->matrices[0], &at.x);
    matrix_scale_by(&effect->da_stamp.first_scale.x);
    matrix_current_get(&matrix);
    EFFECT_MESH_QUEUE(effect, 0x32, &matrix, effect->da_stamp.first_scale.w);
    at.x = effect->other->positions[0].x;
    at.y = effect->other->positions[0].y;
    at.z = effect->other->positions[0].z;
    at.y += 0.2F;
    matrix_load_at(&effect->other->matrices[0], &at.x);
    matrix_scale_by(&effect->da_stamp.second_scale.x);
    matrix_current_get(&matrix);
    EFFECT_MESH_QUEUE(effect, 0x33, &matrix, effect->da_stamp.second_scale.w);
    matrix_load_at(&effect->other->matrices[0], effect->other->position);
    matrix_scale_by(&effect->da_stamp.tall_scale.x);
    matrix_current_get(&matrix);
    EFFECT_MESH_QUEUE(effect, 0x34, &matrix, effect->da_stamp.tall_scale.w);
    vector_copy3(&at, &effect->other->positions[0]);
    matrix_load_base();
    matrix_rotate_z_radians(0.04F);
    matrix_rotate_y(turn);
    matrix_scale_by(&effect->da_stamp.facing_scale.x);
    matrix_move(&at.x);
    matrix_current_get(&matrix);
    EFFECT_MESH_QUEUE(effect, 0x39, &matrix, effect->da_stamp.facing_scale.w);
    EFFECT_MESH_QUEUE(effect, 0x3a, &matrix, effect->da_stamp.facing_scale.w);
    EFFECT_MESH_QUEUE(effect, 0x3b, &matrix, effect->da_stamp.facing_scale.w);
    // @hack redundant: rebuilds the matrix of 0x39 to 0x3b here and below
    matrix_load_base();
    matrix_rotate_z_radians(0.04F);
    matrix_rotate_y(turn);
    matrix_scale_by(&effect->da_stamp.facing_scale.x);
    matrix_move(&at.x);
    matrix_current_get(&matrix);
    EFFECT_MESH_QUEUE(effect, 0x3e, &matrix, effect->da_stamp.facing_scale.w);
    EFFECT_MESH_QUEUE(effect, 0x3f, &matrix, effect->da_stamp.facing_scale.w);
    matrix_load_base();
    matrix_rotate_z_radians(0.04F);
    matrix_rotate_y(turn);
    matrix_scale_by(&effect->da_stamp.facing_scale.x);
    matrix_move(&at.x);
    matrix_current_get(&matrix);
    EFFECT_MESH_QUEUE(effect, 0x40, &matrix, effect->da_stamp.facing_scale.w);
    EFFECT_MESH_QUEUE(effect, 0x41, &matrix, effect->da_stamp.facing_scale.w);
}

#define EFFECT_D1_PART 11

// EFFECT_PART_FLICKER gives meshes 0x45 to 0x48 independent heights and
// angles around part 11. each gets a camera-facing copy of 0x44. only that
// copy flickers. its side and forward axes are unnormalized, so it narrows
// when viewed along its local y axis
void effect_d1_draw(Effect *effect)
{
    short meshes[] = {0x45, 0x46, 0x47, 0x48};
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_multiply(
        &effect->unit->matrices[UNIT_OWN_MATRICES + EFFECT_D1_PART]);
    matrix_rotate_z_radians(QUARTER_TURN_RADIANS);
    __declspec(align(16)) Matrix turned;
    matrix_current_get(&turned);
    for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
        ModelNode *node = model_node_find(effect->model, meshes[i]);
        if (node) {
            node_texture_animations_tick_and_queue(node);
            Vector offset;
            vector_set(&offset, effect->kind_d1.meshes[i].offset, 0.4F, 0.0F,
                       0.0F);
            matrix_load(&turned);
            matrix_rotate_y_radians(effect->kind_d1.meshes[i].turn);
            matrix_translate(&offset.x);
            matrix_scale(1.0F, effect->kind_d1.meshes[i].height, 1.0F);
            __declspec(align(16)) Matrix matrix;
            matrix_current_get(&matrix);
            mesh_queue(effect->model, node->states, meshes[i], &matrix, 1.0F,
                       DRAW_GROUP_FRAME);
            Vector up;
            vector_normalize(&up, (Vector *)&matrix.m[4]);
            Vector from_camera;
            floats3_subtract(&from_camera.x, &matrix.m[12], &camera.position.x);
            vector_normalize(&from_camera, &from_camera);
            Vector side;
            vector_cross_inline(&side, &from_camera, &up);
            Vector forward;
            vector_cross_inline(&forward, &side, &up);
            floats3_copy(&matrix.m[0], &side.x);
            floats3_copy(&matrix.m[4], &up.x);
            floats3_copy(&matrix.m[8], &forward.x);
            mesh_queue(effect->model, 0, 0x44, &matrix,
                       effect->kind_d1.meshes[i].alpha, DRAW_GROUP_FRAME);
        }
    }
}

// squared camera distances. fade reaches zero inside the nearer limit
#define EFFECT_FURAU_ICE_STAND_FADE_FROM 8.0F
#define EFFECT_FURAU_ICE_STAND_GONE_WITHIN 5.0F
#define EFFECT_FURAU_ICE_STAND_DRAWN_ABOVE 0.01F
// alpha multiplier for meshes 0x58, 0x56 and 0x54
#define EFFECT_FURAU_ICE_STAND_ALPHA 0.6F

void effect_furau_ice_stand_draw(Effect *effect)
{
    ModelNode *node_54 = model_node_find(effect->model, 0x54);
    // @hack redundant: the finds of 0x55 and 0x57, which nothing reads
    model_node_find(effect->model, 0x55);
    ModelNode *node_56 = model_node_find(effect->model, 0x56);
    model_node_find(effect->model, 0x57);
    ModelNode *node_52 = model_node_find(effect->model, 0x52);
    Vector low;
    floats3_copy_stepped(&low.x, &effect->position.x);
    low.y += 0.2F;
    Vector high;
    vector_copy3(&high, &effect->position);
    high.y += 0.4F;
    float distance_squared =
        vector_distance_squared_inline(&camera.position, &effect->position);
    float near_alpha = 1.0F;
    if (distance_squared < EFFECT_FURAU_ICE_STAND_GONE_WITHIN) {
        effect->fade = 0.0F;
    }
    if (distance_squared < EFFECT_FURAU_ICE_STAND_FADE_FROM) {
        near_alpha =
            1.0F - (EFFECT_FURAU_ICE_STAND_FADE_FROM - distance_squared) *
                       (1.0F / (EFFECT_FURAU_ICE_STAND_FADE_FROM -
                                EFFECT_FURAU_ICE_STAND_GONE_WITHIN));
        if (near_alpha > 1.0F) {
            near_alpha = 1.0F;
        } else if (near_alpha < 0.0F) {
            near_alpha = 0.0F;
        }
    }
    float alpha = effect->fade * near_alpha * EFFECT_FURAU_ICE_STAND_ALPHA;
    matrix_load_base();
    matrix_move(&high.x);
    matrix_scale(5.0F, 5.0F, 5.0F);
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    mesh_queue(effect->model, 0, 0x58, &matrix, alpha, DRAW_GROUP_FRAME);
    // @hack redundant: the alpha worked out again
    alpha = effect->fade * near_alpha * EFFECT_FURAU_ICE_STAND_ALPHA;
    matrix_load_base();
    matrix_move(&low.x);
    matrix_rotate_y_radians(effect->furau_ice.mesh_turns.z);
    matrix_scale(0.35F, 0.35F, 0.35F);
    matrix_current_get(&matrix);
    // @bug memory: here and below, for a model with no node of the mesh,
    // model_node_find returns null, and the draw reads states through it
    mesh_queue(effect->model, node_56->states, 0x56, &matrix, alpha,
               DRAW_GROUP_FRAME);
    if (effect->furau_ice_words.last_move == 6 ||
        effect->furau_ice_words.last_move == 2) {
        alpha = near_alpha * effect->furau_ice.crossed_mesh_alpha *
                EFFECT_FURAU_ICE_STAND_ALPHA;
        matrix_load_base();
        matrix_move(&low.x);
        matrix_rotate_y_radians(effect->furau_ice.mesh_turns.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node_54->states, 0x54, &matrix, alpha,
                   DRAW_GROUP_FRAME);
        matrix_load_base();
        matrix_move(&low.x);
        matrix_rotate_y_radians(effect->furau_ice.mesh_turns.x +
                                QUARTER_TURN_RADIANS);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node_54->states, 0x54, &matrix, alpha,
                   DRAW_GROUP_FRAME);
    }
    alpha = effect->furau_ice.grown_mesh_alpha * near_alpha;
    if ((effect->furau_ice_words.last_move == 2 ||
         effect->furau_ice_words.last_move == 3) &&
        alpha > EFFECT_FURAU_ICE_STAND_DRAWN_ABOVE) {
        matrix_load_base();
        matrix_rotate_y_radians(effect->furau_ice.grown_mesh_turn);
        matrix_move(&low.x);
        matrix_scale_by(&effect->furau_ice.mesh_scale.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, node_52->states, 0x52, &matrix, alpha,
                   DRAW_GROUP_FRAME);
    }
}
