// D3DDevice_PersistDisplay copies the front buffer into contiguous memory

#include <d3d8types.h>
#include <xboxkrnl.h>
#include "d3d8/format.h"
#include "d3d8/resource.h"
#include "d3d8/section.h"

// the block's pixels start SURFACE_PIXELS bytes in, after the record
#define SURFACE_PIXELS 0x40
// the block's alignment. SURFACE_PIXELS keeps the pixels aligned to it too
#define SURFACE_ALIGNMENT 0x40
// the highest physical address the block may take
#define SURFACE_HIGHEST 0x7ffffff
#define SURFACE_PROTECT (PAGE_READWRITE | PAGE_WRITECOMBINE)

D3DSurface *__stdcall surface_create_contiguous(unsigned int width,
                                                unsigned int height,
                                                unsigned int format)
{
    unsigned int format_word, size_word;
    unsigned int bytes = texture_header_encode(width, height, 1, 1, format, 0,
                                               0, 0, &format_word, &size_word);
    D3DSurface *surface = (D3DSurface *)MmAllocateContiguousMemoryEx(
        bytes + SURFACE_PIXELS, 0, SURFACE_HIGHEST, SURFACE_ALIGNMENT,
        SURFACE_PROTECT);
    if (!surface) {
        return 0;
    }
    surface->Data =
        (unsigned int)((char *)surface + SURFACE_PIXELS) & PHYSICAL_MASK;
    surface->Common = D3DSURFACE_OWNSMEMORY | D3DCOMMON_D3DCREATED |
                      D3DCOMMON_TYPE_SURFACE | 1;
    surface->Format = format_word;
    surface->Size = size_word;
    surface->Parent = 0;
    surface->Lock = 0;
    return surface;
}
