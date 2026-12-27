#include "render/color.h"
#include "render/graphics.h"

void clear_color_set(const float *color)
{
    clear_color = color_pack(color);
}
