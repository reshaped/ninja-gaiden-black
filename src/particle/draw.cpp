// the draws of the lists drawn as points, trails, strips and distortions,
// and the item that draws the meshes of a list of PARTICLE_DRAW_QUEUED

#include <d3d8types.h>
#include "camera/view.h"
#include "d3d8/device.h"
#include "game/play.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/draw.h"
#include "particle/particle.h"
#include "particle/step.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/point_set.h"
#include "render/point_sprite.h"
#include "render/state_cache.h"
#include "render/vertex.h"
#include "render/vertex_draw.h"
#include "screen/buffer.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "particle/draw/values.inc"

#define DISTORTION_QUADS 128
#ifdef NGB_ARM64
// the xbox draws the last quad of a full list from the mirror targets that
// follow the array. here distortion_quad_count comes next, so leave room for it
#define DISTORTION_QUAD_ROOM (DISTORTION_QUADS + 1)
#else
#define DISTORTION_QUAD_ROOM DISTORTION_QUADS
#endif

// queue a quad centred on center. each corner starts at an offset of half on x
// or y. rotate about y by the camera tilt, then apply the current matrix. use
// view_projection to find the region of the image covered by the quad
void distortion_quad_queue(EffectVertex *vertices, float half,
                           const Vector *center, const Matrix *view_projection,
                           unsigned int color, float wobble_factor,
                           D3DTexture *texture);

// offset of a quad's u and v, as a fraction of the screen before applying
// wobble_factor. cycle from 0.59 to 0.25 and back over six frames. freeze while
// paused
float wobble_level = WOBBLE_LEVEL_INITIAL;

EffectVertex distortion_quad_vertices[DISTORTION_QUAD_ROOM * 4];

int distortion_quad_count = 0;

VertexDraw distortion_quad_draws[256];

#define POINT_BUFFER_POINTS (POINT_BUFFER_SIZE / sizeof(PointSpriteVertex))

// what particle_list_queue_points queues
int particle_list_draw_points(ParticleList *list)
{
    if (!list->first) {
        return 0;
    }
    Particle *particle = list->first;
    float size;
    float reach; // how far back the points go, in steps of the velocity
    float falloff; // D3DRS_POINTSCALE_C: how a point shrinks with distance
    // @hack spelling: kinds EFFECT_FLICKER_SPARKS, EFFECT_SPLASH and 0x31 store
    // falloff before reach. every case could share one order
    switch (list->last_kind) {
    case EFFECT_FLICKER_SPARKS:
        size = 0.2F;
        falloff = 1.0F;
        reach = 3.0F;
        break;
    case EFFECT_WATER_DROPS:
        size = 0.2F;
        reach = 3.0F;
        falloff = 3.0F;
        break;
    case EFFECT_SPLASH:
    case 0x31:
        size = 0.5F;
        falloff = 10.0F;
        reach = 3.0F;
        break;
    case EFFECT_FUSE_SPARKS:
        size = 0.2F;
        reach = 1.0F;
        falloff = 1.0F;
        break;
    case 0xe:
        size = 0.13F;
        reach = 1.0F;
        falloff = 1.0F;
        break;
    case 0x84:
        size = 0.5F;
        reach = 3.0F;
        falloff = 3.0F;
        break;
    case EFFECT_SARW_BUBBLE:
        size = 0.55F;
        reach = 3.0F;
        falloff = 3.0F;
        break;
    default:
        size = 0.1F;
        reach = 1.0F;
        falloff = 1.0F;
        break;
    }
    if (system_state.unk_f4) {
        size = system_state.unk_f4 * size;
    }
    PointSpriteVertex *point = (PointSpriteVertex *)point_buffer_next();
    unsigned int count = 0;
    for (; particle; particle = particle->next) {
        if (particle->used != 1 || particle->visible != 1) {
            continue;
        }
        float step = 1.0F / particle->trail_count;
        for (int i = 0; i < particle->trail_count; i++) {
            // @bug memory: a full buffer takes one point more, written past
            // its end and drawn with the rest. count >= POINT_BUFFER_POINTS
            // would stop it
            if (count > POINT_BUFFER_POINTS) {
                break;
            }
            float t = i * step;
            Vector back;
            vector_scale(&back, &particle->velocity, -(t * reach));
            Vector at;
            vector_add(&at, &particle->position, &back);
            float alpha = (1.0F - t) * (1.0F - particle_progress(particle));
            unsigned int color = (unsigned char)FLOAT_WORD((alpha * 255.0F))
                                     << 24 |
                                 particle->color & 0xffffff;
            if (particle->kind == EFFECT_FLICKER_SPARKS ||
                particle->kind == EFFECT_BLADE_SPARKS) {
                float fade = 1.0F - particle_progress(particle);
                alpha *= 255.0F;
                color = D3DCOLOR_ARGB(
                    (unsigned int)FLOAT_WORD(alpha), particle->color >> 16,
                    (unsigned int)FLOAT_WORD(
                        ((particle->color >> 8 & 0xff) * (fade * 0.7F))),
                    (unsigned int)FLOAT_WORD(
                        ((particle->color & 0xff) * (fade * 0.4F))));
            }
            point->x = at.x;
            point->y = at.y;
            point->z = at.z;
            point->color = color;
            point++;
            count++;
        }
    }
    unread_c06140 = 0;
    point_sprites_draw(0, list->texture, count, size, 0.0F, 0.0F, falloff,
                       BLEND_MODE_ADD_ALPHA);
    return 1;
}

