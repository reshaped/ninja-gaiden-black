// the image banks: files of images (render/xpr.h). every image has a number,
// and each bank holds a fixed range of them
#ifndef UI_IMAGE_BANK_H
#define UI_IMAGE_BANK_H

struct D3DResource;
struct XPR_HEADER;

#define IMAGE_BANKS 618
#define PALETTED_TEXTURES 1302

// play's images, which lie at LOADED_SHARED_FILES (file/loaded.h). a screen
// that covers play loads its own images in their place
#define PLAY_IMAGES_BANK 3
#define PLAY_IMAGES_FILE 0x647

// a rectangle of a texture
struct Image {
    float u0; // its corners on the texture, 0 to 1
    float v0;
    float u1;
    float v1;
    // index into the bank's textures before loading and paletted_textures
    // afterward
    int texture;
    unsigned short width; // the whole texture's, in texels
    unsigned short height;
};

struct PalettedTexture {
    D3DResource *texture; // null while its bank isn't loaded
    D3DResource *palette; // or null
};

struct ImageBank {
    int unk_0;
    D3DResource *first_resource; // nothing reads it
    void *data; // its resources' data. only NGB_ARM64 code reads it
    int loaded;
    int images_numbered; // 1 once Image.texture counts in paletted_textures
    int in_use; // 1 to keep image_banks_release_unused from releasing it
    XPR_HEADER *file;
    Image *images; // in the file
    int file_id; // the number of its file. nothing reads it
    int first_texture; // its first entry of paletted_textures
    int texture_count;
    unsigned int first_image; // the number of its first image
    int image_count;
};

extern ImageBank image_banks[IMAGE_BANKS];
extern PalettedTexture paletted_textures[PALETTED_TEXTURES];

// the bank at index, or null past the last
inline ImageBank *image_bank(unsigned int index)
{
    if (index >= IMAGE_BANKS) {
        return 0;
    }
    return &image_banks[index];
}
// the texture at index, or null past the last
inline PalettedTexture *paletted_texture(unsigned int index)
{
    if (index >= PALETTED_TEXTURES) {
        return 0;
    }
    return &paletted_textures[index];
}

// the image of number, or null where no loaded bank has it
Image *image_find(int number);

// keep the file at header in memory until the bank is released. pass the bank's
// entries in paletted_textures and its texture count. return 0 and set *count
// to texture_count on success or 1 on failure. a loaded bank returns 0 without
// touching *count
int __stdcall image_bank_load(ImageBank *bank, XPR_HEADER *header,
                              PalettedTexture *textures, int *count,
                              int texture_count);
// load the bank into its assigned entries in paletted_textures. return 1 once
// loaded or 0 on failure
int image_bank_load_index(unsigned int index, XPR_HEADER *header);
// release bank. its file must be in memory. it clears stage 0's palette too
void __stdcall image_bank_release(ImageBank *bank);
// release the bank at index. it returns 0 for an index past the last
int image_bank_release_index(unsigned int index);
// release every bank whose in_use is 0. in MODE_MISSION_PLAY it releases only
// those whose files lie at LOADED_SHARED_FILES
void image_banks_release_unused(void);

// set palette entry index for this image. its texture must have a palette. pass
// color as for color_pack (render/color.h). wait until the GPU has finished
// using the palette. return 0 without changing it for an unloaded image or
// out-of-range index
int image_palette_set(int number, unsigned char index, const float *color);

#ifdef NGB_ARM64
// the entries of a loaded bank's palette. its Data stays an offset into the
// bank's data (render/xpr.cpp), where the renderer reads the same entries for
// every draw. a palette outside every loaded bank stops the game
unsigned int *image_bank_palette(const D3DResource *palette);
#endif

#endif
