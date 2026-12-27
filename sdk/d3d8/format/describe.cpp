// only level zero reports render target or depth stencil usage

#include <d3d8.h>
#include <d3d8types.h>
#include "d3d8/device.h"
#include "d3d8/format.h"
#include "d3d8/section.h"

void texture_level_describe(D3DTexture *texture, unsigned int level,
                            D3DSURFACE_DESC *description)
{
    description->Format =
        (texture->Format & D3DFORMAT_FORMAT_MASK) >> D3DFORMAT_FORMAT_SHIFT;
    description->Type = D3DResource_GetType(texture);
    description->Usage = 0;
    if (level == 0) {
        unsigned char info =
            format_info[(texture->Format & D3DFORMAT_FORMAT_MASK) >>
                        D3DFORMAT_FORMAT_SHIFT];
        if (info & FORMAT_TARGET) {
            description->Usage = D3DUSAGE_RENDERTARGET;
        } else if (info & FORMAT_DEPTH) {
            description->Usage = D3DUSAGE_DEPTHSTENCIL;
        }
    }
    D3DDevice *device = D3D__pDevice;
    if (texture->Data == device->buffers[0]->Data) {
        description->MultiSampleType = device->multisample;
    } else {
        description->MultiSampleType = D3DMULTISAMPLE_NONE;
    }
    // @hack spelling: copy the sides and slice through locals into description
    // instead of passing &description->Width, &description->Height and
    // &description->Size
    unsigned int width, height, depth, pitch, slice;
    texture_level_size(texture, level, &width, &height, &depth, &pitch, &slice);
    description->Width = width;
    description->Height = height;
    description->Size = slice;
}
