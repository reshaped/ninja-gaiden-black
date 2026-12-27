// hardware updates for lights, materials and transforms

#include <d3d8.h>
#include <d3d8types.h>
#include <string.h>
#include "d3d8/device.h"
#include "d3d8/light.h"
#include "d3d8/math.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/send.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"

// NV097_SET_COLOR_MATERIAL uses two bits per material colour. zero selects the
// material colour. the other sources are vertex diffuse and specular. the low
// byte controls front faces and the next byte controls back faces
#define COLOR_MATERIAL_EMISSIVE 0x3
#define COLOR_MATERIAL_AMBIENT 0xc
#define COLOR_MATERIAL_DIFFUSE 0x30
#define COLOR_MATERIAL_SPECULAR 0xc0
#define COLOR_MATERIAL_BACK_SHIFT 8
// the front's bits that take the vertices' diffuse, and their specular
#define COLOR_MATERIAL_FROM_DIFFUSE 0x55
#define COLOR_MATERIAL_FROM_SPECULAR 0xaa

// the methods of light slot 0. each slot's are LIGHT_STRIDE past the last
// slot's, or for its back colours BACK_LIGHT_STRIDE
#define NV097_SET_LIGHT_AMBIENT_COLOR 0x1000
#define NV097_SET_LIGHT_LOCAL_RANGE 0x1024
#define NV097_SET_LIGHT_INFINITE_HALF_VECTOR 0x1028
#define NV097_SET_LIGHT_SPOT_FALLOFF 0x1040
#define NV097_SET_LIGHT_LOCAL_POSITION 0x105c
#define NV097_SET_BACK_LIGHT_AMBIENT_COLOR 0xc00
#define LIGHT_STRIDE 0x80
#define BACK_LIGHT_STRIDE 0x40

// return NV097_SET_COLOR_MATERIAL's word
unsigned int color_material_sources()
{
    unsigned int word = 0;
    if (D3D__RenderState[D3DRS_COLORVERTEX]) {
        word = (D3D__RenderState[D3DRS_BACKSPECULARMATERIALSOURCE] << 14) |
               (D3D__RenderState[D3DRS_BACKDIFFUSEMATERIALSOURCE] << 12) |
               (D3D__RenderState[D3DRS_BACKAMBIENTMATERIALSOURCE] << 10) |
               (D3D__RenderState[D3DRS_BACKEMISSIVEMATERIALSOURCE] << 8) |
               (D3D__RenderState[D3DRS_SPECULARMATERIALSOURCE] << 6) |
               (D3D__RenderState[D3DRS_DIFFUSEMATERIALSOURCE] << 4) |
               (D3D__RenderState[D3DRS_AMBIENTMATERIALSOURCE] << 2) |
               D3D__RenderState[D3DRS_EMISSIVEMATERIALSOURCE];
        // a colour the vertices lack comes from the material
        VertexShader *shader = D3D__pDevice->vertex_shader;
        if (!(shader->flags & VERTEX_SHADER_DIFFUSE)) {
            word &= ~COLOR_MATERIAL_FROM_DIFFUSE;
        }
        if (!(shader->flags & VERTEX_SHADER_SPECULAR)) {
            word &= ~COLOR_MATERIAL_FROM_SPECULAR;
        }
        if (!(shader->flags & VERTEX_SHADER_BACK_DIFFUSE)) {
            word &= ~(COLOR_MATERIAL_FROM_DIFFUSE << COLOR_MATERIAL_BACK_SHIFT);
        }
        if (!(shader->flags & VERTEX_SHADER_BACK_SPECULAR)) {
            word &=
                ~(COLOR_MATERIAL_FROM_SPECULAR << COLOR_MATERIAL_BACK_SHIFT);
        }
    }
    return word;
}

// light_colors_write, material_colors_write and specular_write emit front face
// values first, followed by back face values for D3DRS_TWOSIDEDLIGHTING. each
// returns the next free word

