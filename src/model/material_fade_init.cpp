#include "model/material_fade.h"

void material_fades_init(MaterialFade *memory, unsigned int size)
{
    unsigned int count = size / sizeof(MaterialFade);
    material_fades = memory;
    material_fade_capacity = count;
    material_fade_count = 0;
    MaterialFade *fade = memory;
    while (count--) {
        fade->curve = MATERIAL_FADE_FREE;
        fade++;
    }
}
