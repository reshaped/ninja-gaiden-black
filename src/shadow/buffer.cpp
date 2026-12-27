#include <d3d8.h>
#include <d3d8types.h>
#include <d3dx8math.h>
#include <math.h>
#include <string.h>
#include <xgraphics.h>
#include "camera/view.h"
#include "d3d8/pixel_shader.h"
#include "d3d8/vertex_shader.h"
#include "game/play.h"
#include "lighting/lighting.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_pass.h"
#include "render/pass_states.h"
#include "render/shader.h"
#include "render/state_cache.h"
#include "render/stencil.h"
#include "scene/scene.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/receiver.h"
#include "shadow/volume.h"
#include "stage/stage.h"
#include "system/compiler.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/part.h"
#include "unit/unit.h"
#include "shadow/buffer/values.inc"

// any negative w terminates the caster sphere list
#define SPHERE_EMPTY (-1.0F)
// excess parts share the final slot. no view reads that slot
#define FOCUS_SPHERES 23
// the depth of a D3DFMT_LIN_D24S8 texel at a view's far plane
#define BUFFER_DEPTH_FAR 16777215.0F

void focus_shadow_target_begin(unsigned char index);

unsigned int shadow_program_slots[RECEIVER_SHADERS] = {
#include "shadow/buffer/shadow_program_slots.inc"
};

// receiver shaders 1 and 3 share shader 0's program
unsigned int receiver_normal_declaration[5] = {
#include "shadow/buffer/receiver_normal_declaration.inc"
};
unsigned int receiver_normal_diffuse_declaration[6] = {
#include "shadow/buffer/receiver_normal_diffuse_declaration.inc"
};
unsigned int receiver_blend_1_declaration[6] = {
#include "shadow/buffer/receiver_blend_1_declaration.inc"
};
unsigned int receiver_blend_2_declaration[6] = {
#include "shadow/buffer/receiver_blend_2_declaration.inc"
};
unsigned int receiver_diffuse_declaration[5] = {
#include "shadow/buffer/receiver_diffuse_declaration.inc"
};
unsigned int receiver_untextured_declaration[6] = {
#include "shadow/buffer/receiver_untextured_declaration.inc"
};
unsigned int receiver_normal_program[77] = {
#include "shadow/buffer/receiver_normal_program.inc"
};
unsigned int receiver_diffuse_program[53] = {
#include "shadow/buffer/receiver_diffuse_program.inc"
};
unsigned int receiver_blend_1_program[93] = {
#include "shadow/buffer/receiver_blend_1_program.inc"
};
unsigned int receiver_blend_2_program[121] = {
#include "shadow/buffer/receiver_blend_2_program.inc"
};

float caster_pixel_level[4] = {
#include "shadow/buffer/caster_pixel_level.inc"
};

float focus_pixel_floor = SHADOW_PIXEL_FLOOR_INITIAL;

unsigned int shadow_fade_back_left;

int shadow_load_force;

// projection for the focus buffer. focus_view copies this and focus_look
Matrix focus_projection;

int shadow_receive_flags;

int focus_receivers_enabled;

// a null model ends them, unless they fill the list
ShadowCaster shadow_casters[SHADOW_CASTERS];

Vector shadow_eye;

float shadow_fade_floor;

int shadow_load_level;

int shadow_fade_phase;

// the parts drawn into the focus buffer this frame, as spheres in the world
Vector focus_spheres[FOCUS_SPHERES];

const TurnedBox *stage_shadow_boxes[STAGES];

unsigned short *stage_shadow_rules[STAGES][SHADOW_BUFFERS];

int player_shadow_volumes_on;

unsigned int shadow_fade_away_steps;

unsigned int shadow_fade_away_left;

ShadowView caster_view;

Matrix focus_look;

int shadow_fade_on;

// 1 if the last request was to raise the load level. a request moves the level
// only if the last went the same way. a reset counts as one to lower it
int shadow_load_asked_up;

int unread_8cde14; // cleared as the focus buffer begins

int shadow_direction_blending;

// the depth buffer while a buffer is drawn: its texture's first level
D3DSurface *buffer_depth_surface;

Vector shadow_target;

unsigned int shadow_fade_back_steps;

ShadowView focus_view;

float player_volume_darkness_scale;

int focus_shadow_off;

unsigned int receiver_index_count;

Vector shadow_direction;

D3DSurface focus_color_surface;

unsigned int shadow_direction_steps_left;

unsigned short shadow_rule_slot_stages[SHADOW_BUFFERS];

int focus_view_kept;

unsigned int shadow_fade_gone_steps;

unsigned char focus_unit;

unsigned short shadow_rule_slot_keys[SHADOW_BUFFERS];

unsigned int shadow_direction_steps;

int shadow_casters_on;

// each caster's sphere in the world
Vector shadow_caster_spheres[SHADOW_CASTERS];

unsigned int shadow_fade_gone_left;

Vector caster_light_direction;

Vector focus_light_direction;

D3DTexture *focus_shadow_texture = 0;

D3DTexture *caster_shadow_texture = 0;

D3DSurface *focus_color_target = 0;

D3DSurface *caster_color_target = 0;

// restore both device surfaces after drawing each shadow buffer
D3DSurface *saved_render_target = 0;
D3DSurface *saved_depth_buffer = 0;

VertexShaderHandle shadow_vertex_shaders[RECEIVER_SHADERS] = {0};

struct PixelShader *shadow_pixel_shader = 0;

// next free entry in focus_spheres
Vector *focus_sphere_next = 0;

int (*caster_unit_filter)(Unit *unit) = 0;

float focus_view_roll = 0;

float caster_view_roll = 0;

float shadow_fade_level = 0;

unsigned int focus_strip_count = 0; // nothing reads it

int shadow_mode = 0;

D3DXMATRIX focus_texture_transposed;

int unread_c08b38; // cleared each step

D3DXMATRIX caster_texture_matrix;

D3DXMATRIX caster_texture_transposed;

D3DXMATRIX caster_to_screen_transposed;

D3DXMATRIX focus_texture_matrix;

D3DXMATRIX focus_to_screen_transposed;

