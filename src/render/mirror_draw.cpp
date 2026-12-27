#include <d3d8.h>
#include "camera/view.h"
#include "effect/effect.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/mirror.h"
#include "render/state_cache.h"

// D3DFVF_XYZ | D3DFVF_DIFFUSE
struct MirrorVertex {
    float x;
    float y;
    float z;
    D3DCOLOR color;
};

void camera_reflect(const Vector *normal, const float *point);
void mirror_plane_stencil_draw(void *argument);
void mirror_stencil_states_set(void);
void mirror_stencil_states_restore(void);

static inline void surface_add_ref(D3DSurface *surface)
{
    if ((surface->Common & D3DCOMMON_REFCOUNT_MASK) == 0 &&
        (surface->Common & D3DCOMMON_TYPE_MASK) == D3DCOMMON_TYPE_SURFACE &&
        surface->Parent) {
        D3DResource_AddRef(surface->Parent);
    }
    surface->Common++;
}

static __forceinline bool depth_buffer_get_into(D3DSurface **out)
{
    *out = D3DDevice_GetDepthStencilSurface();
    return *out != 0;
}

// local quad on the y = 0 plane
MirrorVertex mirror_plane_quad[4] = {
#include "render/mirror_draw/mirror_plane_quad.inc"
};

// save the camera in mirror and reflect it until mirror_camera_end
void mirror_camera_begin(Mirror *mirror)
{
    __declspec(align(16)) Matrix saved;
    Vector plane[2];
    matrix_copy_inline(&saved, &matrix_current);
    matrix_copy_inline(&matrix_current,
                       &map_frames[map_frame_current].to_world);
    point_transform_inline(&plane[1].x, &mirror->point.x, &matrix_current);
    matrix_transform_direction(&matrix_current, &plane[0].x, &mirror->normal.x);
    mirror->position = camera.position;
    mirror->target = camera.target;
    mirror->roll = camera.roll;
    matrix_copy(&mirror->view, &camera_matrices.view);
    matrix_copy(&mirror->projection, &camera_matrices.projection);
    camera_reflect(&plane[0], &plane[1].x);
    matrix_copy(&mirror->mirrored_view, &camera_matrices.view);
    matrix_copy(&mirror->mirrored_projection, &camera_matrices.projection);
    view_set_cached(&mirror->mirrored_view);
    projection_set_cached(&mirror->mirrored_projection);
    // @hack redundant: keep the direct transform calls alongside the cached
    // ones. state_cache_read clears transform pointers each frame
    D3DDevice_SetTransform(D3DTS_VIEW,
                           (const D3DMATRIX *)&mirror->mirrored_view);
    D3DDevice_SetTransform(D3DTS_PROJECTION,
                           (const D3DMATRIX *)&mirror->mirrored_projection);
    matrix_copy_inline(&matrix_current, &saved);
}

void mirror_camera_end(Mirror *mirror)
{
    matrix_copy(&camera_matrices.view, &mirror->view);
    matrix_copy(&camera_matrices.projection, &mirror->projection);
    camera.position = mirror->position;
    camera.target = mirror->target;
    camera.roll = mirror->roll;
    view_set_cached(&camera_matrices.view);
    projection_set_cached(&camera_matrices.projection);
    D3DDevice_SetTransform(D3DTS_VIEW,
                           (const D3DMATRIX *)&camera_matrices.view);
    D3DDevice_SetTransform(D3DTS_PROJECTION,
                           (const D3DMATRIX *)&camera_matrices.projection);
}

void camera_mirrored_matrices(Matrix *view, Matrix *projection,
                              const Vector *normal, const float *point)
{
    __declspec(align(16)) Matrix saved_view;
    matrix_copy_inline(&saved_view, &camera_matrices.view);
    __declspec(align(16)) Matrix saved_projection;
    matrix_copy_inline(&saved_projection, &camera_matrices.projection);
    Vector position;
    vector_copy3(&position, &camera.position);
    Vector target;
    vector_copy3(&target, &camera.target);
    float roll = camera.roll;
    camera_reflect(normal, point);
    matrix_copy(view, &camera_matrices.view);
    matrix_copy(projection, &camera_matrices.projection);
    matrix_copy_inline(&camera_matrices.view, &saved_view);
    matrix_copy_inline(&camera_matrices.projection, &saved_projection);
    vector_copy3(&camera.position, &position);
    vector_copy3(&camera.target, &target);
    camera.roll = roll;
}