// multiply each light colour in slot by the corresponding material colour
// unless color_material selects a vertex colour for that component
PushWord *__stdcall light_colors_write(PushWord *put, const D3DLIGHT8 *light,
                                       unsigned int color_material,
                                       unsigned int slot)
{
    unsigned int sides = D3D__RenderState[D3DRS_TWOSIDEDLIGHTING];
    D3DDevice *device = D3D__pDevice;
    const D3DMATERIAL8 *material = &device->materials[0];
    put[0] =
        PUSH_COMMAND(NV097_SET_LIGHT_AMBIENT_COLOR, 9) + slot * LIGHT_STRIDE;
    for (;;) {
        // @hack type: colors views put as float * for the color stores. put
        // could receive the float bits directly
        float *colors = (float *)put;
        if (!(color_material & COLOR_MATERIAL_AMBIENT)) {
            colors[1] = material->Ambient.r * light->Ambient.r;
            colors[2] = material->Ambient.g * light->Ambient.g;
            colors[3] = material->Ambient.b * light->Ambient.b;
        } else {
            colors[1] = light->Ambient.r;
            colors[2] = light->Ambient.g;
            colors[3] = light->Ambient.b;
        }
        if (!(color_material & COLOR_MATERIAL_DIFFUSE)) {
            colors[4] = material->Diffuse.r * light->Diffuse.r;
            colors[5] = material->Diffuse.g * light->Diffuse.g;
            colors[6] = material->Diffuse.b * light->Diffuse.b;
        } else {
            colors[4] = light->Diffuse.r;
            colors[5] = light->Diffuse.g;
            colors[6] = light->Diffuse.b;
        }
        if (!(color_material & COLOR_MATERIAL_SPECULAR)) {
            colors[7] = material->Specular.r * light->Specular.r;
            colors[8] = material->Specular.g * light->Specular.g;
            colors[9] = material->Specular.b * light->Specular.b;
        } else {
            colors[7] = light->Specular.r;
            colors[8] = light->Specular.g;
            colors[9] = light->Specular.b;
        }
        put += 10;
        if (!sides--) {
            break;
        }
        put[0] = PUSH_COMMAND(NV097_SET_BACK_LIGHT_AMBIENT_COLOR, 9) +
                 slot * BACK_LIGHT_STRIDE;
        color_material >>= COLOR_MATERIAL_BACK_SHIFT;
        material = &device->materials[1];
    }
    return put;
}

#define NV097_SET_SCENE_AMBIENT_COLOR 0xa10
#define NV097_SET_MATERIAL_EMISSION 0x3a8
#define NV097_SET_MATERIAL_ALPHA 0x3b4
#define NV097_SET_BACK_SCENE_AMBIENT_COLOR 0x17a0
#define NV097_SET_BACK_MATERIAL_EMISSION 0x17b0
#define NV097_SET_BACK_MATERIAL_ALPHA 0x17ac

#define COLOR_CHANNEL_SCALE (1.0F / 255.0F)

