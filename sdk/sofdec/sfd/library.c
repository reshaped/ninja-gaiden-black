// SFD startup, shared lock and error handling. the MPEG-1 header code tables go
// unused in this build

#include <sj.h>
#include "adx/svm.h"
#include "sofdec/sfd/clock.h"
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/header.h"
#include "sofdec/sfd/library.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/sfd/stream.h"
#include "sofdec/sfd/track.h"
#include "sofdec/uty.h"

#define MPEG_AUDIO_LAYER_CODES 4

// SFD version and build date. the string after the first null names the
// compiler and SDK
const char sfd_version_text[77] = {
#include "sofdec/sfd/library/sfd_version_text.inc"
};

// frame rate in SFD_FPS_UNIT, indexed by the sequence header's frame rate code.
// forbidden code 0 maps to 0
const int sfd_mpeg_frame_rates[SFD_FRAME_RATE_CODES] = {
#include "sofdec/sfd/library/sfd_mpeg_frame_rates.inc"
};

#define MPEG_AUDIO_MODES 4

// channel count by 2-bit audio mode
const int sfd_mpeg_audio_channels[MPEG_AUDIO_MODES] = {
#include "sofdec/sfd/library/sfd_mpeg_audio_channels.inc"
};

#define MPEG_AUDIO_SAMPLE_RATE_CODES 4

// samples per second by 2-bit frequency code. the reserved code maps to 0
const int sfd_mpeg_audio_sample_rates[MPEG_AUDIO_SAMPLE_RATE_CODES] = {
#include "sofdec/sfd/library/sfd_mpeg_audio_sample_rates.inc"
};

#define MPEG_AUDIO_BIT_RATE_CODES 16

// kilobits per second by 2-bit layer code and 4-bit rate index. the reserved
// layer and the free and forbidden rate indices map to -1
const int sfd_mpeg_audio_bit_rates[MPEG_AUDIO_LAYER_CODES]
                                  [MPEG_AUDIO_BIT_RATE_CODES] = {
#include "sofdec/sfd/library/sfd_mpeg_audio_bit_rates.inc"
};

// samples per frame by layer code. the reserved layer maps to -1
const int sfd_mpeg_audio_frame_samples[MPEG_AUDIO_LAYER_CODES] = {
#include "sofdec/sfd/library/sfd_mpeg_audio_frame_samples.inc"
};

// this build never reads sfd_version or sfd_handle_size
const char *sfd_version = 0;

SfdLibrary SFLIB_libwork;

int sfd_handle_size;

SfdHandle *sfd_current;

void SFLIB_LockCs(int *state)
{
    SVM_Lock();
}

void SFLIB_UnlockCs(int *state)
{
    SVM_Unlock();
}

int sfd_is_version_compatible(const char *version, int handle_size)
{
    return handle_size == SFD_HANDLE_SIZE;
}

__inline void SFLIB_InitErrInf(SfdErrorInfo *error)
{
    error->func = 0;
    error->object = 0;
    error->code = 0;
    error->fault_count = 0;
    error->recover_count = 0;
}

__inline int SFLIB_CheckHn(SfdHandle *sfd)
{
    if (sfd == 0) {
        return -1;
    }
    if (sfd->stat == SFD_STAT_FREE) {
        return -1;
    }
    sfd_current = sfd;
    return 0;
}

static __inline void sfd_error_report(SfdErrorInfo *error, int code)
{
    if (error->code == 0) {
        error->code = code;
    }
    if (error->func != 0) {
        error->func(error->object, code);
    }
}

__inline int SFLIB_SetErr(SfdHandle *sfd, int code)
{
    if (code == 0) {
        return 0;
    }
    if (sfd == 0) {
        sfd_error_report(&SFLIB_libwork.error, code);
    } else {
        sfd_error_report(&sfd->error, code);
        if (sfd->stat > 0) {
            sfd->stat = -sfd->stat;
        }
    }
    return code;
}

#define SFD_ERR_SET_ERR_FN ((int)0xff000101)

int SFD_SetErrFn(SfdHandle *sfd, SfdErrorFunc func, void *object)
{
    if (sfd == 0) {
        SFLIB_libwork.error.func = func;
        SFLIB_libwork.error.object = object;
        return 0;
    }
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_SET_ERR_FN);
    }
    sfd->error.func = func;
    sfd->error.object = object;
    return 0;
}

static int sfd_lib_init(SfdInitParam *prm)
{
    int i;
    UTY_MemsetDword(&SFLIB_libwork, 0, sizeof(SFLIB_libwork) / sizeof(int));
    UTY_MemcpyByte(SFLIB_libwork.conds, SFPLY_cond_dfl,
                   sizeof(SFLIB_libwork.conds));
    SFLIB_libwork.prm = *prm;
    // @hack redundant: UTY_MemsetDword already cleared unk_198 and error
    SFLIB_libwork.unk_198 = 0;
    SFLIB_InitErrInf(&SFLIB_libwork.error);
    SFTIM_Init(&SFLIB_libwork.clock, prm->vhz_x1000);
    SFBUF_Init(&SFLIB_libwork.buffer_work);
    // @hack redundant: UTY_MemsetDword already cleared resetting, adxt_kept and
    // the handle list
    SFLIB_libwork.resetting = 0;
    SFLIB_libwork.adxt_kept = 0;
    for (i = 0; i < SFD_HANDLES; i++) {
        SFLIB_libwork.handles[i] = 0;
    }
    return SFTRN_Init(SFLIB_libwork.tracks, prm->tracks);
}

int SFD_Init(SfdInitParam *prm)
{
    int result;
    sfd_handle_size = sizeof(SfdHandle);
    sfd_version = sfd_version_text;
    SJRBF_Init();
    result = sfd_lib_init(prm);
    if (result != 0) {
        return result;
    }
    SFPLY_Init();
    SFHDS_Init();
    return 0;
}
