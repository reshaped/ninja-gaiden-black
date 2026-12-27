// hardware tile setup and removal

#include <d3d8.h>
#include <d3d8types.h>
#include <string.h>
#include "d3d8/device.h"
#include "d3d8/gpu/gpu.h"
#include "d3d8/section.h"

void D3DDevice_SetTile(unsigned int index, const D3DTILE *tile)
{
    D3DDevice *device = D3D__pDevice;
    if (tile && tile->pMemory) {
        D3DTILE copy = *tile;
        if (!(copy.Flags & D3DTILE_FLAGS_ZCOMPRESS)) {
            copy.ZOffset = 0;
            copy.ZStartTag = 0;
        }
        device->tiles[index] = copy;
        gpu_tile_set(&device->gpu, index,
                     (unsigned int)copy.pMemory & PHYSICAL_MASK, copy.Size,
                     copy.Pitch, copy.Flags, copy.ZStartTag, copy.ZOffset);
    } else {
        gpu_tile_clear(&device->gpu, index, device->tiles[index].ZOffset);
        memset(&device->tiles[index], 0, sizeof(D3DTILE));
    }
}
