// texture and palette bindings by stage

#include <d3d8.h>
#include <d3d8types.h>
#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/resource.h"
#include "d3d8/section.h"
#include "d3d8/state.h"

// methods for stage 0, with TEXTURE_STAGE_STRIDE bytes between stages
#define NV097_SET_TEXTURE_OFFSET 0x1b00
#define NV097_SET_TEXTURE_CONTROL0 0x1b0c
#define NV097_SET_TEXTURE_CONTROL1 0x1b10
#define NV097_SET_TEXTURE_IMAGE_RECT 0x1b1c
#define NV097_SET_TEXTURE_PALETTE 0x1b20

void __stdcall D3DDevice_SetTexture(unsigned int stage, D3DTexture *texture)
{
    D3DDevice *device = D3D__pDevice;
    D3DResource *old = device->textures[stage];
    if (old) {
        old->Lock = device->time;
        resource_internal_release(old);
    }
    device->textures[stage] = texture;
    if (!texture) {
        PushWord *put = push_begin(device);
        device->put =
            command_write(put,
                          PUSH_COMMAND(NV097_SET_TEXTURE_CONTROL0, 1) +
                              stage * TEXTURE_STAGE_STRIDE,
                          0);
        device->stage_formats[stage] = STAGE_FORMAT_NONE;
        D3D__DirtyFlags |= DIRTY_TEXTURE_MODES | DIRTY_COMBINERS;
        return;
    }
    texture->Common += D3DCOMMON_INTREFCOUNT_1;
    PushWord *put = push_begin(device);
    put = command_write_two(put,
                            PUSH_COMMAND(NV097_SET_TEXTURE_OFFSET, 2) +
                                stage * TEXTURE_STAGE_STRIDE,
                            texture->Data, texture->Format);
    // @hack spelling: each size part rereads texture->Size and masks before
    // shifting, and the two commands go out word by word. one local, shifts
    // alone and command_write could replace all this
    if (texture->Size) { // the texture is stored in rows
        unsigned int width = (texture->Size & D3DSIZE_WIDTH_MASK) + 1;
        unsigned int height =
            ((texture->Size & D3DSIZE_HEIGHT_MASK) >> D3DSIZE_HEIGHT_SHIFT) + 1;
        unsigned int pitch =
            (((texture->Size & D3DSIZE_PITCH_MASK) >> D3DSIZE_PITCH_SHIFT) +
             1) *
            D3DTEXTURE_PITCH_ALIGNMENT;
        put[0] = PUSH_COMMAND(NV097_SET_TEXTURE_CONTROL1, 1) +
                 stage * TEXTURE_STAGE_STRIDE;
        put[1] = pitch << 16;
        put[2] = PUSH_COMMAND(NV097_SET_TEXTURE_IMAGE_RECT, 1) +
                 stage * TEXTURE_STAGE_STRIDE;
        put[3] = width << 16 | height;
        put += 4;
    }
    unsigned int format = texture->Format;
    unsigned int stage_format = format & STAGE_FORMAT_BITS;
    // @bug logic: the format is compared before STAGE_FORMAT_CODE_BIT5 is
    // cleared from it. for a format code from 0x20 to 0x3f it then never
    // equals the stage's, and each set of such a texture marks
    // DIRTY_TEXTURE_MODES again
    if (device->stage_formats[stage] != stage_format) {
        if (stage_format & STAGE_FORMAT_CODE_BIT5) {
            stage_format &= ~STAGE_FORMAT_CODE_BIT5;
            unsigned int code = format & D3DFORMAT_FORMAT_MASK;
            if (code >= D3DFMT_D24S8 << D3DFORMAT_FORMAT_SHIFT &&
                code <= D3DFMT_LIN_F16 << D3DFORMAT_FORMAT_SHIFT) {
                stage_format |= STAGE_FORMAT_DEPTH;
            }
        }
        device->stage_formats[stage] = stage_format;
        D3D__DirtyFlags |= DIRTY_TEXTURE_MODES;
        if (!old) {
            put = command_write(put,
                                PUSH_COMMAND(NV097_SET_TEXTURE_CONTROL0, 1) +
                                    stage * TEXTURE_STAGE_STRIDE,
                                device->stage_controls[stage]);
            D3D__DirtyFlags |= DIRTY_COMBINERS;
        }
    }
    device->put = put;
}

// copy bits 28 to 31 of palette->Common to bits 0 to 3 of the chip word. bits 2
// and 3 of that word encode the palette size
void __stdcall D3DDevice_SetPalette(unsigned int stage, D3DResource *palette)
{
    D3DDevice *device = D3D__pDevice;
    // @hack spelling: each use of the old palette rereads it from the device,
    // and the code reads the top bits of Common before push_begin. a local
    // could hold the old palette, and the bits could be read in the store
    if (device->palettes[stage]) {
        device->palettes[stage]->Lock = device->time;
        resource_internal_release(device->palettes[stage]);
    }
    device->palettes[stage] = palette;
    if (palette) {
        palette->Common += D3DCOMMON_INTREFCOUNT_1;
        unsigned int common_top = palette->Common >> 28;
        PushWord *put = push_begin(device);
        device->put = command_write(put,
                                    PUSH_COMMAND(NV097_SET_TEXTURE_PALETTE, 1) +
                                        stage * TEXTURE_STAGE_STRIDE,
                                    palette->Data | common_top);
    }
}