// reflect the camera in the plane through point, and make its view again. the
// projection's sideways shift with depth, _31, is reflected with it
void camera_reflect(const Vector *normal, const float *point)
{
    Vector offset;
    offset.x = camera.position.x - point[0];
    offset.y = camera.position.y - point[1];
    offset.z = camera.position.z - point[2];
    vector_scale(&offset, normal, vector_dot_inline(normal, &offset) * -2.0F);
    camera.position.x += offset.x;
    camera.position.y += offset.y;
    camera.position.z += offset.z;
    offset.x = camera.target.x - point[0];
    offset.y = camera.target.y - point[1];
    offset.z = camera.target.z - point[2];
    vector_scale(&offset, normal, vector_dot_inline(normal, &offset) * -2.0F);
    camera.target.x += offset.x;
    camera.target.y += offset.y;
    camera.target.z += offset.z;
    // this roll reflects the camera's up axis in a level plane
    camera.roll = HALF_TURN_RADIANS - camera.roll;
    matrix_look_at(&camera_matrices.view, &camera.position, &camera.target,
                   camera.roll);
    camera_matrices.projection._31 *= -1.0F;
}

void mirror_draw_begin(Mirror *mirror)
{
    if (!mirror) {
        return;
    }
    MirrorTarget *target = mirror->mirror_target;
    // @bug logic: without a target the remaining passes draw unreflected
    // stand-ins and stencil marks into the main frame
    if (!target) {
        return;
    }
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_TRUE);
    D3DSurface *back_buffer = D3D__pDevice->buffers[0];
    surface_add_ref(back_buffer);
    target->saved_target = back_buffer;
    depth_buffer_get_into(&target->saved_depth);
    D3DDevice_SetRenderTarget(target->color_surface, target->depth_surface);
    // @hack type: store the colour in a Vector instead of a FloatColor
    Vector color;
    color.z = (float)(clear_color & 0xff);
    color.y = (float)((clear_color >> 8) & 0xff);
    color.x = (float)((clear_color >> 16) & 0xff);
    color.w = (float)(clear_color >> 24);
    color.x *= mirror->clear_scale.x;
    color.y *= mirror->clear_scale.y;
    color.z *= mirror->clear_scale.z;
    color.w *= mirror->clear_scale.w;
    D3DDevice_Clear(0, 0, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL,
                    color_pack(&color.x), 1.0F, 0);
    render_state_set_cached_inline(D3DRS_COLORWRITEENABLE,
                                   D3DCOLORWRITEENABLE_ALL);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    mirror_camera_begin(mirror);
}

void mirror_draw_end(Mirror *mirror)
{
    if (!mirror) {
        return;
    }
    MirrorTarget *target = mirror->mirror_target;
    if (!target) {
        return;
    }
    D3DDevice_SetRenderTarget(target->saved_target, target->saved_depth);
    if (target->saved_target) {
        D3DResource_Release(target->saved_target);
        target->saved_target = 0;
    }
    if (target->saved_depth) {
        D3DResource_Release(target->saved_depth);
        target->saved_depth = 0;
    }
    mirror_camera_end(mirror);
}

void mirror_scene_draw(Mirror *mirror)
{
    matrix_push_base_inline();
    draw_queue_run(DRAW_GROUP_MIRROR);
    draw_queue_run(DRAW_GROUP_MIRROR_LATE);
    mirror_plane_stencil_draw(mirror);
    mirror_stencil_states_set();
    draw_queue_run(DRAW_GROUP_MIRROR_STENCILED);
    mirror_stencil_states_restore();
    effects_ufo_immediate_draw();
    matrix_pop(1);
}

// upright planes use world y for the quad's up vector. normals with a larger
// absolute y component use world x instead
#define PLANE_UPRIGHT_Y 0.1F

// mark obscured pixels with 0xff and visible pixels with zero
#define PLANE_BEHIND_STENCIL 0xff

