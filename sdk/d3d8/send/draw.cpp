// each draw sends pending state changes and vertex inputs before the vertices

#include <d3d8types.h>
#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/send.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"

// the bits dirty_state_send leaves set
#define DIRTY_KEPT (DIRTY_STREAMS | DIRTY_INPUTS_HELD | DIRTY_TRANSFORMS_HELD)

// methods for input 0. each subsequent input adds 4 bytes to the offset
#define NV097_SET_VERTEX_DATA_ARRAY_OFFSET 0x1720
// pack the stream stride above the VertexInput format at
// VERTEX_ARRAY_STRIDE_SHIFT. draws from memory use a zero stride
#define NV097_SET_VERTEX_DATA_ARRAY_FORMAT 0x1760
#define VERTEX_ARRAY_STRIDE_SHIFT 8

void dirty_state_send()
{
    unsigned int dirty = D3D__DirtyFlags;
    D3DDevice *device = D3D__pDevice;
    if (dirty & DIRTY_POINTS) {
        point_states_send(device);
    }
    // combiners_send goes first, as it can mark the texture modes and stages
    if (dirty & DIRTY_COMBINERS) {
        dirty = combiners_send(device, dirty);
    }
    if (dirty & DIRTY_TEXTURE_MODES) {
        texture_modes_send(device);
    }
    if (dirty & DIRTY_STAGES) {
        stage_states_send(device, dirty);
    }
    if (dirty & DIRTY_FOG) {
        fog_send(device);
    }
    if (dirty & DIRTY_TEXTURE_TRANSFORMS) {
        texture_transforms_send(device);
    }
    if (dirty & (DIRTY_LIGHTING | DIRTY_LIGHT_SLOTS)) {
        lighting_send(device, dirty);
    }
    if (dirty & DIRTY_TRANSFORMS) {
        transforms_send(device, dirty);
    }
    D3D__DirtyFlags = dirty & DIRTY_KEPT;
}

void __stdcall stream_draw_prepare(D3DDevice *device, unsigned int base)
{
    unsigned int dirty = D3D__DirtyFlags;
    D3D__DirtyFlags = dirty & ~(DIRTY_VERTEX_FORMAT | DIRTY_VERTEX_ADDRESSES);
    if (dirty & ~DIRTY_KEPT) {
        dirty_state_send();
    }
    if (dirty & DIRTY_INPUTS_HELD) {
        return;
    }
    if (!(dirty & DIRTY_VERTEX_ADDRESSES) && device->base_vertex == base) {
        return;
    }
    device->base_vertex = base;
    VertexShader *shader = device->vertex_shader;
    const unsigned char *map =
        &vertex_input_maps[shader->flags & VERTEX_SHADER_PROGRAM ? VERTEX_INPUTS
                                                                 : 0];
    PushWord *put = push_begin(device);
    if (dirty & DIRTY_VERTEX_FORMAT) {
        *put++ =
            PUSH_COMMAND(NV097_SET_VERTEX_DATA_ARRAY_FORMAT, VERTEX_INPUTS);
        for (unsigned int i = 0; i < VERTEX_INPUTS; i++) {
            unsigned int input = map[i];
            *put++ = (vertex_streams[shader->inputs[input].stream].stride
                      << VERTEX_ARRAY_STRIDE_SHIFT) +
                     shader->inputs[input].format;
        }
    }
    // @hack spelling: the loop appears twice, with a separate base == 0 path. a
    // single loop can add stride times base
    if (base == 0) {
        for (unsigned int i = 0; i < VERTEX_INPUTS; i++) {
            unsigned int input = map[i];
            if (shader->inputs[input].format != D3DVSDT_NONE) {
                VertexStream *stream =
                    &vertex_streams[shader->inputs[input].stream];
                if (stream->buffer) {
                    put = command_write(
                        put,
                        PUSH_COMMAND(NV097_SET_VERTEX_DATA_ARRAY_OFFSET, 1) +
                            i * sizeof(PushWord),
                        stream->buffer->Data + shader->inputs[input].offset +
                            stream->offset);
                }
            }
        }
    } else {
        for (unsigned int i = 0; i < VERTEX_INPUTS; i++) {
            unsigned int input = map[i];
            if (shader->inputs[input].format != D3DVSDT_NONE) {
                VertexStream *stream =
                    &vertex_streams[shader->inputs[input].stream];
                if (stream->buffer) {
                    put = command_write(
                        put,
                        PUSH_COMMAND(NV097_SET_VERTEX_DATA_ARRAY_OFFSET, 1) +
                            i * sizeof(PushWord),
                        stream->stride * base + stream->buffer->Data +
                            shader->inputs[input].offset + stream->offset);
                }
            }
        }
    }
    device->put = put;
}

void memory_draw_prepare(D3DDevice *device)
{
    unsigned int dirty = D3D__DirtyFlags;
    if (dirty & ~DIRTY_KEPT) {
        dirty_state_send();
        dirty = D3D__DirtyFlags;
    }
    if (!(dirty & DIRTY_VERTEX_LAYOUT)) {
        return;
    }
    D3D__DirtyFlags = (dirty & ~DIRTY_VERTEX_LAYOUT) | DIRTY_VERTEX_FORMAT |
                      DIRTY_VERTEX_ADDRESSES;
    VertexShader *shader = device->vertex_shader;
    const unsigned char *map =
        &vertex_input_maps[shader->flags & VERTEX_SHADER_PROGRAM ? VERTEX_INPUTS
                                                                 : 0];
    unsigned int runs = 0;
    unsigned int words = 0;
    unsigned int end = 0;
    unsigned int start;
    PushWord *put = push_begin(device);
    *put++ = PUSH_COMMAND(NV097_SET_VERTEX_DATA_ARRAY_FORMAT, VERTEX_INPUTS);
    for (unsigned int i = 0; i < VERTEX_INPUTS; i++) {
        unsigned int input = map[i];
        unsigned int format = shader->inputs[input].format;
        *put++ = format;
        if (format != D3DVSDT_NONE) {
            unsigned int bytes =
                vertex_type_counts[VERTEX_FORMAT_COUNT(format)] *
                vertex_type_sizes[VERTEX_FORMAT_KIND(format)];
            unsigned int input_words = (bytes + 3) / 4;
            unsigned int offset = shader->inputs[input].offset;
            if (runs == 0) {
                start = offset;
                device->copies[0].words = input_words;
                runs = 1;
            } else {
                int skip = offset - end;
                if (skip == 0) {
                    device->copies[runs - 1].words += input_words;
                } else {
                    device->copies[runs - 1].skip = skip;
                    device->copies[runs].words = input_words;
                    runs++;
                }
            }
            words += input_words;
            end = offset + input_words * 4;
        }
    }
    device->vertex_words = words;
    device->copy_count = runs;
    device->put = put;
    device->vertex_start = start;
    device->last_skip = start - end;
}