#define PARTICLE_POINTS_ORDER 0x118 // in DRAW_LAST

int particle_list_queue_points(ParticleList *list)
{
    DrawItem item;
    item.argument = (DrawArgument)list;
    item.function = DRAW_CALLBACK(particle_list_draw_points);
    item.key.order = PARTICLE_POINTS_ORDER;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_LAST);
    return 1;
}

// the colours the draws give some of EFFECT_TRACER's points after the first.
// TRACER_RED and TRACER_BLUE have an alpha of 0
#define TRACER_RED 0xfd0202
#define TRACER_BLUE 0x0202fd
#define TRACER_BLUE_BRIGHT 0x7f0202ff
#define PARRY_BLUE 0x021efd // EFFECT_PARRY's, to which the draws add alpha
// the steps for which an EFFECT_PARRY's second point keeps color
#define PARRY_FLASH_STEPS 5

int particle_list_queue_trails(ParticleList *list)
{
    Particle *particle = list->first;
    if (!particle) {
        return 0;
    }
    for (; particle; particle = particle->next) {
        if (particle->used != 1 || particle->visible != 1 ||
            particle->trail_count < 2) {
            continue;
        }
        float step = 1.0F / (particle->trail_count - 1);
        PointSet *set = point_set_add(particle->trail_count);
        if (!set) {
            continue;
        }
        for (int i = 0; i < particle->trail_count; i++) {
            Unit *owner = particle->effect_unit;
            float alpha;
            unsigned int color;
            if (particle->kind != EFFECT_STREAKS) {
                alpha =
                    (1.0F - particle_progress(particle)) * (1.0F - i * step);
                color = (unsigned char)FLOAT_WORD((alpha * 255.0F)) << 24 |
                        particle->color & 0xffffff;
            } else {
                color = particle->color;
            }
            if (particle->kind == EFFECT_FLICKER_SPARKS ||
                particle->kind == EFFECT_BLADE_SPARKS ||
                particle->kind == EFFECT_WEAPON_SPARKS ||
                (particle->kind == EFFECT_PARRY && owner->kind != CHAR_RYU &&
                 owner->kind != CHAR_E_RYU)) {
                float fade = 1.0F - particle_progress(particle);
                alpha *= 255.0F;
                color = D3DCOLOR_ARGB(
                    (unsigned int)FLOAT_WORD(alpha), particle->color >> 16,
                    (unsigned int)FLOAT_WORD(
                        ((particle->color >> 8 & 0xff) * (fade * 0.9F))),
                    (unsigned int)FLOAT_WORD(
                        ((particle->color & 0xff) * (fade * 0.6F))));
            } else if (particle->kind == EFFECT_TRACER) {
                if (i != 0) {
                    // @bug logic: the scaled alpha is never packed into color,
                    // so a tracer's points after the first would have an alpha
                    // of 0. none comes here, as all go on effect_tracer_strips
                    alpha *= 255.0F;
                    color = TRACER_RED;
                }
            } else if (particle->kind == EFFECT_PARRY) {
                // the first point keeps color, and so does the second in the
                // particle's first steps
                if (i > (particle->age < PARRY_FLASH_STEPS)) {
                    alpha *= 255.0F;
                    color = (int)alpha << 24 | PARRY_BLUE;
                }
            }
            set->points[i].x = particle->trail[i].x;
            set->points[i].y = particle->trail[i].y;
            set->points[i].z = particle->trail[i].z;
            set->points[i].color = color;
        }
        float width;
        int blend;
        switch (particle->kind) {
        case EFFECT_FLICKER_SPARKS:
        case EFFECT_FUSE_SPARKS:
        case EFFECT_FIRE_NINPO:
            width = 6.0F;
            blend = BLEND_MODE_ADD_ALPHA;
            break;
        case EFFECT_TRACER:
            width = 2.0F;
            blend = BLEND_MODE_ADD_ALPHA;
            break;
        case EFFECT_STREAKS:
            width = 2.7F;
            if (particle->mesh == EFFECT_STREAKS_COLOUR_SPRAY) {
                width = particle->vars[0].w;
            }
            blend = particle->blend;
            break;
        case 0xe:
        case EFFECT_WATER_DROPS:
        case EFFECT_BLADE_SPARKS:
        case EFFECT_PARRY:
        case 0x31:
            width = 3.0F;
            blend = BLEND_MODE_ADD_ALPHA;
            break;
        default:
            width = 3.0F;
            blend = BLEND_MODE_ADD_ALPHA;
            break;
        }
        set->blend_mode = blend;
        set->depth_test = 1;
        set->width = width;
        set->kind = POINT_SET_STRIPS;
        matrix_push_base();
        matrix_product(&matrix_current, &matrix_current, &camera_matrices.view);
        Vector seen;
        matrix_current_transform_point(&seen.x, &particle->position.x);
        matrix_pop(1);
        DrawItem item;
        item.argument = (DrawArgument)set;
        item.function = DRAW_CALLBACK(point_set_draw);
        item.key.depth = seen.z;
        draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FAR_FIRST);
    }
    return 1;
}