void shadow_reset(void)
{
    memset(stage_shadow_receivers, 0, sizeof(stage_shadow_receivers));
    memset(unit_shadow_receivers, 0, sizeof(unit_shadow_receivers));
    shadow_casters_on = 0;
    for (int i = 0; i < SHADOW_CASTERS; i++) {
        shadow_caster_spheres[i].w = SPHERE_EMPTY;
        shadow_casters[i].model = 0;
    }
    shadow_receive_flags = SHADOW_RECEIVE_STAGES | SHADOW_RECEIVE_UNITS;
    for (int i = 0; i < FOCUS_SPHERES; i++) {
        focus_spheres[i].w = SPHERE_EMPTY;
    }
    memset(stage_shadow_boxes, 0, sizeof(stage_shadow_boxes));
    memset(stage_shadow_rules, 0, sizeof(stage_shadow_rules));
    for (int i = 0; i < SHADOW_BUFFERS; i++) {
        shadow_rule_slot_keys[i] = 0;
    }
    for (int i = 0; i < SHADOW_BUFFERS; i++) {
        shadow_rule_slot_stages[i] = STAGE_NONE;
    }
    caster_unit_filter = 0;
    shadow_direction_blending = 0;
    shadow_direction_steps_left = 0;
    shadow_direction_steps = 0;
    shadow_direction_set(SHADOW_DIRECTION_RESET_TILT,
                         SHADOW_DIRECTION_RESET_TURN);
    focus_pixel_floor = caster_pixel_level[0] = caster_pixel_level[1] =
        caster_pixel_level[2] = SHADOW_PIXEL_LEVEL_RESET;
    shadow_fade_on = 0;
    shadow_fade_phase = SHADOW_FADE_AWAY;
    shadow_fade_away_steps = 0;
    shadow_fade_away_left = 0;
    shadow_fade_gone_steps = 0;
    shadow_fade_gone_left = 0;
    shadow_fade_back_steps = 0;
    shadow_fade_back_left = 0;
    focus_receivers_enabled = 1;
    player_shadow_volumes_on = 0;
    focus_view_kept = 0;
    shadow_load_force = 0;
    shadow_load_level = 0;
    shadow_load_asked_up = 0;
    shadow_fade_level = 0.0F;
}

void shadow_casters_enable(int on)
{
    int was = shadow_casters_on;
    shadow_casters_on = on;
    if (was != on && on != 0) {
        // @hack link: repeat the shadow_casters_clear loop here. calling it is
        // shorter, but the written loop keeps this function out of line in
        // shadow_projector_step
        for (unsigned int i = 0; i < SHADOW_CASTERS; i++) {
            shadow_caster_spheres[i].w = SPHERE_EMPTY;
            shadow_casters[i].model = 0;
            shadow_casters[i].node = 0;
        }
    }
}

void shadow_casters_clear(void)
{
    for (unsigned int i = 0; i < SHADOW_CASTERS; i++) {
        shadow_caster_spheres[i].w = SPHERE_EMPTY;
        shadow_casters[i].model = 0;
        shadow_casters[i].node = 0;
    }
}

void shadow_casters_add(ShadowCaster *list)
{
    unsigned int i;
    for (i = 0; i < SHADOW_CASTERS; i++) {
        if (shadow_caster_spheres[i].w < 0.0F) {
            break;
        }
    }
    while (list->model) {
        // @bug memory: a full list has no null model to end it.
        // shadow_casters_update and caster_shadow_draw then read past
        // shadow_casters, and spheres can be written past
        // shadow_caster_spheres. hell_shadow_list adds up to 255 casters
        if (i != SHADOW_CASTERS) {
            vector_copy(
                &shadow_caster_spheres[i],
                &model_mesh(list->model, list->node->mesh_index)->sphere);
            float radius = shadow_caster_spheres[i].w;
            // @hack redundant: a w of 1 that the transform overwrites unread
            shadow_caster_spheres[i].w = 1.0F;
            point_transform_inline(&shadow_caster_spheres[i].x,
                                   &shadow_caster_spheres[i].x,
                                   list->node->matrix);
            shadow_caster_spheres[i].w = radius;
            shadow_casters[i] = *list;
            i++;
        }
        list++;
    }
}

void shadow_casters_update(void)
{
    ShadowCaster *caster = shadow_casters;
    for (int i = 0; caster->model; i++, caster++) {
        if (!caster->node || !caster->node->matrix) {
            break;
        }
        vector_copy(
            &shadow_caster_spheres[i],
            &model_mesh(caster->model, caster->node->mesh_index)->sphere);
        float radius = shadow_caster_spheres[i].w;
        // @hack redundant: a w of 1, as in shadow_casters_add
        shadow_caster_spheres[i].w = 1.0F;
        point_transform_inline(&shadow_caster_spheres[i].x,
                               &shadow_caster_spheres[i].x,
                               caster->node->matrix);
        shadow_caster_spheres[i].w = radius;
    }
}

// grow the enclosing sphere for each caster. move its centre toward the caster
// and increase its radius by half the overhang
void shadow_casters_bound(float *centre, float *radius_out)
{
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
    float radius = 0.0F;
    for (unsigned int i = 0; i < SHADOW_CASTERS; i++) {
        if (shadow_caster_spheres[i].w < 0.0F) {
            break;
        }
        if (i == 0) {
            x = shadow_caster_spheres[0].x;
            y = shadow_caster_spheres[0].y;
            z = shadow_caster_spheres[0].z;
            radius = shadow_caster_spheres[0].w;
            continue;
        }
        Vector apart;
        apart.x = x - shadow_caster_spheres[i].x;
        apart.y = y - shadow_caster_spheres[i].y;
        apart.z = z - shadow_caster_spheres[i].z;
        float distance = sqrt(vector_length_squared(&apart));
        if (radius >= distance + shadow_caster_spheres[i].w) {
            continue;
        }
        Vector move;
        move.x = shadow_caster_spheres[i].x - x;
        move.y = shadow_caster_spheres[i].y - y;
        move.z = shadow_caster_spheres[i].z - z;
        // @bug logic: a sphere that holds the whole bound should replace it.
        // here the bound stays smaller, and the near plane can cut the
        // caster
        float grown = (shadow_caster_spheres[i].w + (distance + radius)) * 0.5F;
        vector_set_length(&move, &move, grown - radius);
        x = move.x + x;
        y = move.y + y;
        z = move.z + z;
        radius = grown;
    }
    centre[0] = x;
    centre[1] = y;
    centre[2] = z;
    *radius_out = radius;
}

