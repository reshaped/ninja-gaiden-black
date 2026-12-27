// picture conversion and the source of metadata for SFX
#ifndef SOFDEC_MWSFD_SFX_H
#define SOFDEC_MWSFD_SFX_H
#include <cri_mwsfd.h>
#include <sj.h>

#ifdef __cplusplus
extern "C" {
#endif

struct MwsfdHandle;
struct SfxFrame;
struct SfxHandle;

// set SFX up, and have it report its errors through mwsfd_error
void mwsfsfx_init(void);
// error callback for SFX and LSC. message is a format string, so % starts a
// format directive
void mwsfd_forward_error(void *object, const char *message);

// the bytes of work mwsfsfx_create needs. nothing reads height
int mwsfsfx_work_size(int width, int height);
// make an SFX handle in work. it returns null when work is too small or every
// handle is in use
struct SfxHandle *mwsfsfx_create(unsigned char *work, int size, int width,
                                 int height);
void mwsfsfx_destroy(struct SfxHandle *sfx);
// set the composition of ply's SFX handle, an SFX_COMPO_. it lasts until
// mwsfsfx_set_picture sets it again from ply's compo_mode
void mwsfsfx_set_compo_mode(struct MwsfdHandle *ply, int mode);
// describe a picture to SFX in *sfx_frame, and set the SFX handle to compose it
// as ply's compo_mode says, or as its movie's header does for SFX_COMPO_AUTO
void mwsfsfx_set_picture(struct MwsfdHandle *ply, MwsfdFrmObj *frame,
                         struct SfxFrame *sfx_frame);

// SFD copies SFX data and subtitles into a ring only for SFX_COMPO_AUTO and
// SFX_COMPO_UPPER_HALF. ring operations do nothing in other modes

// return 1 for a player that needs the ring, else 0
int mwsfsfx_uses_addinf(MwsfdCrePrm *cprm);
// create a ring over ply->addinf_buffer. return null if no ring is needed. on
// creation failure, destroy ply and return null
SJ_OBJ *mwsfsfx_create_addinf_sj(struct MwsfdHandle *ply);
void mwsfsfx_destroy_addinf_sj(struct MwsfdHandle *ply);
// have SFD copy the information into the ring. it returns 0, or -1 when SFD
// refuses. a movie of MWSFD_FTYPE_MPV carries none, and is left alone
int mwsfsfx_attach_addinf_sj(struct MwsfdHandle *ply);
// empty the ring
void mwsfsfx_reset_addinf_sj(struct MwsfdHandle *ply);
// forget what was read of the information
void mwsfsfx_reset_addinf(struct MwsfdHandle *ply);
// point ply->additional_info into the ring and pass the SFX block to SFX. once
// found, the data stays in place and SFD stops copying until
// mwsfsfx_attach_addinf_sj runs again
void mwsfsfx_update_addinf(struct MwsfdHandle *ply);

#ifdef __cplusplus
}
#endif

#endif
