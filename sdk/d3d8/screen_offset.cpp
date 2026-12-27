// screen position adjustment in pixels

#include <d3d8.h>
#include "d3d8/render_target.h"
#include "d3d8/section.h"

void __stdcall D3DDevice_SetScreenSpaceOffset(float x, float y)
{
    D3DDevice_SetScreenSpaceOffset_inline(x, y);
}