// @hack type: accept the mirror as a void pointer
void mirror_plane_stencil_draw(void *argument)
{
    Mirror *mirror = (Mirror *)argument;
    __declspec(align(16)) Matrix saved;
    matrix_copy_inline(&saved, &matrix_current);
    matrix_copy_inline(&matrix_current,
                       &map_frames[map_frame_current].to_world);
    Vector point;
    matrix_transform_point(&matrix_current, &point.x, &mirror->point.x);
    Vector normal;
    matrix_transform_direction(&matrix_current, &normal.x, &mirror->normal.x);
    matrix_copy_inline(&matrix_current, &matrix_base);
    Vector up;
    float level = ABS(normal.y);
    up.z = 0.0F;
    if (level < PLANE_UPRIGHT_Y) {
        up.x = 0.0F;
        up.y = 1.0F;
    } else {
        up.x = 1.0F;
        up.y = 0.0F;
    }
    Vector right;
    vector_cross_inline(&right, &normal, &up);
    vector_cross_inline(&up, &right, &normal);
    vector_normalize(&right, &right);
    vector_normalize(&up, &up);
    // @bug logic: writing the axes as columns instead of rows turns a z-facing
    // plane's quad toward x. only the unused DRAW_GROUP_MIRROR_STENCILED reads
    // these marks
    matrix_current.m[0] = up.x;
    matrix_current.m[4] = up.y;
    matrix_current.m[8] = up.z;
    matrix_current.m[12] = mirror->distance * normal.x + point.x;
    matrix_current.m[1] = normal.x;
    matrix_current.m[5] = normal.y;
    matrix_current.m[9] = normal.z;
    matrix_current.m[13] = mirror->distance * normal.y + point.y;
    matrix_current.m[2] = right.x;
    matrix_current.m[6] = right.y;
    matrix_current.m[10] = right.z;
    matrix_current.m[14] = mirror->distance * normal.z + point.z;
    matrix_current.m[3] = 0.0F;
    matrix_current.m[7] = 0.0F;
    matrix_current.m[11] = 0.0F;
    matrix_current.m[15] = 1.0F;
    transform_set_cached(D3DTS_WORLD, &matrix_current);
    vertex_shader_set_cached_inline(D3DFVF_XYZ | D3DFVF_DIFFUSE);
    render_state_set_cached_inline(D3DRS_COLORWRITEENABLE, 0);
    render_state_set_cached_inline(D3DRS_LIGHTING, 0);
    render_state_set_cached_inline(D3DRS_FOGENABLE, 0);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached_inline(D3DRS_ALPHAREF, 1);
    render_state_set_cached_inline(D3DRS_ALPHAFUNC, D3DCMP_ALWAYS);
    render_state_set_cached_inline(D3DRS_CULLMODE, D3DCULL_NONE);
    render_state_set_cached_inline(D3DRS_VERTEXBLEND, D3DVBF_DISABLE);
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 1);
    render_state_set_cached(D3DRS_STENCILREF, PLANE_BEHIND_STENCIL);
    render_state_set_cached(D3DRS_STENCILFUNC, D3DCMP_ALWAYS);
    render_state_set_cached(D3DRS_STENCILZFAIL, D3DSTENCILOP_REPLACE);
    render_state_set_cached(D3DRS_STENCILPASS, D3DSTENCILOP_ZERO);
    render_state_set_cached_inline(D3DRS_STENCILFAIL, D3DSTENCILOP_ZERO);
    render_state_set_cached(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached(D3DRS_ZWRITEENABLE, 0);
    render_state_set_cached(D3DRS_FILLMODE, D3DFILL_SOLID);
    render_state_set_cached_inline(D3DRS_EDGEANTIALIAS, 0);
    texture_set_cached(0, 0);
    texture_stage_state_set_cached(0, D3DTSS_COLOROP, D3DTOP_DISABLE);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    D3DDevice_DrawVerticesUP(D3DPT_TRIANGLESTRIP, 4, mirror_plane_quad,
                             sizeof(MirrorVertex));
    matrix_copy_inline(&matrix_current, &saved);
}

// restrict drawing to visible pixels of the plane
void mirror_stencil_states_set(void)
{
    render_state_set_cached_inline(D3DRS_ZBIAS, 1);
    render_state_set_cached_inline(D3DRS_COLORWRITEENABLE,
                                   D3DCOLORWRITEENABLE_ALL);
    render_state_set_cached_inline(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 1);
    render_state_set_cached_inline(D3DRS_STENCILREF, 0);
    render_state_set_cached_inline(D3DRS_STENCILFUNC, D3DCMP_EQUAL);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 1);
    render_state_set_cached_inline(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP);
    render_state_set_cached_inline(D3DRS_STENCILPASS, D3DSTENCILOP_KEEP);
    render_state_set_cached_inline(D3DRS_STENCILFAIL, D3DSTENCILOP_KEEP);
}

// restore defaults regardless of the previous state
void mirror_stencil_states_restore(void)
{
    render_state_set_cached_inline(D3DRS_COLORWRITEENABLE,
                                   D3DCOLORWRITEENABLE_ALL);
    render_state_set_cached_inline(D3DRS_ZBIAS, 0);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    render_state_set_cached_inline(D3DRS_STENCILFUNC, D3DCMP_ALWAYS);
    render_state_set_cached_inline(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP);
    render_state_set_cached_inline(D3DRS_STENCILPASS, D3DSTENCILOP_KEEP);
    render_state_set_cached_inline(D3DRS_STENCILFAIL, D3DSTENCILOP_KEEP);
}
