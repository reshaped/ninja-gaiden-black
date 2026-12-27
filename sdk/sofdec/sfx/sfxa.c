// the SFXA library builds alpha tables for SFX using functions SFX supplies

#include <stddef.h>
#include <string.h>
#include "sofdec/sfx/sfx.h"
#include "sofdec/sfx/sfxa.h"

typedef struct SfxaLibrary {
    int handles_used; // nothing reads it
    int handles_max;
    SfxaHandle handles[SFXA_HANDLES];
} SfxaLibrary;

SfxaLibrary sfxa_library;

int sfxa_table_is_stale(SfxaHandle *sfxa)
{
    return sfxa->table_stale;
}

void sfxa_destroy_handle(SfxaHandle *sfxa)
{
    if (sfxa == NULL) {
        return;
    }
    sfxa->used = 0;
    sfxa_library.handles_used--;
}

void sfxa_make_ramp_table(SfxaHandle *sfxa, int frame, unsigned char *table)
{
    if (sfxa->table_func != NULL) {
        sfxa->table_func(sfxa->mode, sfxa->low, sfxa->high, table);
    }
    sfxa->table_stale = 0;
}

void sfxa_make_alpha3_table_a(SfxaHandle *sfxa, int frame, unsigned char *table)
{
    if (sfxa->alpha3_func_a != NULL) {
        sfxa->alpha3_func_a(table, sfxa->alpha_low, sfxa->alpha_mid,
                            sfxa->alpha_high);
    }
}

void sfxa_make_alpha3_table_b(SfxaHandle *sfxa, int frame, unsigned char *table)
{
    if (sfxa->alpha3_func_b != NULL) {
        sfxa->alpha3_func_b(table, sfxa->alpha_low, sfxa->alpha_mid,
                            sfxa->alpha_high);
    }
}

void sfxa_init_library(void)
{
    memset(&sfxa_library, 0, sizeof(sfxa_library));
    sfxa_library.handles_max = SFXA_HANDLES;
}

#define DEFAULT_RAMP_LOW 31
#define DEFAULT_RAMP_HIGH 100
#define DEFAULT_ALPHA_LOW 0
#define DEFAULT_ALPHA_MID 127
#define DEFAULT_ALPHA_HIGH 255

SfxaHandle *sfxa_create_handle(void)
{
    int i;
    for (i = 0; i < sfxa_library.handles_max; i++) {
        SfxaHandle *sfxa = &sfxa_library.handles[i];
        if (sfxa->used == 0) {
            sfxa->mode = SFXA_RAMP_UP;
            sfxa->low = DEFAULT_RAMP_LOW;
            sfxa->high = DEFAULT_RAMP_HIGH;
            sfxa->table_stale = 1;
            sfxa->alpha_low = DEFAULT_ALPHA_LOW;
            sfxa->alpha_mid = DEFAULT_ALPHA_MID;
            sfxa->alpha_high = DEFAULT_ALPHA_HIGH;
            sfxa_library.handles_used++;
            sfxa->used = 1;
            return sfxa;
        }
    }
    return NULL;
}

int sfxa_get_compo_mode(void *frm, const char *tag)
{
    return SFX_COMPO_OPAQUE;
}
