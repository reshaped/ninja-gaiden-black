// pixel formats, their linear equivalents and tile pitch

#include "d3d8/format.h"
#include "d3d8/section.h"

// the pitches in bytes a D3DTILE may have, least first
#define TILE_PITCHES 26
unsigned int tile_pitches[TILE_PITCHES] = {
#include "d3d8/format/linear/tile_pitches.inc"
};

unsigned char format_info[FORMAT_CODES] = {
#include "d3d8/format/linear/format_info.inc"
};

unsigned int format_linear(unsigned int format)
{
    switch (format) {
    case D3DFMT_A8R8G8B8:
        return D3DFMT_LIN_A8R8G8B8;
    case D3DFMT_X8R8G8B8:
        return D3DFMT_LIN_X8R8G8B8;
    case D3DFMT_R5G6B5:
        return D3DFMT_LIN_R5G6B5;
    case D3DFMT_X1R5G5B5:
        return D3DFMT_LIN_X1R5G5B5;
    case D3DFMT_A1R5G5B5:
        return D3DFMT_LIN_A1R5G5B5;
    case D3DFMT_D16:
        return D3DFMT_LIN_D16;
    case D3DFMT_D24S8:
        return D3DFMT_LIN_D24S8;
    case D3DFMT_F16:
        return D3DFMT_LIN_F16;
    case D3DFMT_F24S8:
        return D3DFMT_LIN_F24S8;
    default:
        return format;
    }
}

unsigned int __stdcall tile_pitch(unsigned int format, unsigned int width)
{
    unsigned int pitch =
        ((format_info[format] & FORMAT_PIXEL_BITS) * width / 8 +
         D3DTEXTURE_PITCH_ALIGNMENT - 1) &
        ~(D3DTEXTURE_PITCH_ALIGNMENT - 1);
    for (unsigned int i = 0; i < TILE_PITCHES; i++) {
        if (pitch <= tile_pitches[i]) {
            return tile_pitches[i];
        }
    }
    return pitch;
}