// write scene ambient, material emission and alpha. Direct3D computes
// D3DRS_AMBIENT * ambient + emissive. the chip computes scene ambient +
// emission * vertex colour.
//
// fold terms independent of vertex colour into scene ambient. if neither term
// uses vertex colour, set emission to zero. if both request vertex colour, use
// it for ambient and take the emissive colour from the material
PushWord *__stdcall material_colors_write(PushWord *put,
                                          unsigned int color_material)
{
    unsigned int sides = D3D__RenderState[D3DRS_TWOSIDEDLIGHTING];
    const D3DMATERIAL8 *material = &D3D__pDevice->materials[0];
    unsigned int ambient = D3D__RenderState[D3DRS_AMBIENT];
    unsigned int ambient_command =
        PUSH_COMMAND(NV097_SET_SCENE_AMBIENT_COLOR, 3);
    unsigned int emission_command =
        PUSH_COMMAND(NV097_SET_MATERIAL_EMISSION, 3);
    unsigned int alpha_command = PUSH_COMMAND(NV097_SET_MATERIAL_ALPHA, 1);
    for (;;) {
        float r = (float)((ambient >> 16) & 0xff);
        float g = (float)((ambient >> 8) & 0xff);
        float b = (float)(ambient & 0xff);
        r *= COLOR_CHANNEL_SCALE;
        g *= COLOR_CHANNEL_SCALE;
        b *= COLOR_CHANNEL_SCALE;
        float emission_r, emission_g, emission_b;
        if (color_material & COLOR_MATERIAL_AMBIENT) {
            emission_r = r;
            emission_g = g;
            emission_b = b;
            r = material->Emissive.r;
            g = material->Emissive.g;
            b = material->Emissive.b;
        } else if (color_material & COLOR_MATERIAL_EMISSIVE) {
            // @hack spelling: repeat the scaling in both branches. a single
            // calculation could precede the COLOR_MATERIAL_EMISSIVE test
            r *= material->Ambient.r;
            g *= material->Ambient.g;
            b *= material->Ambient.b;
            emission_r = 1.0F;
            emission_g = 1.0F;
            emission_b = 1.0F;
        } else {
            r *= material->Ambient.r;
            g *= material->Ambient.g;
            b *= material->Ambient.b;
            r += material->Emissive.r;
            g += material->Emissive.g;
            b += material->Emissive.b;
            emission_r = 0.0F;
            emission_g = 0.0F;
            emission_b = 0.0F;
        }
        // @hack type: store through a float pointer. the alternative writes the
        // float bits through put
        float *colors = (float *)put;
        put[0] = ambient_command;
        colors[1] = r;
        colors[2] = g;
        colors[3] = b;
        put[4] = emission_command;
        colors[5] = emission_r;
        colors[6] = emission_g;
        colors[7] = emission_b;
        put[8] = alpha_command;
        colors[9] = material->Diffuse.a;
        put += 10;
        if (!sides--) {
            break;
        }
        ambient = D3D__RenderState[D3DRS_BACKAMBIENT];
        color_material >>= COLOR_MATERIAL_BACK_SHIFT;
        material = &D3D__pDevice->materials[1];
        ambient_command = PUSH_COMMAND(NV097_SET_BACK_SCENE_AMBIENT_COLOR, 3);
        emission_command = PUSH_COMMAND(NV097_SET_BACK_MATERIAL_EMISSION, 3);
        alpha_command = PUSH_COMMAND(NV097_SET_BACK_MATERIAL_ALPHA, 1);
    }
    return put;
}

#define NV097_SET_SPECULAR_PARAMS 0x9e0
#define NV097_SET_BACK_SPECULAR_PARAMS 0x1e28

// write six floats at put for this command. the first three use power, the next
// three use half of it. each triple holds the two outputs of power_curve_fit
// followed by 1 + the first - the second
// @hack link: changing __forceinline to static inline leaves a call in
// specular_write and changes lighting_send
static __forceinline PushWord *
specular_params_write(PushWord *put, unsigned int command, float power)
{
    float c[4];
    put[0] = command;
    power_curve_fit(power, &c[0], &c[1]);
    power_curve_fit(power * 0.5F, &c[2], &c[3]);
    // @hack type: float * casts store the curve values. put itself can take
    // their bits
    ((float *)put)[1] = c[0];
    ((float *)put)[2] = c[1];
    ((float *)put)[3] = 1.0F + c[0] - c[1];
    if (command == PUSH_COMMAND(NV097_SET_BACK_SPECULAR_PARAMS, 6)) {
        put += 7;
        *(float *)(put - 3) = c[2];
        *(float *)(put - 2) = c[3];
        *(float *)(put - 1) = 1.0F + c[2] - c[3];
        return put;
    }
    ((float *)put)[4] = c[2];
    ((float *)put)[5] = c[3];
    ((float *)put)[6] = 1.0F + c[2] - c[3];
    return put + 7;
}

// the material's specular power
PushWord *specular_write(PushWord *put)
{
    D3DDevice *device = D3D__pDevice;
    unsigned int sides = D3D__RenderState[D3DRS_TWOSIDEDLIGHTING];
    put = specular_params_write(put, PUSH_COMMAND(NV097_SET_SPECULAR_PARAMS, 6),
                                device->materials[0].Power);
    while (sides--) {
        put = specular_params_write(
            put, PUSH_COMMAND(NV097_SET_BACK_SPECULAR_PARAMS, 6),
            device->materials[1].Power);
    }
    return put;
}

