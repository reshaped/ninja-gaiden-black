#include <d3d8.h>
#include <d3d8types.h>
#include <math.h>
#include <xbox.h>
#include "d3d8/resource.h"
#include "math/float.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/point_sprite.h"
#include "render/quad.h"
#include "render/shader.h"
#include "render/state_cache.h"
#include "render/vertex.h"
#include "screen/buffer.h"
#include "screen/screen.h"
#include "ui/draw_list.h"
#include "render/primitives/values.inc"

#define TWO_STAGE_QUAD_VERTEX_FORMAT                                           \
    (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX2)

struct TwoStageQuadVertex {
    ScreenPosition position;
    D3DCOLOR color;
    float u;
    float v;
    float u1;
    float v1;
};

// what quad_draw_screen_textured draws. nothing sets it
D3DTexture *quad_screen_texture;

unsigned int quad_screen_mag_filter = QUAD_SCREEN_MAG_FILTER_INITIAL;

unsigned int quad_screen_min_filter = QUAD_SCREEN_MIN_FILTER_INITIAL;

int unread_45a824[2] = {
#include "render/primitives/unread_45a824.inc"
};

// the corners of the space a projection maps the view into: x and y at -1 and
// 1, z at 0 and 1. nothing reads them
float unread_clip_corners[8][4] = {
#include "render/primitives/unread_clip_corners.inc"
};

PointBufferAddress point_buffer_address;

unsigned int point_buffer_index;

D3DResource *point_buffer;

D3DResource *point_buffers[POINT_BUFFERS];

int unread_c06140;

void quad_draw_distorted(const QuadDraw *draw);
void quad_draw_screen_textured(const QuadDraw *draw);

static inline D3DResource *vertex_buffer_create_common_first(unsigned int size)
{
#ifdef NGB_ARM64
    return D3DDevice_CreateVertexBuffer2(size);
#else
    D3DResource *buffer = (D3DResource *)XMemAllocDefault(
        sizeof(D3DResource), D3D_ALLOC(0, 1, 4, XALLOC_MEMPROTECT_READWRITE));
    if (!buffer) {
        return 0;
    }
    void *data = XMemAllocDefault(
        size, D3D_ALLOC(1, 0, 2, XALLOC_MEMPROTECT_WRITECOMBINE));
    if (!data) {
        XMemFreeDefault(buffer,
                        D3D_ALLOC(0, 0, 4, XALLOC_MEMPROTECT_READWRITE));
        return 0;
    }
    buffer->Common = D3DCOMMON_D3DCREATED | D3DCOMMON_TYPE_VERTEXBUFFER | 1;
    buffer->Data = (unsigned int)data & PHYSICAL_MASK;
    return buffer;
#endif
}

void point_buffers_create(void)
{
    render_state_set_cached_inline(D3DRS_FOGENABLE, 0);
    render_state_set_cached_inline(D3DRS_CULLMODE, D3DCULL_NONE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    for (unsigned int i = 0; i < POINT_BUFFERS; i++) {
        point_buffers[i] = vertex_buffer_create_common_first(POINT_BUFFER_SIZE);
    }
    point_buffer_index = 0;
    point_buffer = point_buffers[0];
}

void quad_states_begin(void)
{
    if (steps_left().count) {
        return;
    }
    vertex_shader_set_cached_inline(D3DFVF_XYZRHW | D3DFVF_DIFFUSE |
                                    D3DFVF_TEX1);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    pixel_shader_set_cached(0);
    render_state_set_cached_inline(D3DRS_ALPHATESTENABLE, 0);
    render_state_set_cached_inline(D3DRS_ALPHAREF, 1);
    render_state_set_cached_inline(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    render_state_set_cached_inline(D3DRS_STENCILREF, 0);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 0);
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_FALSE);
    render_state_set_cached_inline(D3DRS_FOGENABLE, 0);
    render_state_set_cached_inline(D3DRS_LIGHTING, 0);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    render_state_set_cached_inline(D3DRS_CULLMODE, D3DCULL_NONE);
    render_state_set_cached(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, OPAQUE_WHITE);
    texture_set_cached(1, 0);
    texture_stage_state_set_cached(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    render_state_set_cached(D3DRS_POINTSPRITEENABLE, 0);
}

void quad_states_end(void)
{
    if (steps_left().count) {
        return;
    }
    render_state_set_cached_inline(D3DRS_FOGENABLE, 0);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 1);
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_TRUE);
    D3DDevice_SetPalette(0, 0);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    render_state_set_cached_inline(D3DRS_LINEWIDTH, float_bits(1.0F));
}

