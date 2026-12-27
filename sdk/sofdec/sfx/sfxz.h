// the SFXZ library builds a depth table for a picture, indexed by luma over the
// range in the movie's SFX information. each SFX handle has an SFXZ handle of
// its own, but no composition uses the table
#ifndef SOFDEC_SFX_SFXZ_H
#define SOFDEC_SFX_SFXZ_H

#ifdef __cplusplus
extern "C" {
#endif

#define SFXZ_HANDLES 8

typedef struct SfxzHandle SfxzHandle;

// free every handle
void sfxz_init_library(void);
// return a free handle, or null when every one is in use. it keeps its last
// user's information until sfxz_set_inf
SfxzHandle *sfxz_create_handle(void);
void sfxz_destroy_handle(SfxzHandle *sfxz); // a null sfxz is ignored
// give sfxz its block of the SFX information, or null for none. data must stay
// in place while sfxz makes tables
void sfxz_set_inf(SfxzHandle *sfxz, unsigned char *data, int size);
// store a 24-bit depth in the high bits of each of the first 256 words, indexed
// by luma. table needs 0xd00 bytes including scratch space.
//
// the caller must ensure a record exists for frame. this build leaves the near
// and far planes at zero, giving every luma the same depth
void sfxz_make_table(SfxzHandle *sfxz, int frame, void *table);

#ifdef __cplusplus
}
#endif

#endif
