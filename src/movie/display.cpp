
#include <d3d8.h>
#include <d3d8types.h>
#include <string.h>
#include <xbox.h>
#include <xgraphics.h>
#include "d3d8/format.h"
#include "d3d8/resource.h"
#ifdef NGB_ARM64
#include "graphics_memory.h"
#include "model_bindings.h"
#endif
#include "movie/player.h"
#include "render/vertex.h"
#include "save/system_save.h"
#include "system/main.h"

void movie_quad_place(ScreenVertex *quad);

void display_use_soft_filter(void)
{
    D3DDevice_SetFlickerFilter(0);
    D3DDevice_SetSoftDisplayFilter(1);
}

void display_use_flicker_filter(void)
{
    D3DDevice_SetFlickerFilter(5);
    D3DDevice_SetSoftDisplayFilter(0);
}

// @hack spelling: write out XGSetTextureHeader to store Data before Common and
// Lock, rather than calling it with data & PHYSICAL_MASK
static inline void
XGSetTextureHeader_physical(unsigned int width, unsigned int height,
                            unsigned int levels, unsigned int format,
                            D3DTexture *texture, unsigned int data,
                            unsigned int pitch)
{
    xg_texture_header_encode(width, height, 1, levels, format, pitch, 0,
                             &texture->Format, &texture->Size, 0);
    // @hack redundant: the if handles a masked address of 0 separately and
    // stores 0 for it. texture->Data = data & PHYSICAL_MASK covers both cases
    unsigned int physical = data & PHYSICAL_MASK;
    if (physical == 0) {
        data = 0;
    } else {
        data = physical;
    }
    texture->Data = data;
    texture->Common = D3DCOMMON_TYPE_TEXTURE | 1;
    texture->Lock = 0;
}

#define TEXEL_BYTES 4

#ifdef NGB_ARM64
// the texture's Data is the offset into a caller-owned file block
FileAddress movie_texture_bases[MOVIE_TEXTURES];
#endif

int movie_textures_init(FileAddress first, FileAddress second)
{
#ifdef NGB_ARM64
    ngb::check_movie_surfaces(first, second,
                              MOVIE_WIDTH * MOVIE_HEIGHT * TEXEL_BYTES);
#endif
    movie_texture_index = 0;
    movie_quad_place(movie_quad);
    FileAddress buffers[MOVIE_TEXTURES] = {first, second};
    FileAddress *buffer = buffers;
    D3DTexture *texture = movie_textures;
    for (int i = 0; i < MOVIE_TEXTURES; i++, buffer++, texture++) {
#ifdef NGB_ARM64
        movie_texture_bases[i] = *buffer;
        ngb::model_bytes_replaced((void *)*buffer,
                                  MOVIE_WIDTH * MOVIE_HEIGHT * TEXEL_BYTES);
        XGSetTextureHeader_physical(MOVIE_WIDTH, MOVIE_HEIGHT, 1,
                                    D3DFMT_LIN_A8R8G8B8, texture, 0,
                                    MOVIE_WIDTH * TEXEL_BYTES);
#else
        XGSetTextureHeader_physical(MOVIE_WIDTH, MOVIE_HEIGHT, 1,
                                    D3DFMT_LIN_A8R8G8B8, texture, *buffer,
                                    MOVIE_WIDTH * TEXEL_BYTES);
#endif
        D3DResource_BlockUntilNotBusy(texture);
        unsigned int data, pitch, slice, format, size;
        texture_level_layout(texture, 0, 0, &data, &pitch, &slice, &format,
                             &size);
#ifdef NGB_ARM64
        char *row = (char *)(*buffer + (data & ~PHYSICAL_MAP));
#else
        char *row = (char *)data;
#endif
        for (int y = 0; y < MOVIE_HEIGHT; y++) {
            memset(row, 0, pitch);
            row += pitch;
        }
    }
    return 1;
}

// preserve a 4:3 picture inside a widescreen frame
#define NARROW_WIDTH 540.0F

void movie_quad_place(ScreenVertex *quad)
{
    float left, top, width, height;
    if (0 != (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN)) {
        if (movie_display_mode == MOVIE_DISPLAY_SCALED) {
            width = screen_width_scale * MOVIE_WIDTH;
        } else {
            width = NARROW_WIDTH;
        }
        height = width * (MOVIE_HEIGHT / NARROW_WIDTH);
        left = (MOVIE_WIDTH - width) * 0.5F;
        top = (MOVIE_HEIGHT - height) * 0.5F;
    } else {
        left = top = 0.0F;
        width = MOVIE_WIDTH;
        height = MOVIE_HEIGHT;
    }
    // pixels are centred on whole coordinates, so edges are half a pixel off
    quad[0].position.x = left - 0.5F;
    quad[0].position.y = top - 0.5F;
    quad[0].position.z = 1.0F;
    quad[0].position.w = 1.0F;
    quad[1].position.x = left + width - 0.5F;
    quad[1].position.y = top - 0.5F;
    quad[1].position.z = 1.0F;
    quad[1].position.w = 1.0F;
    quad[2].position.x = left - 0.5F;
    quad[2].position.y = top + height - 0.5F;
    quad[2].position.z = 1.0F;
    quad[2].position.w = 1.0F;
    quad[3].position.x = left + width - 0.5F;
    quad[3].position.y = top + height - 0.5F;
    quad[3].position.z = 1.0F;
    quad[3].position.w = 1.0F;
}