void quad_draw(QuadDraw *draw)
{
    if (steps_left().count) {
        return;
    }
    render_state_set_cached_inline(D3DRS_POINTSPRITEENABLE, 0);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    switch (draw->header->blend) {
    case QUAD_BLEND_NONE:
        render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 0);
        break;
    case QUAD_BLEND_ALPHA:
    case QUAD_BLEND_SCREEN_TEXTURED:
    case QUAD_BLEND_DISTORTED:
        render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
        render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        break;
    case QUAD_BLEND_INVERT:
        render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
        render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_INVDESTCOLOR);
        render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        break;
    case QUAD_BLEND_ADD:
        render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
        render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_ONE);
        render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_ONE);
        // @hack redundant: both cases repeat the stage 0 colour operation set
        // above
        texture_stage_state_set_cached_inline(0, D3DTSS_COLOROP,
                                              D3DTOP_MODULATE);
        break;
    case QUAD_BLEND_CONSTANT_ALPHA:
        // @bug logic: this case inherits D3DRS_ALPHABLENDENABLE. after
        // point_sprites_end the quad draws without blending
        render_state_set_cached_inline(D3DRS_BLENDCOLOR,
                                       draw->vertices[1].color);
        quad_color_set(draw->vertices, draw->vertices[0].color);
        render_state_set_cached(D3DRS_SRCBLEND, D3DBLEND_CONSTANTALPHA);
        render_state_set_cached(D3DRS_DESTBLEND, D3DBLEND_INVCONSTANTALPHA);
        break;
    case QUAD_BLEND_ADD_ALPHA:
        render_state_set_cached(D3DRS_ALPHABLENDENABLE, 1);
        render_state_set_cached(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        render_state_set_cached(D3DRS_DESTBLEND, D3DBLEND_ONE);
        texture_stage_state_set_cached(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        break;
    default:
        render_state_set_cached(D3DRS_ALPHABLENDENABLE, 1);
        render_state_set_cached(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        render_state_set_cached(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        break;
    }
    switch (draw->header->blend) {
    case QUAD_BLEND_SCREEN_TEXTURED:
        quad_draw_screen_textured(draw);
        return;
    case QUAD_BLEND_DISTORTED:
        quad_draw_distorted(draw);
        return;
    }
    D3DResource *palette = draw->header->palette;
    if (palette &&
        (palette->Common & D3DCOMMON_TYPE_MASK) == D3DCOMMON_TYPE_PALETTE) {
        D3DDevice_SetPalette(0, palette);
    }
    D3DTexture *texture = draw->header->texture;
    if (texture) {
        texture_set_cached(0, texture);
    } else {
        texture_set_cached(0, 0);
    }
    D3DDevice_DrawVerticesUP(D3DPT_TRIANGLESTRIP, 4, draw->vertices,
                             sizeof(QuadVertex));
}

// distort screen buffer 1 with the quad texture. alpha uses constant 0 and
// stage 2 left over from the preceding draw
void quad_draw_distorted(const QuadDraw *draw)
{
    unsigned int width = present_parameters.BackBufferWidth;
    unsigned int height = present_parameters.BackBufferHeight;
    ScreenBuffer *buffer = &screen_buffers[1];
    D3DTexture *screen = buffer->texture;
    // @hack redundant: the texture description is never read
    D3DSURFACE_DESC description;
    D3DTexture_GetLevelDesc(buffer->texture, 0, &description);
    const QuadVertex *quad = draw->vertices;
    TwoStageQuadVertex corners[4];
    for (int i = 0; i < 4; i++) {
        corners[i].position = ScreenPosition(quad[i].x - 0.5F, quad[i].y - 0.5F,
                                             quad[i].z, quad[i].w);
        corners[i].color = quad[i].color;
        corners[i].u = quad[i].u;
        corners[i].v = quad[i].v;
        corners[i].u1 = (quad[i].x / (float)width);
        corners[i].v1 = (quad[i].y / (float)height);
    }
    texture_stage_state_set_cached_inline(0, D3DTSS_MINFILTER, D3DTEXF_POINT);
    texture_stage_state_set_cached_inline(0, D3DTSS_MAGFILTER, D3DTEXF_POINT);
    texture_stage_state_set_cached_inline(1, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(1, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(1, D3DTSS_ADDRESSU,
                                          D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(1, D3DTSS_ADDRESSV,
                                          D3DTADDRESS_CLAMP);
    for (int stage = 0; stage < 2; stage++) {
        texture_stage_state_set_cached_inline(
            stage, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
        texture_stage_state_set_cached_inline(stage, D3DTSS_TEXCOORDINDEX,
                                              stage);
    }
    texture_set_cached(0, draw->header->texture);
    texture_set_cached(1, screen);
    pixel_shader_set_cached(shader_block.distortion_shaders[0]);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    render_state_set_cached_inline(D3DRS_ALPHATESTENABLE, 1);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached_inline(1, D3DTSS_ALPHAARG1, D3DTA_CURRENT);
    blend_mode_set(BLEND_MODE_ALPHA);
    texture_stage_state_set_cached_inline(1, D3DTSS_BUMPENVMAT00,
                                          float_bits(0.2F));
    texture_stage_state_set_cached_inline(1, D3DTSS_BUMPENVMAT01,
                                          float_bits(0.0F));
    texture_stage_state_set_cached_inline(1, D3DTSS_BUMPENVMAT10,
                                          float_bits(0.0F));
    texture_stage_state_set_cached_inline(1, D3DTSS_BUMPENVMAT11,
                                          float_bits(0.2F));
    vertex_shader_set_cached_inline(TWO_STAGE_QUAD_VERTEX_FORMAT);
    D3DDevice_DrawVerticesUP(D3DPT_QUADSTRIP, 4, corners,
                             sizeof(TwoStageQuadVertex));
    pixel_shader_set_cached(0);
}

// draw the part of quad_screen_texture that lies over the quad, times the
// quad's own texture. nothing sets quad_screen_texture, so it draws nothing
void quad_draw_screen_textured(const QuadDraw *draw)
{
    unsigned int width = present_parameters.BackBufferWidth;
    unsigned int height = present_parameters.BackBufferHeight;
    D3DTexture *texture = quad_screen_texture;
    if (!texture) {
        return;
    }
    D3DSURFACE_DESC description;
    D3DTexture_GetLevelDesc(texture, 0, &description);
    const QuadVertex *quad = draw->vertices;
    TwoStageQuadVertex corners[4];
    for (int i = 0; i < 4; i++) {
        corners[i].position = ScreenPosition(quad[i].x - 0.5F, quad[i].y - 0.5F,
                                             quad[i].z, quad[i].w);
        corners[i].color = quad[i].color;
        corners[i].u = (quad[i].x / (float)width) * (float)description.Width;
        corners[i].v = (quad[i].y / (float)height) * (float)description.Height;
        corners[i].u1 = quad[i].u;
        corners[i].v1 = quad[i].v;
    }
    for (int stage = 0; stage < 2; stage++) {
        texture_stage_state_set_cached_inline(
            stage, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
        texture_stage_state_set_cached_inline(stage, D3DTSS_TEXCOORDINDEX,
                                              stage);
    }
    texture_set_cached(0, texture);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU,
                                          D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV,
                                          D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(0, D3DTSS_MINFILTER,
                                          quad_screen_min_filter);
    texture_stage_state_set_cached_inline(0, D3DTSS_MAGFILTER,
                                          quad_screen_mag_filter);
    texture_set_cached(1, draw->header->texture);
    texture_stage_state_set_cached_inline(1, D3DTSS_COLOROP, D3DTOP_MODULATE);
    texture_stage_state_set_cached_inline(1, D3DTSS_COLORARG1, D3DTA_CURRENT);
    texture_stage_state_set_cached_inline(1, D3DTSS_COLORARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(1, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    texture_stage_state_set_cached_inline(1, D3DTSS_ALPHAARG1, D3DTA_CURRENT);
    texture_stage_state_set_cached_inline(1, D3DTSS_ALPHAARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(1, D3DTSS_ADDRESSU,
                                          D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(1, D3DTSS_ADDRESSV,
                                          D3DTADDRESS_CLAMP);
    vertex_shader_set_cached_inline(TWO_STAGE_QUAD_VERTEX_FORMAT);
    D3DDevice_DrawVerticesUP(D3DPT_QUADSTRIP, 4, corners,
                             sizeof(TwoStageQuadVertex));
    texture_set_cached(0, 0);
    texture_set_cached(1, 0);
    vertex_shader_set_cached_inline(D3DFVF_XYZRHW | D3DFVF_DIFFUSE |
                                    D3DFVF_TEX1);
}

PointBufferAddress point_buffer_next(void)
{
    if (++point_buffer_index >= POINT_BUFFERS) {
        point_buffer_index = 0;
    }
    point_buffer = point_buffers[point_buffer_index];
    point_buffer_address = (PointBufferAddress)vertex_buffer_lock(point_buffer);
    unread_c06140 = 0;
    return point_buffer_address;
}

void point_sprites_begin(int unused)
{
    if (steps_left().count) {
        return;
    }
    render_state_set_cached_inline(D3DRS_FILLMODE, D3DFILL_SOLID);
    render_state_set_cached_inline(D3DRS_ALPHATESTENABLE, 1);
    render_state_set_cached_inline(D3DRS_ALPHAREF, 8);
    render_state_set_cached_inline(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    render_state_set_cached_inline(D3DRS_STENCILREF, 0);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 1);
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached_inline(D3DRS_CULLMODE, D3DCULL_NONE);
    render_state_set_cached_inline(D3DRS_FOGENABLE, 0);
    render_state_set_cached_inline(D3DRS_LIGHTING, 0);
    transform_set_cached(D3DTS_WORLD1, &matrix_base);
    transform_set_cached(D3DTS_WORLD2, &matrix_base);
    texture_stage_combiner_set(POINT_SPRITE_STAGE, COMBINER_TEXTURE);
    texture_stage_state_set_cached_inline(
        POINT_SPRITE_STAGE, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(POINT_SPRITE_STAGE,
                                          D3DTSS_TEXCOORDINDEX, 0);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(1, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(1, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(2, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(2, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(3, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(3, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    D3DDevice_LightEnable(0, 0);
    render_state_set_cached(D3DRS_POINTSPRITEENABLE, 1);
    render_state_set_cached(D3DRS_POINTSCALEENABLE, 1);
}

void point_sprites_end(int unused)
{
    if (steps_left().count) {
        return;
    }
    render_state_set_cached_inline(D3DRS_POINTSPRITEENABLE, 0);
    render_state_set_cached_inline(D3DRS_POINTSCALEENABLE, 0);
    texture_set_cached(POINT_SPRITE_STAGE, 0);
    texture_stage_state_set_cached_inline(POINT_SPRITE_STAGE, D3DTSS_COLOROP,
                                          D3DTOP_DISABLE);
    texture_stage_state_set_cached_inline(POINT_SPRITE_STAGE, D3DTSS_ALPHAOP,
                                          D3DTOP_DISABLE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(1, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(1, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(2, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(2, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(3, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(3, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    D3DDevice_LightEnable(0, 1);
    render_state_set_cached_inline(D3DRS_FOGENABLE, 1);
    render_state_set_cached_inline(D3DRS_CULLMODE, D3DCULL_CW);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 1);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 0);
}

int point_sprites_draw(const Matrix *matrix, D3DTexture *texture, int count,
                       float size, float a, float b, float c, int blend)
{
    if (steps_left().count) {
        return 0;
    }
    if (count <= 0) {
        return 0;
    }
    if (matrix) {
        transform_set_cached(D3DTS_WORLD, matrix);
    } else {
        transform_set_cached(D3DTS_WORLD, &matrix_base);
    }
    if (texture) {
        texture_set_cached(POINT_SPRITE_STAGE, texture);
    } else {
        texture_set_cached(POINT_SPRITE_STAGE, 0);
    }
    blend_mode_set(blend);
    render_state_set_cached_inline(D3DRS_POINTSIZE, float_bits(size));
    render_state_set_cached_inline(D3DRS_POINTSCALE_A, float_bits(a));
    render_state_set_cached_inline(D3DRS_POINTSCALE_B, float_bits(b));
    render_state_set_cached_inline(D3DRS_POINTSCALE_C, float_bits(c));
    D3DDevice_SetStreamSource(0, point_buffer, sizeof(PointSpriteVertex));
    vertex_shader_set_cached_inline(D3DFVF_XYZ | D3DFVF_DIFFUSE);
    D3DDevice_DrawVertices(D3DPT_POINTLIST, 0, count);
    return 1;
}

// draw a line in screen space. from and to are each x, y and z
void screen_line_draw(const float *from, const float *to, unsigned int color)
{
    screen_states_untextured_set();
    if (steps_left().count) {
        return;
    }
    ScreenColorVertex ends[2];
    ends[0].position.x = from[0];
    ends[0].position.y = from[1];
    ends[0].position.z = from[2];
    ends[0].color = color;
    ends[0].position.w = 1.0F;
    ends[1].position.x = to[0];
    ends[1].position.y = to[1];
    ends[1].position.z = to[2];
    ends[1].color = color;
    ends[1].position.w = 1.0F;
    D3DDevice_DrawVerticesUP(D3DPT_LINELIST, 2, ends,
                             sizeof(ScreenColorVertex));
}

void quad_outline_draw(QuadDraw *draw)
{
    // the first corner's z is the line's width. the top and bottom lines run
    // past the sides to fill the rectangle's corners, and the sides stop short
    // of them
    float half = (float)ceil(draw->vertices[0].z * 0.5F);
    // @hack type: both line draws read the width's raw bits through a cast
    unsigned int width_bits = *(unsigned int *)&draw->vertices[0].z;
    float rest = draw->vertices[0].z - half;
    float from[3];
    float to[3];
    to[2] = 0.0F;
    from[2] = 0.0F;
    if (steps_left().count) {
        return;
    }
    render_state_set_cached_inline(D3DRS_LINEWIDTH, width_bits);
    from[0] = draw->vertices[0].x - rest;
    from[1] = draw->vertices[0].y;
    to[0] = draw->vertices[3].x + half;
    to[1] = draw->vertices[0].y;
    screen_line_draw(from, to, draw->vertices[0].color);
    from[1] = draw->vertices[3].y;
    to[1] = draw->vertices[3].y;
    screen_line_draw(from, to, draw->vertices[0].color);
    from[0] = draw->vertices[0].x;
    from[1] = draw->vertices[0].y + half;
    to[0] = draw->vertices[0].x;
    to[1] = draw->vertices[3].y - rest;
    screen_line_draw(from, to, draw->vertices[0].color);
    from[0] = draw->vertices[3].x;
    to[0] = draw->vertices[3].x;
    screen_line_draw(from, to, draw->vertices[0].color);
}

void quad_line_draw(QuadDraw *draw)
{
    const QuadVertex *corners = draw->vertices;
    unsigned int width_bits = *(unsigned int *)&corners[0].z;
    if (steps_left().count) {
        return;
    }
    float from[3];
    float to[3];
    from[0] = corners[0].x;
    from[1] = corners[0].y;
    to[0] = corners[1].x;
    to[1] = corners[1].y;
    D3DCOLOR from_color = corners[0].color;
    D3DCOLOR to_color = corners[1].color;
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    texture_set_cached(0, 0);
    texture_set_cached(1, 0);
    render_state_set_cached_inline(D3DRS_LINEWIDTH, width_bits);
    ScreenColorVertex ends[2];
    ends[0].position.x = from[0];
    ends[0].position.y = from[1];
    ends[0].position.z = 0.0F;
    ends[0].color = from_color;
    ends[0].position.w = 1.0F;
    ends[1].position.x = to[0];
    ends[1].position.y = to[1];
    ends[1].position.z = 0.0F;
    ends[1].color = to_color;
    ends[1].position.w = 1.0F;
    D3DDevice_DrawVerticesUP(D3DPT_LINELIST, 2, ends,
                             sizeof(ScreenColorVertex));
}
