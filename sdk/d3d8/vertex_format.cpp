// shader selection for flexible vertex formats and vertex stream bindings

#include <d3d8.h>
#include <d3d8types.h>
#include "d3d8/device.h"
#include "d3d8/resource.h"
#include "d3d8/section.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"

// from bit 16 up, two bits a set: the code of its count of coordinates
#define FVF_TEXCOORD_CODES_SHIFT 16

// the count of a set's coordinates, by its two bits
unsigned int fvf_texcoord_counts[4] = {
#include "d3d8/vertex_format/fvf_texcoord_counts.inc"
};

VertexStream vertex_streams[VERTEX_STREAMS];

void vertex_shader_from_fvf(VertexShader *shader, unsigned int fvf)
{
    shader->flags = 0;
    shader->texcoord_counts = 0;
    for (int i = 0; i < VERTEX_INPUTS; i++) {
        shader->inputs[i].format = D3DVSDT_NONE;
    }
    unsigned int position = fvf & D3DFVF_POSITION_MASK;
    unsigned int offset = 0;
    if (position == D3DFVF_XYZRHW) {
        shader->flags |= VERTEX_SHADER_PRETRANSFORMED;
        shader->inputs[VERTEX_INPUT_POSITION].format = VERTEX_FORMAT_FLOATS(4);
        offset = 4 * sizeof(float);
    } else if (position != 0) {
        shader->inputs[VERTEX_INPUT_POSITION].format = VERTEX_FORMAT_FLOATS(3);
        offset = 3 * sizeof(float);
        if (position >= D3DFVF_XYZB1) {
            unsigned int weights = (position - D3DFVF_XYZB1) / 2 + 1;
            shader->inputs[VERTEX_INPUT_WEIGHTS].offset = 3 * sizeof(float);
            shader->inputs[VERTEX_INPUT_WEIGHTS].format =
                VERTEX_FORMAT_FLOATS(weights);
            offset = 3 * sizeof(float) + weights * sizeof(float);
        }
    }
    if (fvf & D3DFVF_NORMAL) {
        shader->inputs[VERTEX_INPUT_NORMAL].offset = offset;
        shader->inputs[VERTEX_INPUT_NORMAL].format = VERTEX_FORMAT_FLOATS(3);
        offset += 3 * sizeof(float);
    }
    if (fvf & D3DFVF_DIFFUSE) {
        shader->inputs[VERTEX_INPUT_DIFFUSE].offset = offset;
        shader->inputs[VERTEX_INPUT_DIFFUSE].format = D3DVSDT_D3DCOLOR;
        shader->flags |= VERTEX_SHADER_DIFFUSE;
        offset += sizeof(D3DCOLOR);
    }
    if (fvf & D3DFVF_SPECULAR) {
        shader->inputs[VERTEX_INPUT_SPECULAR].offset = offset;
        shader->inputs[VERTEX_INPUT_SPECULAR].format = D3DVSDT_D3DCOLOR;
        shader->flags |= VERTEX_SHADER_SPECULAR;
        offset += sizeof(D3DCOLOR);
    }
    unsigned int sets = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
    unsigned int codes = fvf >> FVF_TEXCOORD_CODES_SHIFT;
    for (unsigned int i = 0; i < sets; i++) {
        unsigned int coordinates = fvf_texcoord_counts[codes & 3];
        shader->inputs[VERTEX_INPUT_TEXCOORD0 + i].offset = offset;
        shader->inputs[VERTEX_INPUT_TEXCOORD0 + i].format =
            VERTEX_FORMAT_FLOATS(coordinates);
        shader->texcoord_counts |= coordinates << (i * 8);
        offset += coordinates * sizeof(float);
        codes >>= 2;
    }
}

// a stream's stride goes to the chip with its inputs' formats, so a new
// stride marks them as well as the addresses
void __stdcall D3DDevice_SetStreamSource(unsigned int index,
                                         D3DResource *buffer,
                                         unsigned int stride)
{
    D3DDevice *device = D3D__pDevice;
    if (buffer) {
        buffer->Common += D3DCOMMON_INTREFCOUNT_1;
    }
    if (vertex_streams[index].buffer) {
        vertex_streams[index].buffer->Lock = device->time;
        resource_internal_release(vertex_streams[index].buffer);
    }
    // @hack spelling: both branches repeat the buffer and stride assignments
    if (stride == vertex_streams[index].stride) {
        vertex_streams[index].buffer = buffer;
        vertex_streams[index].stride = stride;
        D3D__DirtyFlags |= DIRTY_VERTEX_ADDRESSES;
    } else {
        vertex_streams[index].buffer = buffer;
        vertex_streams[index].stride = stride;
        D3D__DirtyFlags |= DIRTY_STREAMS;
    }
}
