// Direct3D draws a texture over an entire surface using temporary render state

#include <d3d8.h>
#include <d3d8types.h>
#include "d3d8/device.h"
#include "d3d8/own_draw.h"
#include "d3d8/section.h"
#include "d3d8/state.h"

void __stdcall texture_draw(D3DSurface *target, D3DTexture *texture,
                            float scale)
{
    D3DDevice *device = D3D__pDevice;
    SavedDrawState saved;
    own_targets_save(device);
    D3DDevice_SetRenderTarget(target, 0);
    D3DDevice_SetTexture(0, texture);
    own_states_save(&saved);
    own_states_set();
    float scale_x = device->target_scale_x;
    float scale_y = device->target_scale_y;
    unsigned int filter = D3D__TextureState[0][D3DTSS_MINFILTER];
    device->target_scale_x = scale;
    device->target_scale_y = scale;
    // save the filter for own_triangle_draw to inspect without sending it yet
    D3D__TextureState[0][D3DTSS_MINFILTER] = D3DTEXF_GAUSSIANCUBIC;
    own_triangle_draw(device);
    device->target_scale_x = scale_x;
    device->target_scale_y = scale_y;
    D3D__TextureState[0][D3DTSS_MINFILTER] = filter;
    own_states_restore(&saved);
    own_targets_restore(device);
}