int particle_list_queue_strips(ParticleList *list)
{
    int total = 0;
    if (!list->first) {
        return 0;
    }
    for (Particle *counted = list->first; counted; counted = counted->next) {
        if (counted->used == 1 && counted->visible == 1 &&
            counted->trail_count >= 2) {
            total += counted->trail_count;
        }
    }
    Particle *particle = list->first;
    PointSet *set = point_set_add(total);
    if (!set) {
        return 0;
    }
    PointSetPoint *point = set->points;
    float width;
    int blend;
    // @bug memory: allocation counts visible trails of two points or more. this
    // loop writes every trail. a hidden particle or one-point trail can overrun
    // the set
    //
    // @bug arithmetic: one point gives an infinite step and NaN alpha
    for (; particle; particle = particle->next) {
        float step = 1.0F / (particle->trail_count - 1);
        float (*row)[4] = particle->trail_floats;
        for (int i = 0; i < particle->trail_count; i++, row++) {
            float alpha;
            unsigned int color;
            if (particle->kind == EFFECT_TRACER) {
                float faded = i * step * 0.6F;
                alpha = faded;
                color = (unsigned char)FLOAT_WORD((faded * 255.0F)) << 24 |
                        particle->color & 0xffffff;
            } else if (particle->kind != EFFECT_STREAKS) {
                alpha =
                    (1.0F - particle_progress(particle)) * (1.0F - i * step);
                color = (unsigned char)FLOAT_WORD((alpha * 255.0F)) << 24 |
                        particle->color & 0xffffff;
            } else {
                color = particle->color;
            }
            //
            switch (particle->kind) {
            case EFFECT_FLICKER_SPARKS:
            case EFFECT_BLADE_SPARKS:
            case EFFECT_WEAPON_SPARKS: {
                float fade = 1.0F - particle_progress(particle);
                alpha *= 255.0F;
                color = D3DCOLOR_ARGB(
                    (unsigned int)FLOAT_WORD(alpha), particle->color >> 16,
                    (unsigned int)FLOAT_WORD(
                        ((particle->color >> 8 & 0xff) * (fade * 0.9F))),
                    (unsigned int)FLOAT_WORD(
                        ((particle->color & 0xff) * (fade * 0.6F))));
                break;
            }
            case EFFECT_PARRY: {
                unsigned short owner_kind = particle->effect_unit->kind;
                if (owner_kind != CHAR_RYU && owner_kind != CHAR_E_RYU) {
                    float fade = 1.0F - particle_progress(particle);
                    alpha *= 255.0F;
                    color = D3DCOLOR_ARGB(
                        (unsigned int)FLOAT_WORD(alpha), particle->color >> 16,
                        (unsigned int)FLOAT_WORD(
                            ((particle->color >> 8 & 0xff) * (fade * 0.9F))),
                        (unsigned int)FLOAT_WORD(
                            ((particle->color & 0xff) * (fade * 0.6F))));
                } else {
                    int limit;
                    if (particle->age < PARRY_FLASH_STEPS) {
                        limit = 1;
                    } else {
                        limit = 0;
                    }
                    if (i > limit) {
                        alpha *= 255.0F;
                        color = (int)alpha << 24 | PARRY_BLUE;
                    }
                }
                break;
            }
            case EFFECT_TRACER:
                if (i == 1) {
                    if (particle->unit->kind == ITEM_M_BLT_04 ||
                        particle->unit->kind == ITEM_M_BLT_00) {
                        color = TRACER_BLUE_BRIGHT;
                    }
                } else if (i == 2) {
                    // @bug logic: the tracer never packs the scaled alpha into
                    // color. its third point keeps alpha zero and contributes
                    // nothing with BLEND_MODE_ADD_ALPHA
                    alpha *= 255.0F;
                    if (particle->unit->kind == ITEM_M_BLT_04 ||
                        particle->unit->kind == ITEM_M_BLT_00) {
                        color = TRACER_BLUE;
                    } else {
                        color = TRACER_RED;
                    }
                }
                break;
            }
            point->x = (*row)[0];
            point->y = (*row)[1];
            point->z = (*row)[2];
            point->color = color;
            point++;
        }
        switch (particle->kind) {
        case EFFECT_FLICKER_SPARKS:
        case EFFECT_FUSE_SPARKS:
            width = 6.0F;
            blend = BLEND_MODE_ADD_ALPHA;
            break;
        case EFFECT_TRACER:
            switch (particle->unit->kind) {
            case ITEM_BULLT_02:
            case ITEM_BULLT_08:
            case ITEM_BULLT_10:
            case ITEM_BULLT_11:
            case ITEM_M_BLT_10:
                width = 4.0F;
                break;
            default:
                width = 2.5F;
                break;
            }
            blend = BLEND_MODE_ADD_ALPHA;
            break;
        case EFFECT_BLADE_SPARKS:
            width = 4.0F;
            blend = BLEND_MODE_ADD_ALPHA;
            break;
        case EFFECT_STREAKS:
            width = 1.5F;
            blend = particle->blend;
            break;
        case 0x68:
            width = 3.9F;
            blend = BLEND_MODE_ADD_ALPHA;
            break;
        case 0xe:
        case EFFECT_WATER_DROPS:
        case EFFECT_PARRY:
        case 0x31:
            width = 3.0F;
            blend = BLEND_MODE_ADD_ALPHA;
            break;
        default:
            width = 3.0F;
            blend = BLEND_MODE_ADD_ALPHA;
            break;
        }
    }
    Particle *first = list->first;
    set->blend_mode = blend;
    set->depth_test = 1;
    set->width = width;
    set->kind = POINT_SET_STRIPS;
    set->strip_length = first->trail_count;
    matrix_push_base_inline();
    matrix_product(&matrix_current, &matrix_current, &camera_matrices.view);
    Vector seen;
    matrix_current_transform_point(&seen.x, &first->position.x);
    matrix_stack_pop();
    DrawItem item;
    item.argument = (DrawArgument)set;
    item.function = DRAW_CALLBACK(point_set_draw);
    item.key.depth = seen.z;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FAR_FIRST);
    return 1;
}