#define NV097_SET_LIGHT_CONTROL 0x294
#define NV097_SET_LIGHT_CONTROL_SEPARATE_SPECULAR 0x1
#define NV097_SET_LIGHT_CONTROL_LOCALEYE 0x10000
#define NV097_SET_LIGHT_CONTROL_ALPHA_FROM_MATERIAL_SPECULAR 0x20000
#define NV097_SET_COLOR_MATERIAL 0x298
#define NV097_SET_LIGHTING_ENABLE 0x314
#define NV097_SET_LIGHT_ENABLE_MASK 0x3bc // takes light_kinds

#define DIRECTIONAL_LIGHT_RANGE 1e30F // no distance reaches it

// @hack type: a float * cast writes value. storing its bits through at
// avoids the cast
static inline PushWord *command_write_float(PushWord *at, unsigned int command,
                                            float value)
{
    at[0] = command;
    ((float *)at)[1] = value;
    return at + 2;
}

// @hack type: floats views at as float * for x, y and z. at could receive their
// bits without that alias
static inline void vector_write(PushWord *at, const D3DVECTOR *vector)
{
    float *floats = (float *)at;
    floats[0] = vector->x;
    floats[1] = vector->y;
    floats[2] = vector->z;
}

// a light's place and directions go in the view's space
void __stdcall lighting_send(D3DDevice *device, unsigned int dirty)
{
    PushWord *put = push_begin(device);
    if (dirty & DIRTY_LIGHTING) {
        int specular = D3D__RenderState[D3DRS_SPECULARENABLE] ||
                       (device->flags & DEVICE_COMBINER_SPECULAR);
        if (!(device->vertex_shader->flags &
              (VERTEX_SHADER_PRETRANSFORMED | VERTEX_SHADER_PROGRAM)) &&
            D3D__RenderState[D3DRS_LIGHTING] &&
            // @hack redundant: D3DSCM_NORESERVEDCONSTANTS masked off, though
            // constant_mode never holds it
            (device->constant_mode & ~D3DSCM_NORESERVEDCONSTANTS) !=
                D3DSCM_192CONSTANTS) {
            unsigned int control = NV097_SET_LIGHT_CONTROL_SEPARATE_SPECULAR;
            if (specular) {
                if (D3D__RenderState[D3DRS_LOCALVIEWER] &&
                    device->light_kinds) {
                    control = NV097_SET_LIGHT_CONTROL_LOCALEYE |
                              NV097_SET_LIGHT_CONTROL_SEPARATE_SPECULAR;
                }
                put = specular_write(put);
            }
            put[0] = PUSH_COMMAND(NV097_SET_LIGHT_CONTROL, 1);
            put[1] = control;
            put[2] = PUSH_COMMAND(NV097_SET_LIGHTING_ENABLE, 1);
            put[3] = 1;
            put[4] = PUSH_COMMAND(NV097_SET_SPECULAR_ENABLE, 1);
            put[5] = 1;
            unsigned int color_material = color_material_sources();
            device->color_material = color_material;
            put[6] = PUSH_COMMAND(NV097_SET_COLOR_MATERIAL, 1);
            put[7] = color_material;
            put = material_colors_write(put + 8, color_material);
        } else {
            put[0] = PUSH_COMMAND(NV097_SET_LIGHTING_ENABLE, 1);
            put[1] = 0;
            put[2] = PUSH_COMMAND(NV097_SET_SPECULAR_ENABLE, 1);
            put[3] = specular;
            put[4] = PUSH_COMMAND(NV097_SET_LIGHT_CONTROL, 1);
            put[5] = NV097_SET_LIGHT_CONTROL_ALPHA_FROM_MATERIAL_SPECULAR |
                     NV097_SET_LIGHT_CONTROL_SEPARATE_SPECULAR;
            put += 6;
        }
    }
    if (dirty & (DIRTY_LIGHT_COLORS | DIRTY_LIGHT_SLOTS)) {
        unsigned int color_material = device->color_material;
        put = command_write(put, PUSH_COMMAND(NV097_SET_LIGHT_ENABLE_MASK, 1),
                            device->light_kinds);
        for (unsigned int slot = 0; slot < LIGHT_SLOTS; slot++) {
            LightEntry *light = device->lights_on[slot];
            if (!light) {
                continue;
            }
            if (!(dirty & (DIRTY_LIGHT_SLOT << slot))) {
                if (dirty & DIRTY_LIGHT_COLORS) {
                    device->put = put;
                    put = push_begin(device);
                    put = light_colors_write(put, &light->light, color_material,
                                             slot);
                }
            } else {
                device->put = put;
                put = push_begin(device);
                put = light_colors_write(put, &light->light, color_material,
                                         slot);
                D3DVECTOR direction;
                D3DVECTOR place;
                if (light->light.Type == D3DLIGHT_DIRECTIONAL) {
                    d3d_vector_transform(&direction, &light->direction, 0.0F,
                                         &device->transforms[D3DTS_VIEW]);
                    d3d_vector_normalize(&direction);
                    // halfway between the directions to the light and to a
                    // viewer at infinity, which is along -z
                    D3DVECTOR half;
                    half.x = direction.x;
                    half.y = direction.y;
                    half.z = direction.z - 1.0F;
                    d3d_vector_normalize(&half);
                    command_write_float(
                        put,
                        PUSH_COMMAND(NV097_SET_LIGHT_LOCAL_RANGE, 1) +
                            slot * LIGHT_STRIDE,
                        DIRECTIONAL_LIGHT_RANGE);
                    put[2] =
                        PUSH_COMMAND(NV097_SET_LIGHT_INFINITE_HALF_VECTOR, 6) +
                        slot * LIGHT_STRIDE;
                    vector_write(put + 3, &half);
                    vector_write(put + 6, &direction);
                    put += 9;
                } else {
                    command_write_float(
                        put,
                        PUSH_COMMAND(NV097_SET_LIGHT_LOCAL_RANGE, 1) +
                            slot * LIGHT_STRIDE,
                        light->light.Range);
                    d3d_vector_transform(&place, &light->light.Position, 1.0F,
                                         &device->transforms[D3DTS_VIEW]);
                    put[2] = PUSH_COMMAND(NV097_SET_LIGHT_LOCAL_POSITION, 6) +
                             slot * LIGHT_STRIDE;
                    vector_write(put + 3, &place);
                    // @hack type: attenuation is a float pointer at put + 6.
                    // put could carry the three bit patterns itself
                    float *attenuation = (float *)(put + 6);
                    attenuation[0] = light->light.Attenuation[0];
                    attenuation[1] = light->light.Attenuation[1];
                    attenuation[2] = light->light.Attenuation[2];
                    put += 9;
                    if (light->light.Type == D3DLIGHT_SPOT) {
                        d3d_vector_transform(&direction, &light->direction,
                                             0.0F,
                                             &device->transforms[D3DTS_VIEW]);
                        // the view's matrix need not keep lengths, so this
                        // normalizes the axis again. with cone_scale in it,
                        // the chip's dot product with the direction to a
                        // vertex needs only cone_offset added
                        float scale =
                            reciprocal_sqrt(direction.x * direction.x +
                                            direction.y * direction.y +
                                            direction.z * direction.z) *
                            light->cone_scale;
                        // @hack type: spot writes the falloff and direction
                        // floats through a float * view of put. the other
                        // choice is to store their bits through put
                        float *spot = (float *)put;
                        put[0] = PUSH_COMMAND(NV097_SET_LIGHT_SPOT_FALLOFF, 7) +
                                 slot * LIGHT_STRIDE;
                        spot[1] = light->falloff_first;
                        spot[2] = light->falloff_second;
                        spot[3] = light->falloff_third;
                        spot[4] = direction.x * scale;
                        spot[5] = direction.y * scale;
                        spot[6] = direction.z * scale;
                        spot[7] = light->cone_offset;
                        put += 8;
                    }
                }
            }
        }
    }
    device->put = put;
}

