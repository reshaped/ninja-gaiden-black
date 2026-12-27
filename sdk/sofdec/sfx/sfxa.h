// the SFXA library uses functions from SFX to build alpha tables for
// SFX_COMPO_LUMA_KEY and the SFX_COMPO_ALPHA3 compositions. each SFX handle has
// an SFXA handle of its own
#ifndef SOFDEC_SFX_SFXA_H
#define SOFDEC_SFX_SFXA_H

#ifdef __cplusplus
extern "C" {
#endif

#define SFXA_HANDLES 8

// which way alpha runs as luma rises from low to high
#define SFXA_RAMP_UP 0 // or any mode but SFXA_RAMP_DOWN
#define SFXA_RAMP_DOWN 1

// fills table with a ramp of alpha by luma: sfx_make_ramp_table
typedef void (*SfxaTableFunc)(int mode, int low, int high,
                              unsigned char *table);
// fills table with an alpha for each of three bands of luma:
// sfx_make_alpha3_table_a or sfx_make_alpha3_table_b
typedef void (*SfxaAlphaFunc)(unsigned char *table, unsigned char low,
                              unsigned char mid, unsigned char high);

typedef struct SfxaHandle {
    int used;
    int table_stale; // 1 until sfxa_make_ramp_table first runs
    // the ramp: an SFXA_RAMP_ mode, and the luma it runs between
    int mode;
    int low;
    int high;
    // the alphas of the three bands
    unsigned char alpha_low;
    unsigned char alpha_mid;
    unsigned char alpha_high;
    // optional table generation callbacks
    SfxaTableFunc table_func;
    SfxaAlphaFunc alpha3_func_a;
    SfxaAlphaFunc alpha3_func_b;
} SfxaHandle;

// free every handle
void sfxa_init_library(void);
// return a free handle with the default ramp and alphas, or null when every one
// is in use. its makers are whatever its last user had
SfxaHandle *sfxa_create_handle(void);
void sfxa_destroy_handle(SfxaHandle *sfxa); // a null sfxa is ignored
int sfxa_table_is_stale(SfxaHandle *sfxa);

// fill table through one of sfxa's makers, or leave it alone where that is
// null. frame isn't read
void sfxa_make_ramp_table(SfxaHandle *sfxa, int frame, unsigned char *table);
void sfxa_make_alpha3_table_a(SfxaHandle *sfxa, int frame,
                              unsigned char *table);
void sfxa_make_alpha3_table_b(SfxaHandle *sfxa, int frame,
                              unsigned char *table);

// return SFX_COMPO_OPAQUE, whatever the frame. neither parameter is read
int sfxa_get_compo_mode(void *frm, const char *tag);

#ifdef __cplusplus
}
#endif

#endif