int particle_list_queue_distortion(ParticleList *list)
{
    if (!list->first) {
        return 0;
    }
    Particle *particle = list->first;
    matrix_push_base();
    matrix_product(&matrix_current, &matrix_current, &camera_matrices.view);
    matrix_product(&matrix_current, &matrix_current,
                   &camera_matrices.plain_projection);
    __declspec(align(16)) Matrix view_projection;
    matrix_current_get(&view_projection);
    matrix_pop(1);
    EffectVertex *vertices = distortion_quad_vertices;
    distortion_quad_count = 0;
    for (; particle; particle = particle->next) {
        if (particle->used == 1 && particle->visible == 1) {
            particle->position.w = 1.0F;
            matrix_load_base();
            matrix_scale_by(&particle->size.x);
            matrix_product(&matrix_current, &camera_matrices.rotation,
                           &matrix_current);
            matrix_move(&particle->position.x);
            // @hack redundant: a copy of matrix_current that nothing reads
            __declspec(align(16)) Matrix world;
            matrix_current_get(&world);
            // @bug memory: a default list holds 129 particles. there is no
            // DISTORTION_QUADS check, so the last quad can overrun
            // distortion_quad_vertices
            distortion_quad_queue(vertices, particle->size.x,
                                  &particle->position, &view_projection,
                                  (int)(particle->alpha * 255.0F) << 24 |
                                      0xffffff,
                                  particle->wobble_factor, list->texture);
            vertices += 4;
        }
    }
    return 1;
}

