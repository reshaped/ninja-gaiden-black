// device state queries from the debug monitor

#include <d3d8types.h>
#include <string.h>
#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/resource.h"
#include "d3d8/section.h"
#include "d3d8/state.h"

// top byte holds the question kind: render state by number, stage state, or
// stage palette. a palette answer starts with its entry count
#define QUESTION_KIND 0xff000000
#define QUESTION_RENDER_STATE 0x89000000
#define QUESTION_STAGE_STATE 0x8a000000
#define QUESTION_PALETTE 0x8b000000
// a stage's state question holds the state in its low byte and the stage in
// the 16 bits above it. a palette question holds the stage in its low
// byte
#define QUESTION_STATE(id) ((id) & 0xff)
#define QUESTION_STAGE(id) (((id) >> 8) & 0xffff)
#define QUESTION_PALETTE_STAGE(id) ((id) & 0xff)

// the questions asked by their whole number
#define QUESTION_IDLE 0x87000001
#define QUESTION_FRONT_BUFFER 0x88000001
#define QUESTION_BACK_BUFFER 0x88000002
#define QUESTION_THIRD_BUFFER 0x88000003
#define QUESTION_DEPTH_BUFFER 0x88000004
#define QUESTION_TEXTURE0 0x88000005
#define QUESTION_TILE0 0x88000009
#define QUESTION_GAMMA_RAMP 0x88000011
#define QUESTION_PUT 0x88000012
#define QUESTION_RENDER_TARGET 0x88000013
#define QUESTION_14 0x88000014

// log2 of D3DPALETTE_256's entries. each size after it halves them
#define PALETTE_ENTRIES_LOG 8

long debug_state_query(unsigned int id, unsigned int *out)
{
    D3DDevice *device = D3D__pDevice;
    unsigned int kind = id & QUESTION_KIND;
    if (kind == QUESTION_RENDER_STATE) {
        // @bug memory: nothing bounds the state's number by D3DRS_MAX, as a
        // stage's question bounds its own. a larger number reads past
        // D3D__RenderState, and the call still returns 0
        *out = D3D__RenderState[id & ~QUESTION_KIND];
        return 0;
    }
    if (kind == QUESTION_STAGE_STATE) {
        unsigned int state = QUESTION_STATE(id);
        unsigned int stage = QUESTION_STAGE(id);
        if (stage < D3DTSS_MAXSTAGES && state < D3DTSS_MAX) {
            *out = D3D__TextureState[stage][state];
            return 0;
        }
        return E_INVALIDARG;
    }
    if (kind == QUESTION_PALETTE) {
        unsigned int stage = QUESTION_PALETTE_STAGE(id);
        if (stage < D3DTSS_MAXSTAGES) {
            D3DResource *palette = device->palettes[stage];
            if (palette) {
                int size =
                    palette->Common >> D3DPALETTE_COMMON_PALETTESIZE_SHIFT;
                // @hack redundant: a size <= 3 test rather than none, though a
                // two-bit value always passes it
                if (size <= 3) {
                    unsigned int count = 1 << (PALETTE_ENTRIES_LOG - size);
                    out[0] = count;
                    memcpy(out + 1, (void *)(palette->Data | PHYSICAL_MAP),
                           count * sizeof(D3DCOLOR));
                    return 0;
                }
            }
        }
        return E_INVALIDARG;
    }
    switch (id) {
    case QUESTION_IDLE:
        push_kick_off_until_idle(device);
        return 0;
    case QUESTION_FRONT_BUFFER:
        *out = (unsigned int)device->buffers[1];
        return 0;
    case QUESTION_BACK_BUFFER:
        *out = (unsigned int)device->buffers[0];
        return 0;
    case QUESTION_THIRD_BUFFER:
        *out = (unsigned int)device->buffers[2];
        return 0;
    case QUESTION_DEPTH_BUFFER:
        *out = (unsigned int)device->depth_buffer;
        return 0;
    case QUESTION_TEXTURE0:
    case QUESTION_TEXTURE0 + 1:
    case QUESTION_TEXTURE0 + 2:
    case QUESTION_TEXTURE0 + 3:
        *out = (unsigned int)device->textures[id - QUESTION_TEXTURE0];
        return 0;
    case QUESTION_TILE0:
    case QUESTION_TILE0 + 1:
    case QUESTION_TILE0 + 2:
    case QUESTION_TILE0 + 3:
    case QUESTION_TILE0 + 4:
    case QUESTION_TILE0 + 5:
    case QUESTION_TILE0 + 6:
    case QUESTION_TILE0 + 7:
        *(D3DTILE *)out = device->tiles[id - QUESTION_TILE0];
        return 0;
    case QUESTION_GAMMA_RAMP:
        *(D3DGAMMARAMP *)out = device->gpu.ramps[device->gpu.ramp];
        return 0;
    case QUESTION_PUT:
        *out = (unsigned int)device->put;
        return 0;
    case QUESTION_RENDER_TARGET:
        *out = (unsigned int)device->render_target;
        return 0;
    case QUESTION_14:
        *out = device->unk_1c1c;
        return 0;
    }
    return E_INVALIDARG;
}
