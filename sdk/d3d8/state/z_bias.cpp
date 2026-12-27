// D3DRS_ZBIAS controls polygon offset

#include "d3d8/section.h"
#include "d3d8/state.h"
#include "math/float.h"

void __stdcall D3DDevice_SetRenderState_ZBias(unsigned int value)
{
    unsigned int enable = value != 0;
    float bias = -(float)value;
    float scale = bias * 0.25F;
    D3DDevice_SetRenderState(D3DRS_POLYGONOFFSETZSLOPESCALE, float_bits(scale));
    D3DDevice_SetRenderState(D3DRS_POLYGONOFFSETZOFFSET, float_bits(bias));
    D3DDevice_SetRenderState(D3DRS_POINTOFFSETENABLE, enable);
    D3DDevice_SetRenderState(D3DRS_WIREFRAMEOFFSETENABLE, enable);
    D3DDevice_SetRenderState(D3DRS_SOLIDOFFSETENABLE, enable);
    D3D__RenderState[D3DRS_ZBIAS] = value;
}
