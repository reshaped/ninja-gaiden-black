#include <d3d8.h>
#include <d3dx8math.h>
#include "camera/view.h"
#include "camera/water.h"
#include "d3d8/state.h"
#include "lighting/fog.h"
#include "math/float.h"
#include "math/matrix.h"
#include "math/vector.h"
#include "model/file.h"
#include "render/color.h"
#include "render/mirror.h"
#include "render/reflector.h"
#include "render/state_cache.h"
#include "screen/buffer.h"
#include "render/reflector_bump/values.inc"

static inline D3DTexture *reflector_texture(const Reflector *reflector,
                                            int index)
{
    D3DTexture *textures = MODEL_XPR_TEXTURES(
        (ModelXpr *)pack_entry(&reflector->file->pack, MODEL_SECTION_XPR));
    if (textures == MODEL_TEXTURES_NONE) {
        return 0;
    }
    return &textures[index];
}

// reuse the previous fog constant if camera_water_fog returns none
float reflector_fog_end = REFLECTOR_FOG_END_INITIAL;

float reflector_fog_start = REFLECTOR_FOG_START_INITIAL;

unsigned int saved_fog_color;

unsigned int saved_fog_start;

unsigned int saved_fog_end;

unsigned int saved_fog_mode;

unsigned int saved_fog_density;

void fog_states_save(void)
{
    saved_fog_mode = state_cache.render_states[D3DRS_FOGTABLEMODE];
    saved_fog_color = state_cache.render_states[D3DRS_FOGCOLOR];
    saved_fog_start = state_cache.render_states[D3DRS_FOGSTART];
    saved_fog_end = state_cache.render_states[D3DRS_FOGEND];
    saved_fog_density = state_cache.render_states[D3DRS_FOGDENSITY];
}

// the vertex shader constants for a transposed matrix, in four registers
#define REFLECTOR_CONSTANT_CLIP 96 // from the world onto the screen
#define REFLECTOR_CONSTANT_WORLD 100

