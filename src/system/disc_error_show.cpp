#include <xbox.h>
#include "system/disc_error.h"
#include "system/main.h"

void disc_error_show(void)
{
    disc_error_load();
    frames_run(disc_error_draw, 1);
    // unreachable since disc_error_draw always returns 1
    XPhysicalFree(disc_error_memory);
    disc_error_texture = 0;
    disc_error_palette = 0;
}