// what particle_list_queue_item queues. its draws take their matrices from
// worlds[0] and worlds[1] by turns, since world_set_cached skips a matrix at
// the address it holds
void particle_list_draw_meshes(ParticleList *list)
{
    int slot = 0;
    if (!list->first) {
        return;
    }
    Particle *particle = list->first;
    state_cache.transforms[D3DTS_WORLD] = &matrix_base;
    D3DDevice::SetTransform(D3DTS_WORLD, (const D3DMATRIX *)&matrix_base);
    matrix_stack_push();
    __declspec(align(16)) Matrix worlds[2];
    for (; particle; particle = particle->next) {
        if (particle->used != 1 || particle->visible != 1) {
            continue;
        }
        if (particle->tied_to_unit && particle->unit &&
            particle->unit->shown != 1) {
            continue;
        }
        if (!particle->model || !particle->model->nodes.first) {
            continue;
        }
        float alpha = particle->alpha;
        matrix_load_base();
        if (particle->faces_camera) {
            matrix_product(&matrix_current, &camera_matrices.rotation,
                           &matrix_current);
        }
        matrix_rotate_z_radians(particle->angles.z);
        matrix_rotate_y_radians(particle->angles.y);
        matrix_rotate_x_radians(particle->angles.x);
        matrix_scale_by(&particle->size.x);
        matrix_move(&particle->position.x);
        matrix_copy_inline(&worlds[slot], &matrix_current);
        if (model_file_mesh_count(particle->model->file) <= particle->mesh) {
            continue;
        }
        if (particle->fades_near) {
            float distance_squared =
                vector_distance_squared(&camera.position, &particle->position);
            if (distance_squared < particle_fade_near) {
                continue;
            }
            if (distance_squared < particle_fade_far) {
                float level = particle_fade_level(distance_squared);
                alpha *= level;
            }
        }
        if (particle->sets_states != 1) {
            mesh_draw(model_file_mesh(particle->model->file, particle->mesh),
                      &worlds[slot], 0, alpha);
        } else {
            mesh_draw(model_file_mesh(particle->model->file, particle->mesh),
                      &worlds[slot],
                      model_node_find(particle->model, particle->mesh)->states,
                      alpha);
        }
        slot ^= 1;
    }
    matrix_stack_pop();
}

