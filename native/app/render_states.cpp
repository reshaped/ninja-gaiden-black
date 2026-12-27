// The SDK's render states, with its tables from the disc.
#include <d3d8.h>
#include "d3d8/state.h"

const unsigned int D3DSIMPLERENDERSTATEENCODE[D3DRS_SIMPLE_MAX] = {
#include "d3d8/device/D3DSIMPLERENDERSTATEENCODE.inc"
};
const unsigned int
    D3DDIRTYFROMRENDERSTATE[D3DRS_DEFERRED_MAX - D3DRS_SIMPLE_MAX] = {
#include "d3d8/device/D3DDIRTYFROMRENDERSTATE.inc"
};
unsigned int D3D__RenderState[D3DRS_MAX];
unsigned int D3D__DirtyFlags;
