// vertex shader declarations and constants shared with the fixed pipeline

#include <d3d8.h>
#include <d3d8types.h>
#include <string.h>
#include "d3d8/device.h"
#include "d3d8/math.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"

unsigned char vertex_type_sizes[8] = {
#include "d3d8/constant_mode/vertex_type_sizes.inc"
};

unsigned char vertex_type_counts[8] = {
#include "d3d8/constant_mode/vertex_type_counts.inc"
};

D3DMATRIX identity_transform = {
#include "d3d8/constant_mode/identity_transform.inc"
};

// the fixed pipeline's three constants, loaded at FIXED_CONSTANTS_ADDRESS and
// the two addresses after it
float fixed_program_constants[12] = {
#include "d3d8/constant_mode/fixed_program_constants.inc"
};
#define FIXED_CONSTANTS_ADDRESS 60

// stage zero uses these planes as a texture coordinate generation matrix.
// TEXGEN_STAGE_STRIDE advances to the next stage
#define NV097_SET_TEXGEN_PLANE_S 0x840
#define TEXGEN_STAGE_STRIDE 0x40
#define NV097_SET_FOG_PLANE 0x9d0

void D3DDevice_SetShaderConstantMode(unsigned int mode)
{
    D3DDevice *device = D3D__pDevice;
    if (mode & D3DSCM_NORESERVEDCONSTANTS) {
        device->flags |= DEVICE_VIEWPORT_HELD;
    } else {
        device->flags &= ~DEVICE_VIEWPORT_HELD;
    }
    mode &= ~D3DSCM_NORESERVEDCONSTANTS;
    device->constant_mode = mode;
    if (mode == D3DSCM_96CONSTANTS) {
        D3D__DirtyFlags |=
            DIRTY_TRANSFORMS | DIRTY_TEXTURE_TRANSFORMS | DIRTY_LIGHTING;
        PushWord *put = push_begin(device);
        // @hack spelling: write each command at an offset from put and advance
        // put once, past the first two, instead of advancing it past each
        // command. write out all four plane entries rather than looping
        put[0] = PUSH_COMMAND(NV097_SET_TRANSFORM_CONSTANT_LOAD, 1);
        put[1] = FIXED_CONSTANTS_ADDRESS;
        put[2] = PUSH_COMMAND(NV097_SET_TRANSFORM_CONSTANT, 12);
        memcpy((void *)(put + 3), fixed_program_constants,
               sizeof(fixed_program_constants));
        put += 15;
        command_write_matrix(put, PUSH_COMMAND(NV097_SET_TEXGEN_PLANE_S, 16),
                             &identity_transform);
        command_write_matrix(
            put + 17,
            PUSH_COMMAND(NV097_SET_TEXGEN_PLANE_S + TEXGEN_STAGE_STRIDE, 16),
            &identity_transform);
        command_write_matrix(
            put + 34,
            PUSH_COMMAND(NV097_SET_TEXGEN_PLANE_S + 2 * TEXGEN_STAGE_STRIDE,
                         16),
            &identity_transform);
        command_write_matrix(
            put + 51,
            PUSH_COMMAND(NV097_SET_TEXGEN_PLANE_S + 3 * TEXGEN_STAGE_STRIDE,
                         16),
            &identity_transform);
        command_write_four_floats(put + 68,
                                  PUSH_COMMAND(NV097_SET_FOG_PLANE, 4), 0.0F,
                                  0.0F, 1.0F, 0.0F);
        command_write_four_floats(put + 73,
                                  PUSH_COMMAND(NV097_SET_EYE_POSITION, 4), 0.0F,
                                  0.0F, 0.0F, 1.0F);
        device->put = put + 78;
    }
}

// a stream data token loads an input, or with DECLARATION_SKIP skips a
// count of words. with DECLARATION_SKIP_BYTES too, the count is of bytes
#define DECLARATION_SKIP 0x10000000
#define DECLARATION_SKIP_BYTES 0x08000000
// a tessellator token works out texture coordinates, or else a normal
#define DECLARATION_TESSELLATE_TEXCOORD 0x10000000

