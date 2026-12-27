// build a surface header over caller-owned memory

#include <d3d8types.h>
#include "d3d8/format.h"
#include "d3d8/section.h"

void __stdcall surface_header_set(unsigned int width, unsigned int height,
                                  unsigned int format, D3DSurface *surface,
                                  unsigned int data, unsigned int pitch)
{
    texture_header_encode(width, height, 1, 1, format, pitch, 0, 0,
                          &surface->Format, &surface->Size);
    surface->Common = D3DCOMMON_TYPE_SURFACE | 1;
    surface->Lock = 0;
    surface->Data = data;
    surface->Parent = 0;
}