void reflector_bump_states_set(Reflector *reflector)
{
    Fog *fog = camera_water_fog(WATER_FOG_SURFACE);
    if (fog) {
        reflector_fog_start = fog->start;
        reflector_fog_end = fog->end;
        unsigned int color = color_pack(fog->color);
        render_state_set_cached_inline(D3DRS_FOGENABLE, 1);
        render_state_set_cached_inline(D3DRS_FOGTABLEMODE, D3DFOG_NONE);
        render_state_set_cached_inline(D3DRS_FOGCOLOR, color);
        render_state_set_cached_inline(D3DRS_FOGSTART,
                                       *(unsigned int *)&fog->start);
        render_state_set_cached_inline(D3DRS_FOGEND,
                                       *(unsigned int *)&fog->end);
        render_state_set_cached_inline(D3DRS_FOGDENSITY,
                                       *(unsigned int *)&fog->density);
    } else {
        render_state_set_cached_inline(D3DRS_FOGENABLE, 0);
    }
    // a scale and an offset that take the fog's start to 1 and its end to 0
    float fog_constant[4];
    float eye[4];
    float range = reflector_fog_start - reflector_fog_end;
    fog_constant[0] = 1.0F / range;
    fog_constant[1] = -1.0F / range * reflector_fog_end;
    fog_constant[2] = 0.0F;
    fog_constant[3] = 0.0F;
    eye[0] = camera.position.x;
    eye[1] = camera.position.y;
    eye[2] = camera.position.z;
    eye[3] = 0.5F;
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORSIGN,
                                          D3DTSIGN_RSIGNED | D3DTSIGN_GSIGNED |
                                              D3DTSIGN_BSIGNED);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    render_state_set_cached_inline(D3DRS_SPECULARENABLE, 1);
    render_state_set_cached_inline(D3DRS_CULLMODE, D3DCULL_NONE);
    if (reflector->texture_count > 0) {
        texture_set_cached(
            0, reflector_texture(
                   reflector, reflector->textures[reflector->texture_index]));
    }
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(0, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached(0, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached(0, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached(0, D3DTSS_MAXANISOTROPY, 4);
    if (reflector->mirror_id != REFLECTOR_NO_MIRROR) {
        if (camera_water_state() & CAMERA_WATER_NOW) {
            texture_set_cached(1, 0);
            texture_stage_state_set_cached(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
            texture_stage_state_set_cached(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
        } else {
            Mirror *mirror = mirror_find_id(reflector->mirror_id);
            // @bug logic: a missing mirror leaves stages 1 through 3 and the
            // shader constants from the previous draw active
            if (!mirror) {
                return;
            }
            // @bug memory: mirror_target is null if the target pool was full
            texture_set_cached(1, mirror->mirror_target->color_texture);
            texture_stage_state_set_cached(1, D3DTSS_ADDRESSU,
                                           D3DTADDRESS_CLAMP);
            texture_stage_state_set_cached(1, D3DTSS_ADDRESSV,
                                           D3DTADDRESS_CLAMP);
            texture_stage_state_set_cached(1, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
            texture_stage_state_set_cached(1, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
            texture_stage_state_set_cached_inline(
                1, D3DTSS_BUMPENVMAT00, float_bits(reflector->bumps[0].m[0]));
            texture_stage_state_set_cached_inline(
                1, D3DTSS_BUMPENVMAT01, float_bits(reflector->bumps[0].m[1]));
            texture_stage_state_set_cached_inline(
                1, D3DTSS_BUMPENVMAT10, float_bits(reflector->bumps[0].m[4]));
            texture_stage_state_set_cached_inline(
                1, D3DTSS_BUMPENVMAT11, float_bits(reflector->bumps[0].m[5]));
        }
    }
    texture_set_cached(2, screen_buffers[1].texture);
    texture_stage_state_set_cached(2, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(2, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(2, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached(2, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(
        2, D3DTSS_BUMPENVMAT00, float_bits(-reflector->bumps[1].m[0]));
    texture_stage_state_set_cached_inline(
        2, D3DTSS_BUMPENVMAT01, float_bits(-reflector->bumps[1].m[1]));
    texture_stage_state_set_cached_inline(
        2, D3DTSS_BUMPENVMAT10, float_bits(-reflector->bumps[1].m[4]));
    texture_stage_state_set_cached_inline(
        2, D3DTSS_BUMPENVMAT11, float_bits(-reflector->bumps[1].m[5]));
    if (reflector->stage_3_texture != REFLECTOR_NO_TEXTURE) {
        texture_set_cached(
            3, reflector_texture(reflector, reflector->stage_3_texture));
        texture_stage_state_set_cached(3, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
        texture_stage_state_set_cached(3, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
        texture_stage_state_set_cached(3, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
        texture_stage_state_set_cached(3, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
        texture_stage_state_set_cached_inline(
            3, D3DTSS_BUMPENVMAT00, float_bits(reflector->bumps[2].m[0]));
        texture_stage_state_set_cached_inline(
            3, D3DTSS_BUMPENVMAT01, float_bits(reflector->bumps[2].m[1]));
        texture_stage_state_set_cached_inline(
            3, D3DTSS_BUMPENVMAT10, float_bits(reflector->bumps[2].m[4]));
        texture_stage_state_set_cached_inline(
            3, D3DTSS_BUMPENVMAT11, float_bits(reflector->bumps[2].m[5]));
    }
    Matrix world = *state_cache.transforms[D3DTS_WORLD];
    D3DXMatrixTranspose(&world, &world);
    // @hack redundant: keep the identity multiply when copying the view matrix
    Matrix view;
    matrix_identity(&view);
    D3DXMatrixMultiply(&view, &view, &camera_matrices.view);
    Matrix clip;
    D3DXMatrixMultiply(&clip, &view, &camera_matrices.projection);
    D3DXMatrixTranspose(&clip, &clip);
    static D3DXVECTOR4 reflector_constant_c111(1.0F, -1.0F, -1.0F, 0.5F);
    D3DDevice_SetVertexShaderConstant4(REFLECTOR_CONSTANT_CLIP, clip.m);
    D3DDevice_SetVertexShaderConstant4(REFLECTOR_CONSTANT_WORLD, world.m);
    D3DDevice_SetVertexShaderConstant1(111, &reflector_constant_c111.x);
    D3DDevice_SetVertexShaderConstant1(112, &reflector->constant_c112.x);
    D3DDevice_SetVertexShaderConstant1(113, eye);
    D3DDevice_SetVertexShaderConstant1(114, fog_constant);
    static D3DXVECTOR4 reflector_constant_c117(1.0F, -1.0F, 1.0F, 1.0F);
    static D3DXVECTOR4 reflector_constant_c118(0.5F, -0.5F, 0.5F, 0.5F);
    D3DDevice_SetVertexShaderConstant1(117, &reflector_constant_c117.x);
    D3DDevice_SetVertexShaderConstant1(118, &reflector_constant_c118.x);
    // @bug logic: these calls bypass state_cache. requesting a cached value
    // again leaves these settings active until the next frame refreshes the
    // cache
    //
    // @bug mismatched-call: D3DTSS_MIPMAPLODBIAS expects float bits. 0xffffffff
    // encodes a NaN
    D3DDevice_SetTextureStageState(0, D3DTSS_MIPMAPLODBIAS, 0xffffffff);
    D3DDevice_SetTextureStageState(1, D3DTSS_MIPFILTER, D3DTEXF_NONE);
    D3DDevice_SetTextureStageState(2, D3DTSS_MIPFILTER, D3DTEXF_NONE);
    D3DDevice_SetTextureStageState(3, D3DTSS_MIPFILTER, D3DTEXF_NONE);
    D3DDevice_SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    D3DDevice_SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1);
    D3DDevice_SetTextureStageState(2, D3DTSS_TEXCOORDINDEX, 2);
    D3DDevice_SetTextureStageState(3, D3DTSS_TEXCOORDINDEX, 3);
}

void reflector_bump_states_restore(void)
{
    pixel_shader_set_cached(0);
    texture_stage_state_set_cached_inline(0, D3DTSS_MAXANISOTROPY, 1);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORSIGN, 0);
    texture_stage_state_set_cached_inline(1, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(1, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(1, D3DTSS_BUMPENVMAT00,
                                          float_bits(0.0F));
    texture_stage_state_set_cached_inline(1, D3DTSS_BUMPENVMAT01,
                                          float_bits(0.0F));
    texture_stage_state_set_cached_inline(1, D3DTSS_BUMPENVMAT10,
                                          float_bits(0.0F));
    texture_stage_state_set_cached_inline(1, D3DTSS_BUMPENVMAT11,
                                          float_bits(0.0F));
    texture_stage_state_set_cached_inline(2, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(2, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(2, D3DTSS_BUMPENVMAT00,
                                          float_bits(0.0F));
    texture_stage_state_set_cached_inline(2, D3DTSS_BUMPENVMAT01,
                                          float_bits(0.0F));
    texture_stage_state_set_cached_inline(2, D3DTSS_BUMPENVMAT10,
                                          float_bits(0.0F));
    texture_stage_state_set_cached_inline(2, D3DTSS_BUMPENVMAT11,
                                          float_bits(0.0F));
    texture_stage_state_set_cached_inline(3, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(3, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(3, D3DTSS_BUMPENVMAT00,
                                          float_bits(0.0F));
    texture_stage_state_set_cached_inline(3, D3DTSS_BUMPENVMAT01,
                                          float_bits(0.0F));
    texture_stage_state_set_cached_inline(3, D3DTSS_BUMPENVMAT10,
                                          float_bits(0.0F));
    texture_stage_state_set_cached_inline(3, D3DTSS_BUMPENVMAT11,
                                          float_bits(0.0F));
    render_state_set_cached_inline(D3DRS_FOGTABLEMODE, saved_fog_mode);
    render_state_set_cached_inline(D3DRS_FOGCOLOR, saved_fog_color);
    render_state_set_cached_inline(D3DRS_FOGSTART, saved_fog_start);
    render_state_set_cached_inline(D3DRS_FOGEND, saved_fog_end);
    render_state_set_cached_inline(D3DRS_FOGDENSITY, saved_fog_density);
}