void __stdcall vertex_shader_read_declaration(VertexShader *shader,
                                              const unsigned int *declaration,
                                              int fixed)
{
    unsigned int offset = 0;
    unsigned int stream = 0;
    for (;;) {
        unsigned int token = *declaration++;
        switch (token & DECLARATION_TOKEN_KIND) {
        // @hack spelling: DECLARATION_TOKEN_NOP leaves by continue and default
        // has __assume(0), rather than break and no default
        case DECLARATION_TOKEN_NOP:
            continue;
        case DECLARATION_TOKEN_STREAM:
            stream = DECLARATION_STREAM(token);
            offset = 0;
            break;
        case DECLARATION_TOKEN_STREAM_DATA:
            if (token & DECLARATION_SKIP) {
                unsigned int count = DECLARATION_SKIP_COUNT(token);
                if (!(token & DECLARATION_SKIP_BYTES)) {
                    count *= 4;
                }
                offset += count;
            } else {
                unsigned int format = DECLARATION_TYPE(token);
                unsigned int input = DECLARATION_INPUT(token);
                shader->inputs[input].offset = offset;
                shader->inputs[input].stream = stream;
                shader->inputs[input].format = format;
                shader->inputs[input].source = VERTEX_SOURCE_STREAM;
                if (fixed) {
                    if (input >= VERTEX_INPUT_TEXCOORD0 &&
                        input <=
                            VERTEX_INPUT_TEXCOORD0 + D3DTSS_MAXSTAGES - 1) {
                        unsigned int coordinates = VERTEX_FORMAT_COUNT(format);
                        // a set has its type's count of coordinates, but for
                        // these two types
                        if (coordinates ==
                            VERTEX_FORMAT_COUNT(D3DVSDT_FLOAT2H)) {
                            coordinates = 4;
                        } else if (format == D3DVSDT_NORMPACKED3) {
                            coordinates = 3;
                        }
                        shader->texcoord_counts |=
                            coordinates
                            << ((input - VERTEX_INPUT_TEXCOORD0) * 8);
                    }
                    if (input == VERTEX_INPUT_DIFFUSE) {
                        shader->flags |= VERTEX_SHADER_DIFFUSE;
                    } else if (input == VERTEX_INPUT_SPECULAR) {
                        shader->flags |= VERTEX_SHADER_SPECULAR;
                    } else if (input == VERTEX_INPUT_BACK_DIFFUSE) {
                        shader->flags |= VERTEX_SHADER_BACK_DIFFUSE;
                    } else if (input == VERTEX_INPUT_BACK_SPECULAR) {
                        shader->flags |= VERTEX_SHADER_BACK_SPECULAR;
                    }
                }
                offset += vertex_type_counts[VERTEX_FORMAT_COUNT(format)] *
                          vertex_type_sizes[VERTEX_FORMAT_KIND(format)];
            }
            break;
        case DECLARATION_TOKEN_TESSELLATOR: {
            unsigned int input = DECLARATION_INPUT(token);
            shader->inputs[input].offset = 0;
            shader->inputs[input].stream = 0;
            shader->inputs[input].format = D3DVSDT_NONE;
            shader->inputs[input].source_input =
                DECLARATION_SOURCE_INPUT(token);
            if (token & DECLARATION_TESSELLATE_TEXCOORD) {
                shader->inputs[input].source = VERTEX_SOURCE_TEXCOORD;
            } else {
                shader->inputs[input].source = VERTEX_SOURCE_NORMAL;
            }
            break;
        }
        case DECLARATION_TOKEN_CONSTANTS:
            declaration +=
                DECLARATION_CONSTANT_COUNT(token) * VERTEX_CONSTANT_WORDS;
            break;
        case DECLARATION_TOKEN_END:
            return;
        default:
            __assume(0);
        }
    }
}