// model-view 0's methods. matrix i's are i * sizeof(D3DMATRIX) past them
#define NV097_SET_MODEL_VIEW_MATRIX0 0x480
#define NV097_SET_INVERSE_MODEL_VIEW_MATRIX0 0x580
#define NV097_SET_COMPOSITE_MATRIX 0x680
#define INVERSE_WORDS 12 // the chip takes an inverse's first three rows
#define BLEND_MATRICES 4 // the most D3DRS_VERTEXBLEND blends a vertex by

// @hack link: matrix_command_write wraps command_write_matrix and a step of
// put. writing that pair at each caller changes command_write_matrix and
// D3DDevice_SetShaderConstantMode
static inline PushWord *matrix_command_write(PushWord *put,
                                             unsigned int command,
                                             const D3DMATRIX *matrix)
{
    command_write_matrix(put, command, matrix);
    return put + 17;
}

// the chip reads matrices by column. writing the inverse by row gives the
// inverse transpose for normals. with D3DRS_NORMALIZENORMALS, the chip
// normalizes the result, so the inverse can retain the factor abs(det).
//
// with vertex blending, the composite transform starts in view space
void __stdcall transforms_send(D3DDevice *device, unsigned int dirty)
{
    if (dirty & DIRTY_TRANSFORMS_HELD) {
        return;
    }
    if (device->vertex_shader->flags &
        (VERTEX_SHADER_PRETRANSFORMED | VERTEX_SHADER_PROGRAM)) {
        return;
    }
    // @hack redundant: D3DSCM_NORESERVEDCONSTANTS masked off, though
    // constant_mode never holds it
    if ((device->constant_mode & ~D3DSCM_NORESERVEDCONSTANTS) ==
        D3DSCM_192CONSTANTS) {
        return;
    }
    __declspec(align(16)) D3DMATRIX modelview;
    __declspec(align(16)) D3DMATRIX inverse;
    __declspec(align(16)) D3DMATRIX blended;
    __declspec(align(16)) D3DMATRIX composite;
    PushWord *put = push_begin(device);
    d3d_matrix_multiply(&modelview, &device->transforms[D3DTS_WORLD],
                        &device->transforms[D3DTS_VIEW]);
    put = matrix_command_write(
        put, PUSH_COMMAND(NV097_SET_MODEL_VIEW_MATRIX0, 16), &modelview);
    if (device->texgen_normal_stages || D3D__RenderState[D3DRS_LIGHTING]) {
        // @bug uninitialized: the code ignores failure from d3d_matrix_invert,
        // here and below. for a matrix without an inverse, it sends inverse
        // unset or as the previous matrix left it
        d3d_matrix_invert(&inverse, &modelview,
                          D3D__RenderState[D3DRS_NORMALIZENORMALS] == 0);
        put[0] =
            PUSH_COMMAND(NV097_SET_INVERSE_MODEL_VIEW_MATRIX0, INVERSE_WORDS);
        memcpy((void *)(put + 1), &inverse, INVERSE_WORDS * sizeof(float));
        put += 1 + INVERSE_WORDS;
    }
    if (D3D__RenderState[D3DRS_VERTEXBLEND] == 0) {
        d3d_matrix_multiply(&composite, &modelview,
                            &device->projection_viewport);
        put = matrix_command_write(
            put, PUSH_COMMAND(NV097_SET_COMPOSITE_MATRIX, 16), &composite);
    } else {
        device->put = matrix_command_write(
            put, PUSH_COMMAND(NV097_SET_COMPOSITE_MATRIX, 16),
            &device->projection_viewport);
        put = push_begin(device);
        for (unsigned int i = 1; i < BLEND_MATRICES; i++) {
            d3d_matrix_multiply(&blended, &device->transforms[D3DTS_WORLD + i],
                                &device->transforms[D3DTS_VIEW]);
            put = matrix_command_write(
                put,
                PUSH_COMMAND(NV097_SET_MODEL_VIEW_MATRIX0, 16) +
                    i * sizeof(D3DMATRIX),
                &blended);
            if (device->texgen_normal_stages ||
                D3D__RenderState[D3DRS_LIGHTING]) {
                d3d_matrix_invert(&inverse, &blended,
                                  D3D__RenderState[D3DRS_NORMALIZENORMALS] ==
                                      0);
                put[0] = PUSH_COMMAND(NV097_SET_INVERSE_MODEL_VIEW_MATRIX0,
                                      INVERSE_WORDS) +
                         i * sizeof(D3DMATRIX);
                memcpy((void *)(put + 1), &inverse,
                       INVERSE_WORDS * sizeof(float));
                put += 1 + INVERSE_WORDS;
            }
        }
    }
    device->put = put;
}
