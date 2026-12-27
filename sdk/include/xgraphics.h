// texture swizzling and texture headers for caller-owned memory
#ifndef XGRAPHICS_H
#define XGRAPHICS_H
#include <d3d8types.h>

// compute pixel indices in a swizzled texture. each mask selects the index bits
// for one coordinate. m_u, m_v and m_w spread each coordinate over the bits of
// its mask
class Swizzler
{
  public:
    unsigned int m_Width;
    unsigned int m_Height;
    unsigned int m_Depth;
    unsigned int m_MaskU;
    unsigned int m_MaskV;
    unsigned int m_MaskW;
    unsigned int m_u;
    unsigned int m_v;
    unsigned int m_w;

    Swizzler();
    // sides are rounded up to powers of 2
    void Init(unsigned int width, unsigned int height, unsigned int depth);
    // spread value over the bits of its mask, for SetU or SetV
    unsigned int SwizzleU(unsigned int value);
    unsigned int SwizzleV(unsigned int value);

    // IncU and IncV step a coordinate by one. Get2D gives the pixel's index
    void SetU(unsigned int value)
    {
        m_u = value;
    }
    void SetV(unsigned int value)
    {
        m_v = value;
    }
    unsigned int Get2D()
    {
        return m_u | m_v;
    }
    void IncU()
    {
        m_u = (m_u - m_MaskU) & m_MaskU;
    }
    void IncV()
    {
        m_v = (m_v - m_MaskV) & m_MaskV;
    }
};

// return bytes per pixel or zero for an unknown format, including DXT1.
// D3DFMT_YUY2 and D3DFMT_UYVY return 4 despite using 2 bytes per pixel
unsigned int XGBytesPerPixelFromFormat(unsigned int format);

// copy a rectangle from linear rows into a swizzled texture. null area selects
// the entire source. null point selects the upper left corner. width and height
// must be powers of two. pixel_bytes must be 1, 2 or 4. dest must be 16-byte
// aligned unless pixel_bytes is 1.
//
// use pitch = width * pixel_bytes or zero for the same layout. other pitches
// can corrupt whole blocks of 8 by 8 pixels (8 by 4 for 4-byte pixels).
// textures at most 2 pixels wide or 1 high copy from the start of source
// regardless of area or point
void __stdcall XGSwizzleRect(const void *source, unsigned int pitch,
                             const D3DRECT *area, void *dest,
                             unsigned int width, unsigned int height,
                             const POINT *point, unsigned int pixel_bytes);

#ifdef __cplusplus
extern "C" {
#endif
// set the texture Format and Size and return the pixel data size in bytes.
// format is unchecked.
//
// linear textures use one level and a pitch in multiples of 64 bytes or zero
// for the minimum pitch. other textures need power-of-two dimensions. zero
// levels requests all levels down to one pixel
unsigned int __stdcall
xg_texture_header_encode(unsigned int width, unsigned int height,
                         unsigned int depth, unsigned int levels,
                         unsigned int format, unsigned int pitch,
                         unsigned char volume, unsigned int *format_out,
                         unsigned int *size_out, unsigned char cube);
#ifdef __cplusplus
}
#endif

// make texture's header over the caller's pixels at data, a physical address,
// with one reference
inline void XGSetTextureHeader(unsigned int width, unsigned int height,
                               unsigned int levels, unsigned int format,
                               D3DTexture *texture, unsigned int data,
                               unsigned int pitch)
{
    xg_texture_header_encode(width, height, 1, levels, format, pitch, 0,
                             &texture->Format, &texture->Size, 0);
    texture->Common = D3DCOMMON_TYPE_TEXTURE | 1;
    texture->Lock = 0;
    texture->Data = data;
}

// make surface's header over the caller's pixels at data, a physical address,
// with one reference
inline void XGSetSurfaceHeader(unsigned int width, unsigned int height,
                               unsigned int format, D3DSurface *surface,
                               unsigned int data, unsigned int pitch)
{
    xg_texture_header_encode(width, height, 1, 1, format, pitch, 0,
                             &surface->Format, &surface->Size, 0);
    surface->Common = D3DCOMMON_TYPE_SURFACE | 1;
    surface->Lock = 0;
    surface->Data = data;
    surface->Parent = 0;
}

#endif
