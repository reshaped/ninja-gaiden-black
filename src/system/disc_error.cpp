#include <d3d8types.h>
#include <string.h>
#include <xbox.h>
#include "d3d8/resource.h"
#include "game/boot.h"
#include "render/color.h"
#include "render/vertex.h"
#include "render/xpr.h"
#include "screen/screen.h"
#include "system/disc_error.h"
#include "system/disc_error/values.inc"

#define DISC_ERROR_IMAGE_SIZE 0x4800 // XPR size in bytes

// screen coordinates in pixels, texture coordinates in [0, 1]
static inline void quad_set(QuadVertex *quad, float left, float top,
                            float right, float bottom, float u0, float v0,
                            float u1, float v1)
{
    quad[0].x = left;
    quad[1].x = right;
    quad[2].x = left;
    quad[3].x = right;
    quad[0].y = top;
    quad[1].y = top;
    quad[2].y = bottom;
    quad[3].y = bottom;
    quad[0].z = 0.0F;
    quad[1].z = 0.0F;
    quad[2].z = 0.0F;
    quad[3].z = 0.0F;
    quad[0].w = 1.0F;
    quad[1].w = 1.0F;
    quad[2].w = 1.0F;
    quad[3].w = 1.0F;
    quad[0].color = OPAQUE_WHITE;
    quad[1].color = OPAQUE_WHITE;
    quad[2].color = OPAQUE_WHITE;
    quad[3].color = OPAQUE_WHITE;
    quad[0].u = u0;
    quad[0].v = v0;
    quad[1].u = u1;
    quad[1].v = v0;
    quad[2].u = u0;
    quad[2].v = v1;
    quad[3].u = u1;
    quad[3].v = v1;
}

int disc_error_language = DISC_ERROR_LANGUAGE_INITIAL;

char disc_error_image[DISC_ERROR_IMAGE_SIZE] = {
#include "system/disc_error/disc_error_image.inc"
};

QuadVertex disc_error_quad_japanese[4];

D3DTexture *disc_error_texture;

D3DResource *disc_error_palette;

void *disc_error_memory;

QuadVertex disc_error_quad_whole[4]; // unused

QuadVertex disc_error_quad_english[4];

// the top half is English and the bottom half is Japanese.
// subtract half a pixel because integer coordinates lie at pixel centers
#define QUAD_WIDTH 512
#define QUAD_HEIGHT 128
#define SCREEN_WIDTH 720
#define SCREEN_HEIGHT 480
#define QUAD_LEFT ((SCREEN_WIDTH - QUAD_WIDTH) / 2 - 0.5F)
#define QUAD_TOP ((SCREEN_HEIGHT - QUAD_HEIGHT) / 2 - 0.5F)
#define HALF_TOP ((SCREEN_HEIGHT - QUAD_HEIGHT / 2) / 2 - 0.5F)

int disc_error_load(void)
{
    disc_error_memory =
        XMemAllocDefault(DISC_ERROR_IMAGE_SIZE,
                         D3D_ALLOC(1, 0, 12, XALLOC_MEMPROTECT_WRITECOMBINE));
    // @bug memory: if allocation fails, memcpy writes through a null pointer
    memcpy(disc_error_memory, disc_error_image, DISC_ERROR_IMAGE_SIZE);
    XPhysicalProtect(disc_error_memory, DISC_ERROR_IMAGE_SIZE, PAGE_READWRITE);
    XQueryMemoryProtect(disc_error_memory);
    XprReader file;
    xpr_register(&file, (XPR_HEADER *)disc_error_memory);
    if (!file.valid) {
        return 1;
    }
    D3DResource *texture = xpr_reader_next(&file);
    if ((texture->Common & D3DCOMMON_TYPE_MASK) != D3DCOMMON_TYPE_TEXTURE) {
        return 1;
    }
    disc_error_texture = (D3DTexture *)texture;
    D3DResource *palette =
        (D3DResource *)((char *)texture + xpr_resource_header_size(texture));
    if ((palette->Common & D3DCOMMON_TYPE_MASK) == D3DCOMMON_TYPE_PALETTE) {
        disc_error_palette = palette;
    } else {
        disc_error_palette = 0;
    }
    quad_set(disc_error_quad_whole, QUAD_LEFT, QUAD_TOP, QUAD_LEFT + QUAD_WIDTH,
             QUAD_TOP + QUAD_HEIGHT, 0.0F, 0.0F, 1.0F, 1.0F);
    quad_set(disc_error_quad_english, QUAD_LEFT, HALF_TOP,
             QUAD_LEFT + QUAD_WIDTH, HALF_TOP + QUAD_HEIGHT / 2, 0.001F, 0.0F,
             0.999F, 0.499F);
    quad_set(disc_error_quad_japanese, QUAD_LEFT, HALF_TOP,
             QUAD_LEFT + QUAD_WIDTH, HALF_TOP + QUAD_HEIGHT / 2, 0.001F, 0.499F,
             0.999F, 0.999F);
    if (screen_flags) {
        screen_effects_clear();
    }
    return 0;
}

int disc_error_draw(int frame)
{
    if (disc_error_language < 0) {
        if (XGetGameRegion() != XC_GAME_REGION_JAPAN) {
            screen_quad_draw(disc_error_texture, disc_error_quad_english);
        } else {
            screen_quad_draw(disc_error_texture, disc_error_quad_japanese);
        }
    } else if (disc_error_language != LANGUAGE_JAPANESE) {
        screen_quad_draw(disc_error_texture, disc_error_quad_english);
    } else {
        screen_quad_draw(disc_error_texture, disc_error_quad_japanese);
    }
    return 1;
}
