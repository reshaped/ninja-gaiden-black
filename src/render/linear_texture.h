// linear texture dimensions for a view of the frame buffer
#ifndef RENDER_LINEAR_TEXTURE_H
#define RENDER_LINEAR_TEXTURE_H
#include <xgraphics.h>

// a width in pixels, rounded up to a multiple of 64
inline unsigned int width_rounded(unsigned int width)
{
    return (width / 64 + (0 != width % 64)) * 64;
}
// the bytes from row to row, for a width in pixels. format is a D3DFORMAT
inline unsigned int linear_pitch(unsigned int format, unsigned int width)
{
    return XGBytesPerPixelFromFormat(format) * width_rounded(width);
}

#endif
