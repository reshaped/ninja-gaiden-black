// a surface backed by one texture level

#include <d3d8.h>
#include "d3d8/section.h"

D3DSurface *__stdcall D3DTexture_GetSurfaceLevel2(D3DTexture *texture,
                                                  unsigned int level)
{
    return D3DTexture_GetSurfaceLevel2_inline(texture, level);
}
