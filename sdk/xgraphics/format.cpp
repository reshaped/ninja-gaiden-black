// bytes per pixel by format

#include <xgraphics.h>
#include "xgraphics/section.h"

unsigned int XGBytesPerPixelFromFormat(unsigned int format)
{
    switch (format) {
    case D3DFMT_A8R8G8B8:
    case D3DFMT_X8R8G8B8:
    case D3DFMT_LIN_A8R8G8B8:
    case D3DFMT_LIN_X8R8G8B8:
    // @bug logic: these two get 4 bytes a pixel here, not xg_format_info's 2
    case D3DFMT_YUY2:
    case D3DFMT_UYVY:
    case D3DFMT_D24S8:
    case D3DFMT_F24S8:
    case D3DFMT_LIN_D24S8:
    case D3DFMT_LIN_F24S8:
    case D3DFMT_V16U16:
    case D3DFMT_A8B8G8R8:
    case D3DFMT_B8G8R8A8:
    case D3DFMT_R8G8B8A8:
    case D3DFMT_LIN_A8B8G8R8:
    case D3DFMT_LIN_B8G8R8A8:
    case D3DFMT_LIN_R8G8B8A8:
        return 4;
    case D3DFMT_A1R5G5B5:
    case D3DFMT_X1R5G5B5:
    case D3DFMT_A4R4G4B4:
    case D3DFMT_R5G6B5:
    case D3DFMT_LIN_A1R5G5B5:
    case D3DFMT_LIN_R5G6B5:
    case D3DFMT_LIN_R8B8:
    case D3DFMT_LIN_G8B8:
    case D3DFMT_A8L8:
    case D3DFMT_LIN_X1R5G5B5:
    case D3DFMT_LIN_A4R4G4B4:
    case D3DFMT_LIN_A8L8:
    case D3DFMT_R6G5B5:
    case D3DFMT_G8B8:
    case D3DFMT_R8B8:
    case D3DFMT_D16:
    case D3DFMT_F16:
    case D3DFMT_LIN_D16:
    case D3DFMT_LIN_F16:
    case D3DFMT_L16:
    case D3DFMT_LIN_L16:
    case D3DFMT_LIN_R6G5B5:
    case D3DFMT_R5G5B5A1:
    case D3DFMT_R4G4B4A4:
    case D3DFMT_LIN_R5G5B5A1:
    case D3DFMT_LIN_R4G4B4A4:
        return 2;
    case D3DFMT_L8:
    case D3DFMT_AL8:
    case D3DFMT_P8:
    case D3DFMT_DXT3:
    case D3DFMT_DXT5:
    case D3DFMT_LIN_L8:
    case D3DFMT_A8:
    case D3DFMT_LIN_AL8:
    case D3DFMT_LIN_A8:
        return 1;
    }
    return 0;
}