int particle_list_queue_item(ParticleList *list)
{
    DrawItem item;
    item.argument = (DrawArgument)list;
    item.function = DRAW_CALLBACK(particle_list_draw_meshes);
    // @hack spelling: key_is_order picks whether to copy the key as an order or
    // a depth. item.key = list->key copies it in one assignment
    if (list->key_is_order) {
        item.key.order = list->key.order;
    } else {
        item.key.depth = list->key.depth;
    }
    draw_queue_add(DRAW_GROUP_FRAME, &item, list->bucket);
    return 1;
}

void distortion_quad_queue(EffectVertex *vertices, float half,
                           const Vector *center, const Matrix *view_projection,
                           unsigned int color, float wobble_factor,
                           D3DTexture *texture)
{
    if (world_paused != 1) {
        int phase = system_state.frame_count % 6 - 3;
        if (phase <= 0) {
            phase = 3 - system_state.frame_count % 6;
        }
        wobble_level = float_round(phase * 28.666666F + 64.0F) / 256.0F;
    }
    float wobble = wobble_level * wobble_factor;
    Vector point;
    Vector corners[4];
    // @hack redundant: a w of 0 that matrix_transform_point overwrites
    point.w = 0.0F;
    // @hack spelling: set all zero components first, then assign the nonzero
    // offsets to the corners
    corners[0].x = 0.0F;
    corners[0].z = 0.0F;
    corners[1].y = 0.0F;
    corners[1].z = 0.0F;
    corners[2].y = 0.0F;
    corners[2].z = 0.0F;
    corners[3].x = 0.0F;
    corners[3].z = 0.0F;
    corners[0].y = -half;
    corners[2].x = -half;
    corners[1].x = half;
    corners[3].y = half;
    EffectVertex *first = vertices;
    // @hack redundant: the way from the camera's target to the camera,
    // normalized and not read
    vector_subtract(&point, &camera.position, &camera.target);
    vector_normalize(&point, &point);
    // @hack redundant: a push and a pop with nothing between
    matrix_stack_push();
    matrix_stack_pop();
    matrix_stack_push();
    matrix_rotate_y(camera.angle_x);
    for (int i = 0; i < 4; i++) {
        matrix_current_transform_direction_in_place(&corners[i].x);
        vector_add(&corners[i], center, &corners[i]);
    }
    matrix_stack_pop();
    float us[4] = {0.0F, 1.0F, 0.0F, 1.0F};
    float vs[4] = {0.0F, 0.0F, 1.0F, 1.0F};
    for (int i = 0; i < 4; i++) {
        matrix_transform_point(view_projection, &point.x, &corners[i].x);
        vector_scale_all(&point, &point, 1.0F / point.w);
        vertices->x = corners[i].x;
        vertices->y = corners[i].y;
        vertices->z = corners[i].z;
        vertices->color = color;
        vertices->u = (point.x + 1.0F) * 0.5F + wobble;
        vertices->v = wobble + 1.0F - (point.y + 1.0F) * 0.5F;
        vertices->u1 = us[i];
        vertices->v1 = vs[i];
        vertices++;
    }
    matrix_push_base_inline();
    matrix_product(&matrix_current, &matrix_current, &camera_matrices.view);
    matrix_current_transform_point(&point.x, &center->x);
    matrix_stack_pop();
    distortion_quad_draws[distortion_quad_count].count = 2;
    distortion_quad_draws[distortion_quad_count].vertices = first;
    distortion_quad_draws[distortion_quad_count].matrix = &matrix_base;
    distortion_quad_draws[distortion_quad_count].blend_mode = BLEND_MODE_ALPHA;
    distortion_quad_draws[distortion_quad_count].combiner = COMBINER_TEXTURE;
    distortion_quad_draws[distortion_quad_count].depth_test = 1;
    distortion_quad_draws[distortion_quad_count].blend_op = BLEND_OP_ADD;
    distortion_quad_draws[distortion_quad_count].texture =
        screen_buffers[1].texture;
    distortion_quad_draws[distortion_quad_count].alpha_texture = texture;
    DrawItem item;
    item.argument = (DrawArgument)&distortion_quad_draws[distortion_quad_count];
    item.function = DRAW_CALLBACK(vertex_strip_draw);
    item.key.depth = point.z;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FAR_FIRST);
    distortion_quad_count++;
}