// how far the casters' spheres reach to the side of the line from eye through
// centre, which sets the view's angle
void shadow_casters_reach(const Vector *eye, const Vector *centre, float *reach)
{
    float most = 0.0F;
    Vector x_axis = {1.0F, 0.0F, 0.0F, 0.0F};
    Vector toward;
    vector_subtract(&toward, centre, eye);
    float tilt, turn;
    vector_turn_and_tilt(&x_axis, &toward, &tilt, &turn);
    matrix_push_base();
    matrix_translate(&centre->x);
    matrix_rotate_y_radians(turn);
    matrix_rotate_x_radians(tilt);
    matrix_invert_rigid();
    // @hack redundant: a copy of the current matrix that nothing reads
    __declspec(align(16)) Matrix inverse;
    matrix_current_get(&inverse);
    for (unsigned int i = 0; i < SHADOW_CASTERS; i++) {
        if (shadow_caster_spheres[i].w < 0.0F) {
            break;
        }
        matrix_transform_point(&matrix_current, &toward.x,
                               &shadow_caster_spheres[i].x);
        // @bug logic: the matrix aligns x with the line's heading. only a
        // vertical line has both x and y perpendicular to it. near-horizontal
        // views can miss casters on either side
        float distance = sqrt(toward.x * toward.x + toward.y * toward.y) +
                         shadow_caster_spheres[i].w;
        if (distance > most) {
            most = distance;
        }
    }
    matrix_stack_pop();
    *reach = most;
}

void caster_view_set(void)
{
    Matrix look;
    Matrix projection;
    Matrix identity;
    Matrix texels;
    Matrix product;
    float reach;
    Vector centre;
    float radius;
    if (!shadow_casters[0].model) {
        return;
    }
    if (shadow_target.w < 0.0F) {
        shadow_casters_bound(&centre.x, &radius);
        shadow_casters_reach(&shadow_eye, &centre, &reach);
        centre.w = 1.0F;
    } else {
        centre.x = shadow_target.x;
        centre.y = shadow_target.y;
        centre.z = shadow_target.z;
        reach = shadow_target.w;
        radius = shadow_target.w;
    }
    caster_light_direction.x = shadow_eye.x - centre.x;
    caster_light_direction.y = shadow_eye.y - centre.y;
    caster_light_direction.z = shadow_eye.z - centre.z;
    matrix_look_at(&look, &shadow_eye, &centre,
                   DEGREES_RADIANS(caster_view_roll));
    caster_view.view = look;
    float near_plane = vector_distance(&shadow_eye, &centre) - radius;
    float far_plane = near_plane + CASTER_VIEW_DEPTH;
    float angle = asin(reach / near_plane) * 2.0F;
    float tangent = tan(angle * 0.5F);
    float scale = 1.0F / tangent;
    float depth = far_plane / (far_plane - near_plane);
    projection.m[0] = scale;
    projection.m[1] = 0.0F;
    projection.m[2] = 0.0F;
    projection.m[3] = 0.0F;
    projection.m[4] = 0.0F;
    projection.m[5] = scale;
    projection.m[6] = 0.0F;
    projection.m[7] = 0.0F;
    projection.m[8] = 0.0F;
    projection.m[9] = 0.0F;
    projection.m[10] = depth;
    projection.m[11] = 1.0F;
    projection.m[12] = 0.0F;
    projection.m[13] = 0.0F;
    projection.m[14] = -depth * near_plane;
    projection.m[15] = 0.0F;
    caster_view.projection = projection;
    caster_view.view_near = near_plane;
    caster_view.view_far = far_plane;
    caster_view.fov = angle;
    matrix_identity(&identity);
    D3DXMatrixMultiply(&product, &identity, &camera_matrices.view);
    D3DXMatrixMultiply(&caster_to_screen_transposed, &product,
                       &camera_matrices.projection);
    D3DXMatrixTranspose(&caster_to_screen_transposed,
                        &caster_to_screen_transposed);
    D3DSURFACE_DESC description;
    D3DTexture_GetLevelDesc(caster_shadow_texture, 0, &description);
    // @hack redundant: copy look in through a cast and multiply in place. the
    // multiply can read look directly
    *(Matrix *)&caster_texture_matrix = look;
    D3DXMatrixMultiply(&caster_texture_matrix, &caster_texture_matrix,
                       &projection);
    // from the projection's x and y, -1 to 1, to the centres of texels
    matrix_identity(&texels);
    float half_width = (float)description.Width * 0.5F;
    texels.m[0] = half_width;
    float half_height = (float)description.Height * 0.5F;
    texels.m[5] = -half_height;
    texels.m[10] = BUFFER_DEPTH_FAR;
    texels.m[12] = half_width + 0.5F;
    texels.m[13] = half_height + 0.5F;
    D3DXMatrixMultiply(&caster_texture_matrix, &caster_texture_matrix, &texels);
    D3DXMatrixMultiply(&caster_texture_transposed, &identity,
                       &caster_texture_matrix);
    D3DXMatrixTranspose(&caster_texture_transposed, &caster_texture_transposed);
}

