#include "math/float_word.h"
#include "render/color.h"

unsigned int color_pack(const float *color)
{
    return ((unsigned int)FLOAT_WORD(color[3]) << 24) |
           (((unsigned int)FLOAT_WORD(color[0]) & 0xff) << 16) |
           (((unsigned int)FLOAT_WORD(color[1]) & 0xff) << 8) |
           ((unsigned int)FLOAT_WORD(color[2]) & 0xff);
}
