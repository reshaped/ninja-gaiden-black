// the image banks. their loads by index are in ui/draw_list.cpp

#include <d3d8.h>
#include <d3d8types.h>
#ifdef NGB_ARM64
#include <stdio.h>
#include <stdlib.h>
#endif
#include "file/loaded.h"
#include "game/mode.h"
#include "render/xpr.h"
#ifdef NGB_ARM64
#include "system/task.h"
#endif
#include "ui/image_bank.h"

PalettedTexture paletted_textures[PALETTED_TEXTURES];

Image *image_find(int number)
{
    if (number < 0) {
        return 0;
    }
    for (int i = 0; i < IMAGE_BANKS; i++) {
        ImageBank *bank = &image_banks[i];
        if (bank->loaded && bank->first_image <= (unsigned short)number &&
            bank->first_image + bank->image_count > (unsigned short)number) {
            return &bank->images[number - bank->first_image];
        }
    }
    return 0;
}

#ifdef NGB_ARM64
unsigned int *image_bank_palette(const D3DResource *palette)
{
    for (int i = 0; i < IMAGE_BANKS; i++) {
        const ImageBank *bank = &image_banks[i];
        if (!bank->loaded || (const void *)palette < (const void *)bank->file ||
            (const void *)palette >= bank->data) {
            continue;
        }
        unsigned int bytes =
            (256 >> (palette->Common >> D3DPALETTE_COMMON_PALETTESIZE_SHIFT)) *
            sizeof(unsigned int);
        unsigned int held = bank->file->dwTotalSize - bank->file->dwHeaderSize;
        if (bytes > held || palette->Data > held - bytes) {
            break;
        }
        return (unsigned int *)((char *)bank->data + palette->Data);
    }
    fprintf(stderr, "task %d palette %p outside every image bank\n",
            task_current, (const void *)palette);
    abort();
}
#endif

void image_banks_release_unused(void)
{
    if (game_mode_running == MODE_MISSION_PLAY) {
        for (int i = 0; i < IMAGE_BANKS; i++) {
            ImageBank *bank = &image_banks[i];
            if (bank->in_use == 0 &&
                bank->file >=
                    (XPR_HEADER *)loaded_files[LOADED_SHARED_FILES].data &&
                bank->file <
                    (XPR_HEADER *)loaded_files[LOADED_COMMON_MOTIONS].data) {
                image_bank_release(bank);
            }
        }
    } else {
        for (int i = 0; i < IMAGE_BANKS; i++) {
            ImageBank *bank = &image_banks[i];
            if (bank->in_use == 0) {
                image_bank_release(bank);
            }
        }
    }
}

void __stdcall image_bank_release(ImageBank *bank)
{
    D3DDevice_SetPalette(0, 0);
    Image *image = bank->images;
    if (image) {
        for (int i = 0; i < bank->image_count; i++, image++) {
            image->texture -= bank->first_texture;
        }
    }
    bank->images_numbered = 0;
    bank->first_resource = 0;
    bank->data = 0;
    bank->loaded = 0;
    bank->in_use = 0;
    bank->file = 0;
    bank->images = 0;
    int index = bank->first_texture;
    for (int i = 0; i < bank->texture_count; i++, index++) {
        if (index >= PALETTED_TEXTURES) {
            break;
        }
        paletted_textures[index].texture = 0;
        paletted_textures[index].palette = 0;
    }
}

int __stdcall image_bank_load(ImageBank *bank, XPR_HEADER *header,
                              PalettedTexture *textures, int *count,
                              int texture_count)
{
    if (bank->loaded) {
        return 0;
    }
    XprReader reader;
    xpr_register(&reader, header);
    if (!reader.valid) {
        return 1;
    }
    bank->file = header;
    unsigned int *block = xpr_reader_next_block(&reader);
    if (!block) {
        return 1;
    }
    Image *image = (Image *)((char *)block + XPR_BLOCK_HEAD_SIZE);
    bank->images = image;
    if (!bank->images_numbered) {
        for (int i = 0; i < bank->image_count; i++, image++) {
            image->texture += bank->first_texture;
        }
        bank->images_numbered = 1;
    }
    XPR_HEADER *file_header = bank->file;
    D3DResource *resource = xpr_reader_next(&reader);
    bank->first_resource = resource;
    bank->data = (char *)file_header + file_header->dwHeaderSize;
    int i;
    for (i = 0; i < texture_count; i++) {
        if ((resource->Common & D3DCOMMON_TYPE_MASK) !=
            D3DCOMMON_TYPE_TEXTURE) {
            image_bank_release(bank);
            return 1;
        }
        textures[i].texture = resource;
        resource = (D3DResource *)((char *)resource +
                                   xpr_resource_header_size(resource));
        if ((resource->Common & D3DCOMMON_TYPE_MASK) !=
            D3DCOMMON_TYPE_PALETTE) {
            textures[i].palette = 0;
        } else {
            textures[i].palette = resource;
            resource = (D3DResource *)((char *)resource +
                                       xpr_resource_header_size(resource));
        }
    }
    *count = i;
    bank->loaded = 1;
    return 0;
}