void caster_shadow_draw(void)
{
    if (steps_left().count) {
        return;
    }
    if (!shadow_casters[0].model) {
        return;
    }
    buffer_depth_surface =
        D3DTexture_GetSurfaceLevel2_inline(caster_shadow_texture, 0);
    D3DSURFACE_DESC description;
    D3DTexture_GetLevelDesc(caster_shadow_texture, 0, &description);
    D3DDevice_SetRenderTarget(caster_color_target, buffer_depth_surface);
    D3DVIEWPORT8 viewport;
    viewport.X = 0;
    viewport.Y = 0;
    viewport.Width = description.Width;
    viewport.Height = description.Height;
    viewport.MinZ = 0.0F;
    viewport.MaxZ = 1.0F;
    D3DDevice_SetViewport(&viewport);
    D3DDevice_Clear(0, 0, D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 1.0F, 0);
    view_set_cached(&caster_view.view);
    projection_set_cached(&caster_view.projection);
    render_state_set_cached_inline(D3DRS_COLORWRITEENABLE, 0);
    texture_stage_state_set_cached_inline(0, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(0, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(0, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    render_state_set_cached_inline(D3DRS_SOLIDOFFSETENABLE, 1);
    float offset = 0.0F;
    float slope = 1.0F;
    render_state_set_cached_inline(D3DRS_POLYGONOFFSETZOFFSET,
                                   *(unsigned int *)&offset);
    render_state_set_cached_inline(D3DRS_POLYGONOFFSETZSLOPESCALE,
                                   *(unsigned int *)&slope);
    for (ShadowCaster *caster = shadow_casters; caster->model; caster++) {
        Mesh *mesh = model_mesh(caster->model, caster->node->mesh_index);
        PassStates *states = caster->node->states;
        int mesh_states = states && states->key == PASS_STATES_MESH;
        // @hack redundant: a barrier before the matrix is read
        _ReadWriteBarrier();
        const Matrix *matrix = caster->node->matrix;
        if (!matrix) {
            continue;
        }
        transform_set_cached(D3DTS_WORLD, matrix);
        if (mesh_states) {
            // skip states->after. these changes persist
            state_commands_apply(states->before);
            render_state_set_cached_inline(
                D3DRS_VERTEXBLEND, mesh->parts[0].material->vertex_blend);
        }
        MeshPart *part = mesh->parts;
        for (unsigned int i = 0; i < mesh->part_count; part++, i++) {
            Material *material = part->material;
            VertexRun *run = material->run;
            vertex_shader_set_cached_inline(run->vertex_shader);
            D3DDevice_SetStreamSource(0, run->vertices, run->stride);
            material_strip_draw(material);
        }
        if (mesh_states) {
            render_state_set_cached_inline(D3DRS_VERTEXBLEND, D3DVBF_DISABLE);
        }
    }
    D3DDevice_SetRenderTarget(saved_render_target, saved_depth_buffer);
    render_state_set_cached_inline(D3DRS_COLORWRITEENABLE,
                                   D3DCOLORWRITEENABLE_ALL);
    render_state_set_cached_inline(D3DRS_SOLIDOFFSETENABLE, 0);
    view_set_cached(&camera_matrices.view);
    projection_set_cached(&camera_matrices.projection);
    D3DResource_Release(buffer_depth_surface);
}

// reload receiver programs before drawing because D3DDevice_SetVertexShader can
// overwrite them
void shadow_programs_load(int argument)
{
    if (!shadow_vertex_shaders[RECEIVER_SHADER_NORMAL]) {
        return;
    }
    D3DDevice_LoadVertexShader(shadow_vertex_shaders[RECEIVER_SHADER_NORMAL],
                               shadow_program_slots[RECEIVER_SHADER_NORMAL]);
    D3DDevice_LoadVertexShader(
        shadow_vertex_shaders[RECEIVER_SHADER_NORMAL_DIFFUSE],
        shadow_program_slots[RECEIVER_SHADER_NORMAL_DIFFUSE]);
    D3DDevice_LoadVertexShader(shadow_vertex_shaders[RECEIVER_SHADER_DIFFUSE],
                               shadow_program_slots[RECEIVER_SHADER_DIFFUSE]);
    D3DDevice_LoadVertexShader(
        shadow_vertex_shaders[RECEIVER_SHADER_UNTEXTURED],
        shadow_program_slots[RECEIVER_SHADER_UNTEXTURED]);
    D3DDevice_LoadVertexShader(shadow_vertex_shaders[RECEIVER_SHADER_BLEND_1],
                               shadow_program_slots[RECEIVER_SHADER_BLEND_1]);
    D3DDevice_LoadVertexShader(shadow_vertex_shaders[RECEIVER_SHADER_BLEND_2],
                               shadow_program_slots[RECEIVER_SHADER_BLEND_2]);
}

#define FOCUS_BUFFER_SIZE 0x80 // across and down, in texels

// pack each shader immediately below the previous one in program memory.
// subtract 1 from the handle to recover the VertexShader address
static inline void receiver_shader_make(int index,
                                        const unsigned int *declaration,
                                        const unsigned int *program)
{
    D3DDevice_CreateVertexShader(declaration, program,
                                 &shadow_vertex_shaders[index], 0);
    VertexShaderHandle handle = shadow_vertex_shaders[index];
    // @hack redundant: read the previous slot into limit before a barrier. the
    // subtraction can read that slot itself
    unsigned int limit = shadow_program_slots[index - 1];
    _ReadWriteBarrier();
    shadow_program_slots[index] =
        limit - ((VertexShader *)(handle - 1))->length;
    D3DDevice_LoadVertexShader(handle, shadow_program_slots[index]);
}

// PSC0Mapping, four bits to a stage from stage 0 up. stage 1 and those past 3
// take no constant
#define RECEIVER_PIXEL_C0_MAPPING                                              \
    (0xffff00f0 | RECEIVER_PIXEL_LEVEL << 12 | RECEIVER_PIXEL_LIT << 8 |       \
     RECEIVER_PIXEL_SHADED)

void shadow_resources_create(void)
{
    if (!focus_shadow_texture) {
        device_create_texture(FOCUS_BUFFER_SIZE, FOCUS_BUFFER_SIZE,
                              D3DFMT_LIN_D24S8, &focus_shadow_texture);
    }
    memset(&focus_color_surface, 0, sizeof(focus_color_surface));
    XGSetSurfaceHeader(FOCUS_BUFFER_SIZE, FOCUS_BUFFER_SIZE, D3DFMT_LIN_R5G6B5,
                       &focus_color_surface, 0, 0);
    focus_color_target = &focus_color_surface;
    // @bug memory: every call leaks both references
    saved_render_target = D3DDevice_GetRenderTarget();
    saved_depth_buffer = D3DDevice_GetDepthStencilSurface();
    if (!shadow_vertex_shaders[RECEIVER_SHADER_NORMAL]) {
        D3DDevice_CreateVertexShader(
            receiver_normal_declaration, receiver_normal_program,
            &shadow_vertex_shaders[RECEIVER_SHADER_NORMAL], 0);
        VertexShaderHandle handle =
            shadow_vertex_shaders[RECEIVER_SHADER_NORMAL];
        // the first slot starts out as the end of all the programs
        shadow_program_slots[RECEIVER_SHADER_NORMAL] -=
            ((VertexShader *)(handle - 1))->length;
        D3DDevice_LoadVertexShader(
            handle, shadow_program_slots[RECEIVER_SHADER_NORMAL]);
        receiver_shader_make(RECEIVER_SHADER_NORMAL_DIFFUSE,
                             receiver_normal_diffuse_declaration,
                             receiver_normal_program);
        receiver_shader_make(RECEIVER_SHADER_DIFFUSE,
                             receiver_diffuse_declaration,
                             receiver_diffuse_program);
        receiver_shader_make(RECEIVER_SHADER_UNTEXTURED,
                             receiver_untextured_declaration,
                             receiver_normal_program);
        receiver_shader_make(RECEIVER_SHADER_BLEND_1,
                             receiver_blend_1_declaration,
                             receiver_blend_1_program);
        receiver_shader_make(RECEIVER_SHADER_BLEND_2,
                             receiver_blend_2_declaration,
                             receiver_blend_2_program);
        D3DPIXELSHADERDEF definition;
        memset(&definition, 0, sizeof(definition));
        // @hack redundant: the fields below set to 0, as the memset has done
        definition.PSCombinerCount = PS_COMBINERCOUNT(
            4, PS_COMBINERCOUNT_UNIQUE_C0 | PS_COMBINERCOUNT_UNIQUE_C1 |
                   PS_COMBINERCOUNT_MUX_MSB);
        definition.PSTextureModes =
            PS_TEXTUREMODES(PS_TEXTUREMODES_PROJECT2D, PS_TEXTUREMODES_NONE,
                            PS_TEXTUREMODES_NONE, PS_TEXTUREMODES_NONE);
        definition.PSInputTexture = 0;
        definition.PSDotMapping = 0;
        definition.PSCompareMode = 0;
        // @hack redundant: a barrier between the settings and the combiners
        _ReadWriteBarrier();
        // the texel times RECEIVER_PIXEL_SHADED
        definition.PSRGBInputs[0] =
            PS_COMBINERINPUTS(PS_REGISTER_T0 | PS_INPUTMAPPING_SIGNED_IDENTITY,
                              PS_REGISTER_C0 | PS_INPUTMAPPING_SIGNED_IDENTITY,
                              PS_REGISTER_ZERO, PS_REGISTER_ZERO);
        definition.PSAlphaInputs[0] = PS_COMBINERINPUTS(
            PS_REGISTER_T0 | PS_CHANNEL_ALPHA | PS_INPUTMAPPING_SIGNED_IDENTITY,
            PS_REGISTER_C0 | PS_CHANNEL_ALPHA | PS_INPUTMAPPING_SIGNED_IDENTITY,
            PS_REGISTER_ZERO | PS_CHANNEL_ALPHA,
            PS_REGISTER_ZERO | PS_CHANNEL_ALPHA);
        definition.PSRGBOutputs[0] = PS_COMBINEROUTPUTS(
            PS_REGISTER_R1, PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, 0);
        definition.PSAlphaOutputs[0] = PS_COMBINEROUTPUTS(
            PS_REGISTER_R1, PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, 0);
        definition.PSConstant0[0] = 0;
        definition.PSConstant1[0] = 0;
        // stage 2 uses texel alpha to choose the colour
        definition.PSRGBInputs[1] = 0;
        definition.PSAlphaInputs[1] = PS_COMBINERINPUTS(
            PS_REGISTER_T0 | PS_CHANNEL_ALPHA | PS_INPUTMAPPING_SIGNED_IDENTITY,
            PS_REGISTER_ONE | PS_CHANNEL_ALPHA,
            PS_REGISTER_ZERO | PS_CHANNEL_ALPHA,
            PS_REGISTER_ZERO | PS_CHANNEL_ALPHA);
        definition.PSRGBOutputs[1] = 0;
        definition.PSAlphaOutputs[1] = PS_COMBINEROUTPUTS(
            PS_REGISTER_R0, PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, 0);
        definition.PSConstant0[1] = 0;
        definition.PSConstant1[1] = 0;
        // the first stage's product or RECEIVER_PIXEL_LIT, by that alpha
        definition.PSRGBInputs[2] = PS_COMBINERINPUTS(
            PS_REGISTER_R1 | PS_INPUTMAPPING_SIGNED_IDENTITY, PS_REGISTER_ONE,
            PS_REGISTER_C0 | PS_INPUTMAPPING_SIGNED_IDENTITY, PS_REGISTER_ONE);
        definition.PSAlphaInputs[2] = PS_COMBINERINPUTS(
            PS_REGISTER_R1 | PS_CHANNEL_ALPHA | PS_INPUTMAPPING_SIGNED_IDENTITY,
            PS_REGISTER_ONE | PS_CHANNEL_ALPHA,
            PS_REGISTER_C0 | PS_CHANNEL_ALPHA | PS_INPUTMAPPING_SIGNED_IDENTITY,
            PS_REGISTER_ONE | PS_CHANNEL_ALPHA);
        definition.PSRGBOutputs[2] =
            PS_COMBINEROUTPUTS(PS_REGISTER_DISCARD, PS_REGISTER_DISCARD,
                               PS_REGISTER_R0, PS_COMBINEROUTPUT_AB_CD_MUX);
        definition.PSAlphaOutputs[2] =
            PS_COMBINEROUTPUTS(PS_REGISTER_DISCARD, PS_REGISTER_DISCARD,
                               PS_REGISTER_R0, PS_COMBINEROUTPUT_AB_CD_MUX);
        definition.PSConstant0[2] = 0;
        definition.PSConstant1[2] = 0;
        // add RECEIVER_PIXEL_LEVEL to the colour selected by stage 2
        definition.PSRGBInputs[3] = PS_COMBINERINPUTS(
            PS_REGISTER_R0 | PS_INPUTMAPPING_SIGNED_IDENTITY, PS_REGISTER_ONE,
            PS_REGISTER_C0 | PS_INPUTMAPPING_SIGNED_IDENTITY, PS_REGISTER_ONE);
        definition.PSAlphaInputs[3] = PS_COMBINERINPUTS(
            PS_REGISTER_R0 | PS_CHANNEL_ALPHA | PS_INPUTMAPPING_SIGNED_IDENTITY,
            PS_REGISTER_ONE | PS_CHANNEL_ALPHA,
            PS_REGISTER_C0 | PS_CHANNEL_ALPHA | PS_INPUTMAPPING_SIGNED_IDENTITY,
            PS_REGISTER_ONE | PS_CHANNEL_ALPHA);
        definition.PSRGBOutputs[3] = PS_COMBINEROUTPUTS(
            PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, PS_REGISTER_R0, 0);
        definition.PSAlphaOutputs[3] = PS_COMBINEROUTPUTS(
            PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, PS_REGISTER_R0, 0);
        definition.PSConstant0[3] = 0;
        definition.PSConstant1[3] = 0;
        definition.PSFinalCombinerInputsABCD =
            PS_COMBINERINPUTS(PS_REGISTER_ONE, PS_REGISTER_R0, PS_REGISTER_ZERO,
                              PS_REGISTER_ZERO);
        definition.PSFinalCombinerInputsEFG = PS_COMBINERINPUTS(
            PS_REGISTER_ZERO, PS_REGISTER_ZERO, PS_REGISTER_ZERO,
            PS_FINALCOMBINERSETTING_CLAMP_SUM);
        definition.PSFinalCombinerConstant0 = 0;
        definition.PSFinalCombinerConstant1 = 0;
        definition.PSC0Mapping = RECEIVER_PIXEL_C0_MAPPING;
        definition.PSC1Mapping = NO_CONSTANTS;
        definition.PSFinalCombinerConstants = NO_FINAL_CONSTANTS;
        pixel_shader_create(&definition, &shadow_pixel_shader);
    }
    shadow_reset();
}

void focus_unit_find(void)
{
    if (scene_current == SCENE_NONE) {
        focus_unit = 0;
        return;
    }
    unsigned char i;
    Unit *unit;
    for (i = 0, unit = units; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_R_RYU) {
            break;
        }
    }
    focus_unit = i == UNITS ? 0 : i;
}

void focus_shadow_begin(void)
{
    Unit *unit = &units[focus_unit];
    if (steps_left().count) {
        return;
    }
    if (!unit->shown) {
        return;
    }
    if (!unit_part_count(unit)) {
        return;
    }
    focus_shadow_off = 0;
    shadow_rule_slot_probe(unit, SHADOW_BUFFER_FOCUS);
    focus_shadow_target_begin(focus_unit);
    focus_sphere_next = focus_spheres;
}

// shadow_casters_bound for the parts' spheres
void focus_spheres_bound(float *centre, float *radius_out)
{
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
    float radius = 0.0F;
    for (unsigned int i = 0; i < FOCUS_SPHERES; i++) {
        Vector *sphere = &focus_spheres[i];
        if (focus_sphere_next == sphere) {
            break;
        }
        if (i == 0) {
            x = focus_spheres[0].x;
            y = focus_spheres[0].y;
            z = focus_spheres[0].z;
            radius = focus_spheres[0].w;
            continue;
        }
        Vector apart;
        apart.x = x - sphere->x;
        apart.y = y - sphere->y;
        apart.z = z - sphere->z;
        float distance = sqrt(vector_length_squared(&apart));
        if (radius >= distance + focus_spheres[i].w) {
            continue;
        }
        Vector move;
        move.x = sphere->x - x;
        move.y = sphere->y - y;
        move.z = sphere->z - z;
        // @bug logic: a sphere that holds the whole bound should replace it, as
        // in shadow_casters_bound
        float grown = (focus_spheres[i].w + (distance + radius)) * 0.5F;
        vector_set_length(&move, &move, grown - radius);
        x = move.x + x;
        y = move.y + y;
        z = move.z + z;
        radius = grown;
    }
    centre[0] = x;
    centre[1] = y;
    centre[2] = z;
    *radius_out = radius;
}

// shadow_casters_reach for the parts' spheres
//
// @hack spelling: reuse toward for the line direction and each centre
void focus_spheres_reach(const Vector *eye, const Vector *centre, float *reach)
{
    float most = 0.0F;
    Vector x_axis = {1.0F, 0.0F, 0.0F, 0.0F};
    Vector toward;
    vector_subtract(&toward, centre, eye);
    float tilt, turn;
    vector_turn_and_tilt(&x_axis, &toward, &tilt, &turn);
    matrix_push_base();
    matrix_translate(&centre->x);
    matrix_rotate_y_radians(turn);
    matrix_rotate_x_radians(tilt);
    matrix_invert_rigid();
    // @hack redundant: a copy of the current matrix that nothing reads
    __declspec(align(16)) Matrix inverse;
    matrix_current_get(&inverse);
    for (unsigned int i = 0; i < FOCUS_SPHERES; i++) {
        if (focus_sphere_next == &focus_spheres[i]) {
            break;
        }
        matrix_transform_point(&matrix_current, &toward.x, &focus_spheres[i].x);
        // @bug logic: x runs along a horizontal line, as in
        // shadow_casters_reach
        float distance = sqrt(toward.x * toward.x + toward.y * toward.y) +
                         focus_spheres[i].w;
        if (distance > most) {
            most = distance;
        }
    }
    matrix_stack_pop();
    *reach = most;
}

// index identifies the focus unit
void focus_shadow_target_begin(unsigned char index)
{
    Vector eye;
    Vector centre;
    // @hack redundant: a radius of 1 that nothing reads
    float radius = 1.0F;
    float reach;
    Matrix world;
    Matrix product;
    Matrix texels;
    D3DSURFACE_DESC description;
    D3DTexture_GetLevelDesc(focus_shadow_texture, 0, &description);
    D3DTexture_GetSurfaceLevel(focus_shadow_texture, 0, &buffer_depth_surface);
    D3DDevice_SetRenderTarget(focus_color_target, buffer_depth_surface);
    D3DVIEWPORT8 viewport;
    viewport.X = 0;
    viewport.Y = 0;
    viewport.Width = description.Width;
    viewport.Height = description.Height;
    viewport.MinZ = 0.0F;
    viewport.MaxZ = 1.0F;
    D3DDevice_SetViewport(&viewport);
    D3DDevice_Clear(0, 0, D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 1.0F, 0);
    if (!focus_view_kept) {
        if (scene_current == SCENE_NONE) {
            eye.x = units[index].points[0].x -
                    shadow_direction.x * SHADOW_EYE_DISTANCE;
            eye.y = units[index].points[0].y -
                    shadow_direction.y * SHADOW_EYE_DISTANCE;
            eye.z = units[index].points[0].z -
                    shadow_direction.z * SHADOW_EYE_DISTANCE;
        } else {
            eye.x = units[index].points[0].x -
                    light_view_direction.x * SHADOW_EYE_DISTANCE;
            eye.y = units[index].points[0].y -
                    light_view_direction.y * SHADOW_EYE_DISTANCE;
            eye.z = units[index].points[0].z -
                    light_view_direction.z * SHADOW_EYE_DISTANCE;
        }
        focus_spheres_bound(&centre.x, &radius);
        focus_spheres_reach(&eye, &centre, &reach);
        centre.w = 1.0F;
        focus_light_direction.x = eye.x - centre.x;
        focus_light_direction.y = eye.y - centre.y;
        focus_light_direction.z = eye.z - centre.z;
        matrix_look_at(&focus_look, &eye, &centre,
                       DEGREES_RADIANS(focus_view_roll));
        focus_view.view = focus_look;
        float distance = vector_distance(&eye, &centre);
        float near_plane = distance - radius;
        float far_plane = near_plane + FOCUS_VIEW_DEPTH;
        float angle = asin(reach / distance) * 2.0F;
        float scale = 1.0F / tan(angle * 0.5F);
        float depth = far_plane / (far_plane - near_plane);
        focus_projection.m[0] = scale;
        focus_projection.m[1] = 0.0F;
        focus_projection.m[2] = 0.0F;
        focus_projection.m[3] = 0.0F;
        focus_projection.m[4] = 0.0F;
        focus_projection.m[5] = scale;
        focus_projection.m[6] = 0.0F;
        focus_projection.m[7] = 0.0F;
        focus_projection.m[8] = 0.0F;
        focus_projection.m[9] = 0.0F;
        focus_projection.m[10] = depth;
        focus_projection.m[11] = 1.0F;
        focus_projection.m[12] = 0.0F;
        focus_projection.m[13] = 0.0F;
        focus_projection.m[14] = -depth * near_plane;
        focus_projection.m[15] = 0.0F;
        focus_view.projection = focus_projection;
        focus_view.view_near = near_plane;
        focus_view.view_far = far_plane;
        focus_view.fov = angle;
    }
    world = *state_cache.transforms[D3DTS_WORLD];
    D3DXMatrixMultiply(&product, &world, &camera_matrices.view);
    D3DXMatrixMultiply(&focus_to_screen_transposed, &product,
                       &camera_matrices.projection);
    D3DXMatrixTranspose(&focus_to_screen_transposed,
                        &focus_to_screen_transposed);
    // @hack redundant: the level described again
    D3DTexture_GetLevelDesc(focus_shadow_texture, 0, &description);
    // @hack redundant: focus_look copied in through a cast and multiplied in
    // place, as in caster_view_set
    *(Matrix *)&focus_texture_matrix = focus_look;
    D3DXMatrixMultiply(&focus_texture_matrix, &focus_texture_matrix,
                       &focus_projection);
    matrix_identity(&texels);
    float half_width = (float)description.Width * 0.5F;
    texels.m[0] = half_width;
    float half_height = (float)description.Height * 0.5F;
    texels.m[5] = -half_height;
    texels.m[10] = BUFFER_DEPTH_FAR;
    texels.m[12] = half_width + 0.5F;
    texels.m[13] = half_height + 0.5F;
    D3DXMatrixMultiply(&focus_texture_matrix, &focus_texture_matrix, &texels);
    D3DXMatrixMultiply(&focus_texture_transposed, &world,
                       &focus_texture_matrix);
    D3DXMatrixTranspose(&focus_texture_transposed, &focus_texture_transposed);
    view_set_cached(&focus_look);
    projection_set_cached(&focus_projection);
    render_state_set_cached_inline(D3DRS_COLORWRITEENABLE, 0);
    texture_stage_state_set_cached_inline(0, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(0, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(0, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    render_state_set_cached_inline(D3DRS_SOLIDOFFSETENABLE, 1);
    float offset = 0.0F;
    float slope = 1.0F;
    render_state_set_cached_inline(D3DRS_POLYGONOFFSETZOFFSET,
                                   *(unsigned int *)&offset);
    render_state_set_cached_inline(D3DRS_POLYGONOFFSETZSLOPESCALE,
                                   *(unsigned int *)&slope);
    unread_8cde14 = 0;
    receiver_index_count = 0;
    focus_strip_count = 0;
}

void focus_shadow_end(void)
{
    Unit *unit = &units[focus_unit];
    if (steps_left().count) {
        return;
    }
    if (!unit_part_count(unit)) {
        return;
    }
    if (!unit->shown) {
        return;
    }
    if (focus_shadow_off) {
        return;
    }
    D3DDevice_SetRenderTarget(saved_render_target, saved_depth_buffer);
    render_state_set_cached_inline(D3DRS_COLORWRITEENABLE,
                                   D3DCOLORWRITEENABLE_ALL);
    render_state_set_cached_inline(D3DRS_SOLIDOFFSETENABLE, 0);
    transform_set_cached(D3DTS_VIEW, &camera_matrices.view);
    transform_set_cached(D3DTS_PROJECTION, &camera_matrices.projection);
    D3DResource_Release(buffer_depth_surface);
    focus_view_kept = 0;
}

// tailon_a_masa_shadow_list starts casting the katana's shadow at the same
// point that the focus shadow drops it
#define KATANA_HIDDEN_AFTER 0x618
// keep only two consecutive CHAR_R_RYU meshes in the focus shadow
#define RYU_TWO_MESH_AFTER 0x7b7
#define RYU_TWO_MESH_FIRST 0x2b

void focus_shadow_part_draw(Unit *unit, ModelNode *node)
{
    Mesh *mesh = model_mesh(unit->model, node->mesh_index);
    if (!focus_sphere_next || !mesh) {
        return;
    }
    if (steps_left().count) {
        return;
    }
    // @bug logic: the focus unit's shown isn't tested. while it is hidden,
    // focus_shadow_begin begins nothing, and a unit that hangs from it draws
    // into the device's own render target
    if (unit != &units[focus_unit] && unit->carrier != focus_unit) {
        return;
    }
    if (scene_current == SCENE_MASA_SHADOW) {
        if (scene_clock > KATANA_HIDDEN_AFTER && unit->family == UNIT_ITEM &&
            unit->kind == ITEM_KATANA) {
            return;
        }
    } else if (scene_current == PLAYER_SET_0_SCENE) {
        if (scene_clock > RYU_TWO_MESH_AFTER &&
            unit->family == UNIT_CHARACTER && unit->kind == CHAR_R_RYU &&
            node->mesh_index != RYU_TWO_MESH_FIRST &&
            node->mesh_index != RYU_TWO_MESH_FIRST + 1) {
            return;
        }
    }
    if (!unit->shown || !unit->casts_shadow || focus_shadow_off) {
        return;
    }
    vector_copy(focus_sphere_next, &mesh->sphere);
    Vector *sphere = focus_sphere_next;
    float radius = sphere->w;
    // @hack redundant: a w of 1, which the transform writes over unread
    sphere->w = 1.0F;
    // @bug memory: node->matrix is read here, before it is tested for null
    point_transform(&sphere->x, &sphere->x, node->matrix);
    sphere->w = radius;
    if (sphere != &focus_spheres[FOCUS_SPHERES - 1]) {
        focus_sphere_next = sphere + 1;
    }
    if (!node->matrix) {
        return;
    }
    world_set_cached(node->matrix);
    MeshPart *part = mesh->parts;
    for (unsigned int i = 0; i < mesh->part_count; i++) {
        Material *material = part->material;
        VertexRun *run = material->run;
        vertex_shader_set_cached(run->vertex_shader);
        D3DDevice_SetStreamSource(0, run->vertices, run->stride);
        material_strip_draw(material);
        part++;
    }
    focus_strip_count += mesh->part_count;
}

#define LOAD_LEVEL_LEAST (-5)
#define LOAD_LEVEL_MOST 10
// the load level moves in frames with this bit of frame_count set
#define LOAD_FRAME_BIT 2
// number of load levels required to raise the fade floor from 0 to 1
#define FADE_FLOOR_LEVELS 5.0F
// player_volume_darkness_scale follows the level only above this
#define DARKNESS_LEAST_LEVEL 2
// player_volume_darkness_scale at LOAD_LEVEL_MOST
#define DARKNESS_SCALE_MOST 0.8F
// frame load thresholds in percent for raising and lowering the load level
#define LOAD_UP 94.0F
#define LOAD_DOWN 90.0F
#define LOAD_DOWN_NEGATIVE 97.0F

void shadow_step(void)
{
    stencil_states_replace();
    unread_c08b38 = 0;
    shadow_volume_passes_queue();
    focus_unit_find();
    {
        DrawItem item;
        item.argument = 0;
        item.function = DRAW_CALLBACK(shadow_programs_load);
        item.key.order = SHADOW_RECEIVER_ORDER;
        draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_MIDDLE);
    }
    if (shadow_direction_blending) {
        shadow_direction_blend_step();
    }
    shadow_direction_follow();
    if (!world_paused && (system_state.frame_count & LOAD_FRAME_BIT)) {
        if (frame_load() > LOAD_UP && shadow_load_level < LOAD_LEVEL_MOST) {
            if (shadow_load_asked_up) {
                shadow_load_level++;
            } else {
                shadow_load_asked_up = 1;
            }
        }
        // @hack spelling: repeat the request to step down for each sign of the
        // level. one test can cover both if the sign chooses the limit
        if (shadow_load_level < 0) {
            if (frame_load() < LOAD_DOWN_NEGATIVE &&
                shadow_load_level > LOAD_LEVEL_LEAST) {
                if (shadow_load_asked_up == 0) {
                    shadow_load_level--;
                } else {
                    shadow_load_asked_up = 0;
                }
            }
        } else if (frame_load() < LOAD_DOWN &&
                   shadow_load_level > LOAD_LEVEL_LEAST) {
            if (shadow_load_asked_up == 0) {
                shadow_load_level--;
            } else {
                shadow_load_asked_up = 0;
            }
        }
    }
    if (shadow_load_force) {
        shadow_load_level = LOAD_LEVEL_MOST;
        shadow_load_force = 0;
    }
    if (scene_current != SCENE_NONE) {
        shadow_load_level = LOAD_LEVEL_LEAST;
    }
    if (shadow_load_level < 0) {
        shadow_fade_floor = ((float)shadow_load_level + FADE_FLOOR_LEVELS) *
                            (1.0F / FADE_FLOOR_LEVELS);
    }
    if (shadow_load_level > DARKNESS_LEAST_LEVEL) {
        player_volume_darkness_scale =
            DARKNESS_SCALE_MOST *
            ((float)shadow_load_level * (1.0F / LOAD_LEVEL_MOST));
    }
    if (shadow_fade_on) {
        shadow_fade_step();
    } else {
        shadow_fade_level = shadow_fade_floor;
    }
    if (shadow_load_level > 0) {
        player_shadow_volumes_on = 1;
    }
}

int shadow_view_has_sphere(const Matrix *matrix, ShadowView *view,
                           const Vector *sphere)
{
    __declspec(align(16)) Matrix to_view;
    Vector centre;
    Vector low;
    Vector high;
    matrix_product(&to_view, matrix, &view->view);
    point_transform_inline(&centre.x, &sphere->x, &to_view);
    float depth = centre.z;
    if (depth + sphere->w < view->view_near) {
        return 0;
    }
    if (depth - sphere->w > view->view_far) {
        return 0;
    }
    float half_angle = view->fov * 0.5F;
    // the sphere's point furthest inside a side plane is half_side across from
    // its centre, and deeper by ahead
    float ahead = sin(half_angle) * sphere->w;
    float half_side = cos(half_angle) * sphere->w;
    if (ahead + depth < 0.0F) {
        float radius_squared = sphere->w * sphere->w;
        float depth_squared = depth * depth;
        if (centre.x * centre.x + depth_squared > radius_squared) {
            return 0;
        }
        if (centre.y * centre.y + depth_squared > radius_squared) {
            return 0;
        }
        return 1;
    }
    centre.z = ahead + depth;
    vector_copy(&low, &centre);
    vector_copy(&high, &centre);
    low.x -= half_side;
    low.y -= half_side;
    high.x += half_side;
    high.y += half_side;
    point_transform(&low.x, &low.x, &view->projection);
    point_transform(&high.x, &high.x, &view->projection);
    float inverse = 1.0F / low.w;
    high.x *= inverse;
    low.x *= inverse;
    low.y *= inverse;
    high.y *= inverse;
    if (high.x < -1.0F || low.x > 1.0F || high.y < -1.0F || low.y > 1.0F) {
        return 0;
    }
    return 1;
}
