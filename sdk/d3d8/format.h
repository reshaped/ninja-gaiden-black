// pixel formats and storage layouts for textures and surfaces
#ifndef D3D8_FORMAT_H
#define D3D8_FORMAT_H
#include <d3d8types.h>

// a compressed format's blocks, of 4x4 pixels
#define COMPRESSED_BLOCK_SIDE_LOG 2
#define DXT1_BLOCK_BYTES 8
#define DXT3_DXT5_BLOCK_BYTES 16

#define FORMAT_CODES 72 // no code past 0x41 is a format

// each D3DFORMAT's FORMAT_ bits, or 0 for a code that is no format
extern unsigned char format_info[FORMAT_CODES];

#define FORMAT_SWIZZLED 0x1
#define FORMAT_LINEAR 0x2
#define FORMAT_PIXEL_BITS 0x3c // a field: the bits a pixel takes, 4 to 32
#define FORMAT_DEPTH 0x40 // a depth buffer may have it
#define FORMAT_TARGET 0x80 // a render target may have it

// return the index of value's lowest set bit. value must not be 0
unsigned int __fastcall lowest_set_bit(unsigned int value);
// return the D3DFMT_LIN_ twin of D3DFMT_A8R8G8B8, D3DFMT_X8R8G8B8,
// D3DFMT_R5G6B5, D3DFMT_X1R5G5B5, D3DFMT_A1R5G5B5 or a swizzled depth format.
// any other comes back as it is, even D3DFMT_L8, which has a twin
unsigned int format_linear(unsigned int format);
// return the smallest tile pitch in bytes that fits width pixels of format. if
// no tile pitch fits, round the row size up to a multiple of 64 bytes
unsigned int __stdcall tile_pitch(unsigned int format, unsigned int width);
// return NV097_SET_SURFACE_FORMAT's word for target and depth. target must have
// a render target's format. a null depth counts as D3DFMT_D24S8 beside a target
// of 32 bits a pixel, and as D3DFMT_D16 beside any other
unsigned int surface_format_word(D3DSurface *target, D3DSurface *depth);
#define SURFACE_FORMAT_PITCH 0x100 // the target is stored in rows
#define SURFACE_FORMAT_SWIZZLE 0x200
// set *max to the largest value a depth buffer of surface's format holds.
// surface must have a depth format
void depth_format_max(const D3DSurface *surface, float *max);
#define DEPTH_D16_MAX 0xffff
#define DEPTH_D24_MAX 0xffffff
#define DEPTH_F16_MAX 511.9375
#define DEPTH_F24_MAX 1e30

// return the bytes of a row of surface, or of a row of blocks for a compressed
// one. a compressed surface must be 4 pixels wide at least
unsigned int surface_pitch(D3DSurface *surface);
// in the next four functions, a level's side is 1 pixel at least, and a
// compressed level is one block at least. a compressed level's pitch is the
// bytes of a row of blocks. a texture stored in rows has one level and one
// face, whatever level and face say

// return the bytes of one slice of texture's level 0
unsigned int texture_slice_bytes(D3DTexture *texture);
// set the outputs to the sides of texture's level in pixels, and to the bytes
// of a row and of a slice
void __stdcall texture_level_size(D3DTexture *texture, unsigned int level,
                                  unsigned int *width_out,
                                  unsigned int *height_out,
                                  unsigned int *depth_out,
                                  unsigned int *pitch_out,
                                  unsigned int *slice_out);
// describe a mip level or a surface at level zero. Size counts bytes per slice.
// only level zero reports Usage. if the texture shares the device back buffer,
// MultiSampleType comes from the device. the device must already exist
void texture_level_describe(D3DTexture *texture, unsigned int level,
                            D3DSURFACE_DESC *description);
// return the CPU address of the requested face and mip level in *data_out. the
// remaining outputs give the row and slice sizes in bytes and the Format and
// Size words for a surface at that level. a surface uses face 0 and level 0
void __stdcall texture_level_layout(D3DTexture *texture, unsigned int face,
                                    unsigned int level, unsigned int *data_out,
                                    unsigned int *pitch_out,
                                    unsigned int *slice_out,
                                    unsigned int *format_out,
                                    unsigned int *size_out);
// encode a texture's Format and Size words, and return the bytes its pixels
// take. cube and volume are flags.
//
// a swizzled or compressed format needs sides that are powers of 2. levels is 0
// for every level down to 1 pixel a side. pitch is ignored.
//
// any other format is stored in rows. pitch is a multiple of 64, or 0 for the
// least that holds a row. the bytes returned are those of one slice of one
// level of one face
unsigned int __stdcall texture_header_encode(
    unsigned int width, unsigned int height, unsigned int depth,
    unsigned int levels, unsigned int format, unsigned int pitch, int cube,
    int volume, unsigned int *format_out, unsigned int *size_out);
// fill surface's header over data, a physical address, with one reference and
// no parent. pitch is as texture_header_encode takes it
void __stdcall surface_header_set(unsigned int width, unsigned int height,
                                  unsigned int format, D3DSurface *surface,
                                  unsigned int data, unsigned int pitch);

inline unsigned int larger(unsigned int a, unsigned int b)
{
    return a > b ? a : b;
}

// @hack spelling: result set in the switch's case and returned after the
// switch, rather than returned from the case
inline bool format_is_compressed(int format)
{
    bool result = false;
    switch (format) {
    case D3DFMT_DXT1:
    case D3DFMT_DXT3:
    case D3DFMT_DXT5:
        result = true;
    }
    return result;
}

#endif
