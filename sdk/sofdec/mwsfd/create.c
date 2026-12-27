// Sofdec player creation, buffer allocation, input selection, SFX conversion
// and teardown

#include <cri_lsc.h>
#include <cri_mwsfd.h>
#include <limits.h>
#include <sj.h>
#include <string.h>
#include "adx/adxstm.h"
#include "sofdec/mps/mps.h"
#include "sofdec/mwsfd/create.h"
#include "sofdec/mwsfd/frame.h"
#include "sofdec/mwsfd/handle.h"
#include "sofdec/mwsfd/library.h"
#include "sofdec/mwsfd/mwstm.h"
#include "sofdec/mwsfd/server.h"
#include "sofdec/mwsfd/sfx.h"
#include "sofdec/mwsfd/sound.h"
#include "sofdec/mpv/mpv.h"
#include "sofdec/sfd/audio.h"
#include "sofdec/sfd/clock.h"
#include "sofdec/sfd/condition.h"
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/sfd/stream.h"
#include "sofdec/sfd/track.h"
#include "sofdec/sfd/video.h"
#include "sofdec/sfx/convert.h"
#include "sofdec/sfx/sfx.h"
#include "sofdec/mwsfd/create/text.inc"

#define RING_ALIGNMENT 0x40 // read ring alignment in bytes
// fixed buffer sizes in bytes. cprm determines the sizes of the read ring,
// video stream and frames
#define AUDIO_STREAM_SIZE 0x5dcc
#define ADXT_RING_SIZE 0x5f0c // the decoded audio
#define ADXT_WORK_SIZE 0x81c0
#define USER_DATA_SIZE 0x800 // the pictures' user data, in blocks
#define USER_BLOCK_SIZE 0x40
#define HANDLE_WORK_SIZE 0x4000 // the SFD handle
#define UNREAD_SIZE 0x700 // nothing reads it
#define FILE_NAME_SIZE 0x100
#define ADDINF_BUFFER_SIZE 0x20000 // the additional information's ring

// the pictures decoded before a movie starts
#define PREP_FRAMES 4
// a vertical blank, in the units of SFD_COND_DISPLAY_DELAY
#define VSYNC_TICKS 1000

typedef struct MwsfcreBufferParam {
    SfdVideoParam video;
    SfdAudioParam audio;
    int sector_size; // a read may extend one sector past the ring
} MwsfcreBufferParam;

__declspec(noinline) static void mwsfcre_picture_size(MwsfdCrePrm *cprm,
                                                      int *width, int *height,
                                                      int *chroma_width,
                                                      int *chroma_height);

static int mwsfcre_check_cprm(MwsfdCrePrm *cprm)
{
    int ok = 1;
    if (cprm->buffmt != 0 && cprm->buffmt != SFD_BUFFER_PLANAR) {
        mwsfd_error(BUFFMT_REFUSED_TEXT);
        ok = 0;
    }
    if (cprm->nfrm_pool_wk > MWSFD_FRAME_POOL_MAX) {
        mwsfd_error(FRAME_POOL_TOO_LARGE_TEXT);
        return 0;
    }
    return ok;
}

static void *mwsfcre_take_work(MwsfdHandle *ply, int size)
{
    void *block;
    if (ply->work_used + size > ply->work_size) {
        block = NULL;
    } else {
        block = ply->work_next;
        ply->work_next += size;
        ply->work_used += size;
    }
    return block;
}

static int mwsfcre_has_audio(int ftype)
{
    return ftype < MWSFD_FTYPE_MPV || ftype > MWSFD_FTYPE_SILENT_SFD;
}

// return -1 if cprm has no work buffer and either allocator callback is
// missing, else 0
static int mwsfcre_check_malloc(MwsfdCrePrm *cprm)
{
    MwsfdLibrary *library = mwsfd_get_library();
    int result = 0;
    if (cprm->work == NULL) {
        if (library->malloc_func == NULL) {
            result = -1;
        }
        if (library->free_func == NULL) {
            result = -1;
        }
    }
    return result;
}

// the tracks of each MWSFD_FTYPE_, by SFD_TRACK_
const SfdTrackFunc *const mwsfcre_tracks_sfd[SFD_TRACKS] = {
    SFD_tr_in_mem, SFD_tr_sd_mps,  SFD_tr_vd_mpv,    SFD_tr_ad_adxt,    NULL,
    NULL,          SFD_tr_vo_manu, SFD_tr_ao_auto_p, sfd_private_track,
};

const SfdTrackFunc *const mwsfcre_tracks_mpv[SFD_TRACKS] = {
    SFD_tr_in_mem, NULL,           SFD_tr_vd_mpv, NULL, NULL,
    NULL,          SFD_tr_vo_manu, NULL,          NULL,
};

const SfdTrackFunc *const mwsfcre_tracks_silent_sfd[SFD_TRACKS] = {
    SFD_tr_in_mem,  SFD_tr_sd_mps, SFD_tr_vd_mpv,     NULL, NULL, NULL,
    SFD_tr_vo_manu, NULL,          sfd_private_track,
};

// SFD_Create parameters by MWSFD_FTYPE_. mwsfcre_create_sfd fills in all but
// the track table and the stream sizes for tracks after audio
SfdCreateParam mwsfcre_param_sfd = {
#include "sofdec/mwsfd/create/mwsfcre_param_sfd.inc"
};

SfdCreateParam mwsfcre_param_mpv = {
#include "sofdec/mwsfd/create/mwsfcre_param_mpv.inc"
};

SfdCreateParam mwsfcre_param_silent_sfd = {
#include "sofdec/mwsfd/create/mwsfcre_param_silent_sfd.inc"
};

// mwsfcre_create_sfd sets the video parameters, audio buffer and audio work
MwsfcreBufferParam mwsfcre_buffer_param = {
#include "sofdec/mwsfd/create/mwsfcre_buffer_param.inc"
};

// nothing reads it
MpsDecodeFunc mwsfcre_mps_decoders[2] = {
#include "sofdec/mwsfd/create/mwsfcre_mps_decoders.inc"
};

// the newest player's buffer sizes in bytes, which mwsfcre_create_sfd reads
int mwsfcre_read_size = 0;

int mwsfcre_audio_size = 0;

int mwsfcre_video_size = 0;

int mwsfcre_pool_size = 0; // nothing reads it

unsigned char *mwsfcre_read_buffer = 0; // nothing reads it

int mwsfcre_system_size = 0;

int mwsfcre_frames_size = 0; // nothing reads it

int mwsfcre_adxt_ring_size = 0;

// optional frames supplied outside the work buffer, reference frames first,
// then pool frames. mwsfcre_given_count counts them and mwsfcre_given_size
// gives their size in bytes. this build supplies none
unsigned char *mwsfcre_given[SFD_REFERENCE_FRAMES + MWSFD_FRAME_POOL_MAX] = {0};

int mwsfcre_adxt_work_size = 0;

int mwsfcre_given_count = 0;

int mwsfcre_given_size = 0;

// size buffers by bit rate and file type. round the bytes per second down to
// whole sectors. the read ring holds cprm->seconds at that rate, with a minimum
// of one second. SFD video gets half a second plus one sector
static void mwsfcre_buffer_sizes(MwsfdCrePrm *cprm, int *read_size,
                                 int *system_size, int *video_size,
                                 int *audio_size, int *adxt_ring_size,
                                 int *adxt_work_size)
{
    int ftype = cprm->ftype;
    int rate = cprm->max_bps;
    int seconds = cprm->seconds;
    if (seconds <= 0) {
        seconds = 1;
    }
    // @hack spelling: each arm stores the read ring's and system stream's
    // sizes. stores before the test could cover every arm
    if (ftype == MWSFD_FTYPE_MPV) {
        *read_size =
            rate / CHAR_BIT / ADXSTM_SCT_SIZE * seconds * ADXSTM_SCT_SIZE;
        *system_size = 0;
        *video_size = 0;
        *audio_size = 0;
        *adxt_ring_size = 0;
        *adxt_work_size = 0;
    } else if (ftype == MWSFD_FTYPE_SILENT_SFD) {
        *read_size =
            rate / CHAR_BIT / ADXSTM_SCT_SIZE * seconds * ADXSTM_SCT_SIZE;
        *system_size = 0;
        *video_size = rate / CHAR_BIT / ADXSTM_SCT_SIZE * ADXSTM_SCT_SIZE / 2 +
                      ADXSTM_SCT_SIZE;
        *audio_size = 0;
        *adxt_ring_size = 0;
        *adxt_work_size = 0;
    } else {
        *read_size =
            rate / CHAR_BIT / ADXSTM_SCT_SIZE * seconds * ADXSTM_SCT_SIZE;
        *system_size = 0;
        *video_size = rate / CHAR_BIT / ADXSTM_SCT_SIZE * ADXSTM_SCT_SIZE / 2 +
                      ADXSTM_SCT_SIZE;
        *audio_size = AUDIO_STREAM_SIZE;
        *adxt_ring_size = ADXT_RING_SIZE;
        *adxt_work_size = ADXT_WORK_SIZE;
    }
}

// return SFD's layout for a buffmt. an unknown one is reported, and gets
// SFD_BUFFER_PLANAR
static int mwsfcre_buffer_format(int buffmt)
{
    switch (buffmt) {
    case 1:
        return 1;
    case 2:
        return 2;
    case 0:
    case SFD_BUFFER_PLANAR:
        return SFD_BUFFER_PLANAR;
    default:
        mwsfd_error(BUFFMT_UNKNOWN_TEXT);
        return SFD_BUFFER_PLANAR;
    }
}

void MWSFCRE_SetSupplySj(MwsfdHandle *ply)
{
    SfdStreamSupply supply;
    SJ_OBJ *sj = ply->supply_sj;
    // @hack spelling: sfd copies ply->sfd before the sj test. the call could
    // read ply->sfd directly
    SfdHandle *sfd = ply->sfd;
    if (sj == NULL) {
        return;
    }
    // @hack spelling: each arm stores every supply field in record order. sj
    // and unk_14 could each move to one shared store
    if (sj == ply->memory_sj) {
        supply.kind = SFD_SUPPLY_MEMORY;
        supply.sj = sj;
        supply.data = ply->memory_data;
        supply.size = ply->memory_size;
        supply.extra = 0;
        supply.unk_14 = 0;
    } else if (sj == ply->sj) {
        supply.kind = SFD_SUPPLY_RING;
        supply.sj = sj;
        supply.data = ply->sj_buffer;
        supply.size = ply->sj_size;
        supply.extra = ply->sj_extra;
        supply.unk_14 = 0;
    } else {
        supply.kind = ply->supply_kind;
        supply.sj = sj;
        supply.data = ply->supply_data;
        supply.size = ply->supply_size;
        supply.extra = ply->supply_extra;
        supply.unk_14 = 0;
    }
    if (sfd_set_supply(sfd, &supply) != 0) {
        mwsfd_set_error_code(MWSFD_ERR_SUPPLY);
        mwsfd_error(SUPPLY_FAILED_TEXT);
    }
}

// attach ply->user_buffer to SFD. report a missing or undersized buffer and
// skip recording picture user data in that case
static void mwsfcre_AttachPicUsrBuf(MwsfdHandle *ply)
{
    MwsfdUserDataBuffer *buffer = ply->user_buffer;
    unsigned char *data;
    int frames, block_size;
    if (buffer == NULL) {
        mwsfd_error(USER_BUFFER_NULL_TEXT);
        return;
    }
    frames = ply->cprm.nfrm_pool_wk;
    data = buffer->data;
    block_size = buffer->block_size;
    if (buffer->size < (frames + SFD_USER_DATA_EXTRA_BLOCKS) * block_size) {
        mwsfd_error(USER_BUFFER_SHORT_TEXT);
        return;
    }
    if (mwsfd_picture_user_data_enabled() == 1) {
        sfd_set_user_data_pool(ply->sfd, data,
                               frames + SFD_USER_DATA_EXTRA_BLOCKS, block_size);
    }
}

// delay display by vsyncs * latency vertical blanks. cprm is unused
void mwsfcre_set_default_conditions(MwsfdHandle *ply, MwsfdCrePrm *cprm,
                                    int vsyncs, int latency)
{
    SfdHandle *sfd = ply->sfd;
    float ticks;
    int delay;
    SFD_SetCond(sfd, SFD_COND_REFEED, 0);
    SFD_SetCond(sfd, SFD_COND_MPV_DECODE, 1);
    SFD_SetCond(sfd, SFD_COND_MPV_RECOVER, 0);
    SFD_SetCond(sfd, SFD_COND_PREP_FRAMES, PREP_FRAMES);
    ticks = (float)(vsyncs * latency * VSYNC_TICKS) + 0.5F;
    delay = (int)ticks;
    if (delay > ticks) {
        delay--;
    }
    SFD_SetCond(sfd, SFD_COND_DRAW_DELAY, delay);
    SFD_SetCond(sfd, SFD_COND_DISPLAY_DELAY, delay);
    SFD_SetCond(sfd, SFD_COND_DECODE_TIME, delay);
    SFD_SetCond(sfd, SFD_COND_CLOCK, SFD_CLOCK_AUDIO);
    SFD_SetCond(sfd, SFD_COND_TIMEOUT, 0);
    SFD_SetCond(sfd, SFD_COND_DISPLAY_ALWAYS, 0);
    SFD_SetCond(sfd, SFD_COND_Y16, 0);
    SFD_SetMpvCond(sfd, MPV_COND_LUMA_OFFSET, 0);
}

int MWSFCRE_ResetSfdHn(MwsfdHandle *ply)
{
    SfdHandle *sfd = ply->sfd;
    ply->sfd = NULL;
    if (SFD_Stop(sfd) != 0) {
        mwsfd_error(RESET_STOP_FAILED_TEXT);
        // @bug memory: mwsfd_stop_playback restores ply->sfd even if SFD_Stop
        // fails. this path leaves it null on an active player. the next server
        // pass dereferences it and mwPlyDestroy never frees the handle
        return -1;
    }
    ply->sfd = sfd;
    if (SFD_SetErrFn(sfd, mwsfd_sfd_error, ply) != 0) {
        mwsfd_set_error_code(MWSFD_ERR_ERROR_FN);
        mwsfd_error(RESET_ERROR_FN_FAILED_TEXT);
        return -1;
    }
    mwsfcre_AttachPicUsrBuf(ply);
    return 0;
}

static void mwsfcre_reset_work(MwsfdHandle *ply, MwsfdCrePrm *cprm)
{
    int i;
    ply->work = cprm->work;
    ply->work_size = cprm->work_size;
    ply->work_next = cprm->work;
    ply->work_used = 0;
    ply->alloc_count = 0;
    for (i = 0; i < MWSFD_ALLOCS; i++) {
        ply->allocs[i] = NULL;
    }
}

// compute reference and pool frame sizes in bytes. both are zero for externally
// supplied frames
static void mwsfcre_frame_sizes(MwsfdCrePrm *cprm, int *frames_size,
                                int *pool_size)
{
    int width, height, count, units;
    if (mwsfcre_given_count != 0) {
        *frames_size = 0;
        *pool_size = 0;
        return;
    }
    // @hack spelling: cprm's members are read into locals before
    // mwsfcre_buffer_format, and the picture is rounded to macroblocks in
    // place. SFD_PICTURE_SIZE could take the members after that call
    width = cprm->max_width;
    count = cprm->nfrm_pool_wk;
    height = cprm->max_height;
    mwsfcre_buffer_format(cprm->buffmt);
    width = (width + 15) / 16 * 16;
    height = (height + 15) / 16;
    units = SFD_PICTURE_UNITS(width, height);
    *frames_size = SFD_PICTURE_BYTES(units) * SFD_REFERENCE_FRAMES;
    *pool_size = SFD_PICTURE_BYTES(units) * count;
}

static int mwsfcre_work_size(MwsfdCrePrm *cprm)
{
    int read_size, system_size, video_size, audio_size, adxt_ring_size,
        adxt_work_size;
    int frames_size, pool_size;
    mwsfcre_buffer_sizes(cprm, &read_size, &system_size, &video_size,
                         &audio_size, &adxt_ring_size, &adxt_work_size);
    mwsfcre_frame_sizes(cprm, &frames_size, &pool_size);
    return frames_size + pool_size + read_size + system_size + video_size +
           audio_size + adxt_ring_size + adxt_work_size + SFD_ALIGNMENT +
           RING_ALIGNMENT + USER_DATA_SIZE + HANDLE_WORK_SIZE + UNREAD_SIZE +
           FILE_NAME_SIZE;
}

int mwPlyCalcWorkCprmSfd(MwsfdCrePrm *cprm)
{
    int size, sfx_size;
    if (cprm == NULL) {
        mwsfd_error(CALC_CPRM_NULL_TEXT);
        return 0;
    }
    size = mwsfcre_work_size(cprm);
    sfx_size = mwsfsfx_work_size(cprm->max_width, cprm->max_height);
    if (mwsfsfx_uses_addinf(cprm) == 1) {
        sfx_size += ADDINF_BUFFER_SIZE;
    }
    return sfx_size + size;
}

// allocate a block from ply->work or use the library allocator if the player
// has no work buffer. return null on failure. mwsfcre_free_all releases the
// block
void *MWSFD_Malloc(MwsfdHandle *ply, int size)
{
    void *block;
    if (ply->alloc_count >= MWSFD_ALLOCS) {
        mwsfd_error(MALLOC_COUNT_TEXT);
        return NULL;
    }
    if (size < 0) {
        return NULL;
    }
    if (ply->work != NULL) {
        block = mwsfcre_take_work(ply, size);
    } else {
        MwsfdLibrary *library = mwsfd_get_library();
        void *object = library->malloc_object;
        block = library->malloc_func(object, size);
    }
    if (block != NULL) {
        ply->allocs[ply->alloc_count] = block;
        ply->alloc_count++;
    }
    return block;
}

// give back every block ply took
static void mwsfcre_free_all(MwsfdHandle *ply)
{
    int i;
    for (i = MWSFD_ALLOCS - 1; i >= 0; i--) {
        void *block = ply->allocs[i];
        if (block != NULL) {
            if (ply->work == NULL) {
                MwsfdLibrary *library = mwsfd_get_library();
                library->free_func(library->malloc_object, block);
            }
            ply->alloc_count--;
            ply->allocs[i] = NULL;
        }
    }
}

// fill frames. it returns 0, or -1 where a reference frame can't be had
static int mwsfcre_alloc_frames(MwsfdCrePrm *cprm, unsigned char **frames,
                                MwsfdHandle *ply)
{
    int width = cprm->max_width;
    int height = cprm->max_height;
    int size[SFD_REFERENCE_FRAMES];
    // @hack spelling: the failing arm and the test of both frames set result
    // for a single return. each could return -1 on its own
    int result = 0;
    size[0] = SFD_PICTURE_SIZE(width, height);
    size[1] = SFD_PICTURE_SIZE(width, height);
    if (mwsfcre_given_count != 0) {
        if (mwsfcre_given_count < SFD_REFERENCE_FRAMES ||
            mwsfcre_given_size < size[0] || mwsfcre_given_size < size[1]) {
            frames[0] = NULL;
            frames[1] = NULL;
            result = -1;
        } else {
            frames[0] = mwsfcre_given[0];
            frames[1] = mwsfcre_given[1];
        }
    } else {
        frames[0] = MWSFD_Malloc(ply, size[0]);
        frames[1] = MWSFD_Malloc(ply, size[1]);
    }
    if (frames[0] == NULL || frames[1] == NULL) {
        result = -1;
    }
    return result;
}

// fill pool with cprm's frames to decode ahead. it returns 0, or -1 where one
// can't be had
static int mwsfcre_alloc_pool(MwsfdCrePrm *cprm, MwsfdHandle *ply,
                              unsigned char **pool)
{
    // @hack spelling: width, height and count read cprm before
    // mwsfcre_buffer_format. those reads could follow the call
    int width = cprm->max_width;
    int height = cprm->max_height;
    int count = cprm->nfrm_pool_wk;
    int size, i;
    int result = 0;
    mwsfcre_buffer_format(cprm->buffmt);
    size = SFD_PICTURE_SIZE(width, height);
    if (mwsfcre_given_count != 0) {
        if (mwsfcre_given_count < count + SFD_REFERENCE_FRAMES ||
            mwsfcre_given_size < size) {
            return -1;
        }
        for (i = 0; i < count; i++) {
            pool[i] = mwsfcre_given[SFD_REFERENCE_FRAMES + i];
            if (pool[i] == NULL) {
                result = -1;
            }
        }
        return result;
    }
    for (i = 0; i < count; i++) {
        pool[i] = MWSFD_Malloc(ply, size);
        if (pool[i] == NULL) {
            result = -1;
        }
    }
    return result;
}

// allocate buffers and create the SFD handle. on failure report the error and
// return null. the caller then destroys ply
SfdHandle *mwsfcre_create_sfd(MwsfdHandle *ply, MwsfdCrePrm *cprm)
{
    SfdCreateParam prm;
    unsigned char *frames[SFD_REFERENCE_FRAMES];
    unsigned char *pool[SFD_FRAME_POOL];
    int ftype = cprm->ftype;
    int nfrm_pool_wk = cprm->nfrm_pool_wk;
    int max_width = cprm->max_width;
    int max_height = cprm->max_height;
    unsigned char *streams, *ring, *adxt_ring, *adxt_work, *user_data,
        *sfd_work, *unread;
    char *file_name;
    int frames_result, pool_result;
    int format, ring_size, sector;
    unsigned int i;
    MwsfdHandle *handle = ply;
    int width, height, chroma_width, chroma_height;
    SfdHandle *sfd;
    MwsfdUserDataBuffer *buffer;
    mwsfcre_buffer_sizes(cprm, &mwsfcre_read_size, &mwsfcre_system_size,
                         &mwsfcre_video_size, &mwsfcre_audio_size,
                         &mwsfcre_adxt_ring_size, &mwsfcre_adxt_work_size);
    mwsfcre_frame_sizes(cprm, &mwsfcre_frames_size, &mwsfcre_pool_size);
    streams = MWSFD_Malloc(ply, mwsfcre_system_size + mwsfcre_video_size +
                                    mwsfcre_audio_size + SFD_ALIGNMENT);
    ring_size = mwsfcre_read_size + RING_ALIGNMENT;
    ring = MWSFD_Malloc(ply, ring_size);
    frames_result = mwsfcre_alloc_frames(cprm, frames, ply);
    pool_result = mwsfcre_alloc_pool(cprm, ply, pool);
    if (mwsfcre_has_audio(ftype)) {
        adxt_ring = MWSFD_Malloc(ply, mwsfcre_adxt_ring_size);
        adxt_work = MWSFD_Malloc(ply, mwsfcre_adxt_work_size);
    } else {
        adxt_ring = NULL;
        adxt_work = NULL;
    }
    user_data = MWSFD_Malloc(ply, USER_DATA_SIZE);
    sfd_work = MWSFD_Malloc(ply, HANDLE_WORK_SIZE);
    unread = MWSFD_Malloc(ply, UNREAD_SIZE);
    file_name = MWSFD_Malloc(ply, FILE_NAME_SIZE);
    if (streams == NULL || ring == NULL || frames_result != 0 ||
        pool_result != 0 || sfd_work == NULL || user_data == NULL ||
        file_name == NULL || unread == NULL) {
        mwsfd_error(WORK_SHORT_TEXT);
        mwsfcre_free_all(ply);
        return NULL;
    }
    if (mwsfcre_has_audio(ftype) && (adxt_ring == NULL || adxt_work == NULL)) {
        mwsfd_error(AUDIO_WORK_SHORT_TEXT);
        mwsfcre_free_all(ply);
        return NULL;
    }
    ring = (unsigned char *)(((unsigned int)ring + RING_ALIGNMENT - 1) &
                             ~(RING_ALIGNMENT - 1));
    mwsfcre_read_buffer = ring;
    mwsfcre_picture_size(cprm, &width, &height, &chroma_width, &chroma_height);
    mwsfcre_buffer_param.video.chroma_width = chroma_width;
    mwsfcre_buffer_param.video.chroma_height = chroma_height;
    mwsfcre_buffer_param.video.luma_width = width;
    mwsfcre_buffer_param.video.luma_height = height;
    mwsfcre_buffer_param.video.references = 0;
    mwsfcre_buffer_param.video.output_width = width;
    mwsfcre_buffer_param.video.output_height = height;
    mwsfcre_buffer_param.video.nfrm_pool_wk = nfrm_pool_wk;
    mwsfcre_buffer_param.video.output = 0;
    mwsfcre_buffer_param.audio.sj_buffer = adxt_ring;
    mwsfcre_buffer_param.audio.work = adxt_work;
    // @bug uninitialized: an unknown ftype passes unchecked, leaving SFD_Create
    // to read an uninitialized track table from the stack
    switch (ftype) {
    case MWSFD_FTYPE_SFD: {
        int size = mwsfcre_buffer_param.sector_size;
        for (i = 0; i < sizeof(sector); i++) {
            ((unsigned char *)&sector)[i] = ((const unsigned char *)&size)[i];
        }
        prm = mwsfcre_param_sfd;
        ply->sj_buffer = ring;
        ply->sj_size = mwsfcre_read_size - sector;
        ply->sj_extra = sector;
        break;
    }
    case MWSFD_FTYPE_MPV:
        prm = mwsfcre_param_mpv;
        ply->sj_buffer = ring;
        ply->sj_size = mwsfcre_read_size - ADXSTM_SCT_SIZE;
        ply->sj_extra = ADXSTM_SCT_SIZE;
        break;
    case MWSFD_FTYPE_SILENT_SFD:
        prm = mwsfcre_param_silent_sfd;
        sector = mwsfcre_buffer_param.sector_size;
        ply->sj_buffer = ring;
        ply->sj_size = mwsfcre_read_size - sector;
        ply->sj_extra = sector;
        break;
    }
    // @hack redundant: copy the unchanged pointer in handle back to ply one
    // byte at a time
    for (i = 0; i < sizeof(ply); i++) {
        ((unsigned char *)&ply)[i] = ((const unsigned char *)&handle)[i];
    }
    prm.sector_size = mwsfcre_buffer_param.sector_size;
    // @hack redundant: a test of the system stream's size, which
    // mwsfcre_buffer_sizes makes 0 for every ftype
    if (mwsfcre_system_size != 0) {
        mwsfcre_system_size -= mwsfcre_system_size % prm.sector_size;
    }
    format = mwsfcre_buffer_format(cprm->buffmt);
    prm.buffer = streams;
    prm.sizes[SFD_STREAM_SYSTEM] = mwsfcre_system_size;
    prm.sizes[SFD_STREAM_VIDEO] = mwsfcre_video_size;
    prm.sizes[SFD_STREAM_AUDIO] = mwsfcre_audio_size;
    prm.nfrm_pool_wk = nfrm_pool_wk;
    prm.max_width = max_width;
    prm.max_height = max_height;
    prm.buffer_format = format;
    prm.work = sfd_work;
    prm.work_size = HANDLE_WORK_SIZE;
    SFD_SetMpvPara(&mwsfcre_buffer_param.video, frames, pool);
    switch (ftype) {
    case MWSFD_FTYPE_SFD:
        SFD_SetAdxtPara(&mwsfcre_buffer_param.audio);
        break;
    }
    sfd = SFD_Create(&prm, 0);
    if (sfd == NULL) {
        mwsfd_set_error_code(MWSFD_ERR_CREATE);
        mwsfd_error(SFD_CREATE_FAILED_TEXT);
        return NULL;
    }
    if (SFD_SetErrFn(sfd, mwsfd_sfd_error, ply) != 0) {
        mwsfd_set_error_code(MWSFD_ERR_ERROR_FN);
        mwsfd_error(SFD_ERROR_FN_FAILED_TEXT);
        return NULL;
    }
    ply->file_name = file_name;
    ply->file_name_size = FILE_NAME_SIZE;
    buffer = &ply->own_user_buffer;
    buffer->data = user_data;
    buffer->size = USER_DATA_SIZE;
    buffer->block_size = USER_BLOCK_SIZE;
    ply->user_buffer = buffer;
    ply->frame_api = 0;
    return sfd;
}

// allocate SFX work space and a buffer for additional information if needed.
// return 0 on success or report the error and return -1
static int mwsfcre_alloc_sfx(MwsfdHandle *ply)
{
    MwsfdCrePrm *cprm = &ply->cprm;
    int size = mwsfsfx_work_size(cprm->max_width, cprm->max_height);
    unsigned char *block = MWSFD_Malloc(ply, size);
    if (block == NULL) {
        mwsfd_error(SFX_WORK_SHORT_TEXT);
        mwsfcre_free_all(ply);
        return -1;
    }
    ply->sfx_work = block;
    ply->sfx_work_size = size;
    if (mwsfsfx_uses_addinf(cprm) == 1) {
        block = MWSFD_Malloc(ply, ADDINF_BUFFER_SIZE);
        if (block == NULL) {
            mwsfd_error(ADDINF_WORK_SHORT_TEXT);
            mwsfcre_free_all(ply);
            return -1;
        }
        ply->addinf_buffer = block;
        ply->addinf_size = ADDINF_BUFFER_SIZE;
        return 0;
    }
    ply->addinf_buffer = NULL;
    ply->addinf_size = 0;
    return 0;
}

static void MWSFCRE_DestroySfd(MwsfdHandle *ply)
{
    if (ply == NULL) {
        return;
    }
    mwsfsvr_set_busy(1);
    mwsfd_stop_playback(ply);
    ply->used = 0;
    mwsfsvr_set_busy(0);
    mwsfsfx_destroy_addinf_sj(ply);
    if (ply->sfx != NULL) {
        mwsfsfx_destroy(ply->sfx);
    }
    if (ply->lsc != NULL) {
        LSC_Destroy(ply->lsc);
    }
    if (ply->stm != NULL) {
        MWSTM_Destroy(ply->stm);
    }
    if (ply->sj != NULL) {
        ply->sj->vtbl->Destroy(ply->sj);
    }
    if (ply->memory_sj != NULL) {
        ply->memory_sj->vtbl->Destroy(ply->memory_sj);
    }
    if (ply->sfd != NULL && SFD_Destroy(ply->sfd) != 0) {
        mwsfd_set_error_code(MWSFD_ERR_DESTROY);
        mwsfd_error(DESTROY_FAILED_TEXT);
    }
    mwsfd_sound_destroy(&ply->sounds[0]);
    mwsfd_sound_destroy(&ply->sounds[1]);
    mwsfcre_free_all(ply);
    if (ply->alloc_count != 0) {
        mwsfd_error(ALLOCS_LEFT_TEXT);
    }
    memset(ply, 0, sizeof(*ply));
    // @hack redundant: used cleared again after the memset, which clears it
    ply->used = 0;
}

void mwPlyDestroy(MwsfdHandle *ply)
{
    MWSFCRE_DestroySfd(ply);
}

MwsfdHandle *mwPlyCreateSofdec(MwsfdCrePrm *cprm)
{
    MwsfdLibrary *library;
    MwsfdHandle *ply;
    int i;
    SfxHandle *sfx;
    int read_size, system_size, video_size, audio_size, adxt_ring_size,
        adxt_work_size;
    SfdHandle *sfd;
    if (cprm == NULL) {
        mwsfd_error(CREATE_CPRM_NULL_TEXT);
        return NULL;
    }
    if (mwsfcre_check_cprm(cprm) != 1) {
        return NULL;
    }
    library = mwsfd_get_library();
    for (i = 0; i < MWSFD_HANDLES; i++) {
        ply = &library->handles[i];
        if (ply->used != 1) {
            break;
        }
    }
    if (i == MWSFD_HANDLES) {
        mwsfd_set_error_code(MWSFD_ERR_NO_HANDLE);
        mwsfd_error(HANDLES_FULL_TEXT);
        return NULL;
    }
    if (mwsfcre_check_malloc(cprm) == -1) {
        mwsfd_error(ALLOCATOR_UNSET_TEXT);
        return NULL;
    }
    memset(ply, 0, sizeof(*ply));
    mwsfcre_reset_work(ply, cprm);
    ply->cprm = *cprm;
    sfd = mwsfcre_create_sfd(ply, cprm);
    ply->sfd = sfd;
    if (sfd == NULL) {
        mwsfd_error(SFD_HANDLE_FAILED_TEXT);
        goto failed;
    }
    mwsfcre_AttachPicUsrBuf(ply);
    mwsfcre_buffer_sizes(cprm, &read_size, &system_size, &video_size,
                         &audio_size, &adxt_ring_size, &adxt_work_size);
    mwsfcre_set_default_conditions(ply, cprm, library->prm.vsyncs,
                                   library->prm.latency);
    ply->sj = SJRBF_Create(ply->sj_buffer, ply->sj_size, ply->sj_extra);
    if (ply->sj == NULL) {
        mwsfd_error(RING_SJ_FAILED_TEXT);
        goto failed;
    }
    ply->memory_sj = SJMEM_Create(NULL, 0);
    if (ply->memory_sj == NULL) {
        mwsfd_error(MEMORY_SJ_FAILED_TEXT);
        goto failed;
    }
    ply->read_size = read_size;
    ply->unk_38 = 1;
    ply->stat_ran = 0;
    ply->stat = MWE_PLY_STAT_STOP;
    ply->compo_mode = cprm->compo_mode;
    ply->compo_mode_now = cprm->compo_mode;
    if (SFD_GetTrHn(sfd, SFD_TRACK_AUDIO, &ply->adxt) != 0) {
        ply->adxt = NULL;
    }
    ply->unk_6c = 1;
    ply->linked = 0;
    ply->link_ended = 0;
    ply->paused = 0;
    ply->unk_73 = 0;
    ply->waiting = 0;
    mwsfsvr_set_executing(ply, 0);
    mwsfsvr_set_decoding(ply, 0);
    ply->no_frame_skip = 1;
    ply->frames_skipped = 0;
    ply->stm = MWSTM_Create(ply->sj);
    if (ply->stm == NULL) {
        goto failed;
    }
    mwsfd_set_default_read_limits(ply);
    ply->lsc = LSC_Create(ply->sj);
    ply->unk_74 = 0;
    // @bug memory: LSC_Create returns null when every controller is in use, and
    // LSC_SetStmHndl writes through it
    LSC_SetStmHndl(ply->lsc, ply->stm);
    if (mwsfcre_alloc_sfx(ply) == -1) {
        goto failed;
    }
    sfx = mwsfsfx_create(ply->sfx_work, ply->sfx_work_size, cprm->max_width,
                         cprm->max_height);
    if (sfx == NULL) {
        mwsfd_error(SFX_CREATE_FAILED_TEXT);
        goto failed;
    }
    ply->sfx = sfx;
    mwsfsfx_set_compo_mode(ply, ply->cprm.compo_mode);
    ply->addinf_sj = mwsfsfx_create_addinf_sj(ply);
    if (mwsfsfx_attach_addinf_sj(ply) != 0) {
        mwsfd_error(ADDINF_ATTACH_FAILED_TEXT);
        goto failed;
    }
    mwsfsfx_reset_addinf(ply);
    mwsffrm_reset_headers(ply);
    mwsffrm_set_header_callback(ply);
    ply->used = 1;
    return ply;
failed:
    MWSFCRE_DestroySfd(ply);
    return NULL;
}

// mwsfsfx_convert_frame for the width by height pixels at (x, y)
void mwsfsfx_convert_rect(MwsfdHandle *ply, MwsfdFrmObj *frame,
                          unsigned char *pixels, int x, int y, int width,
                          int height)
{
    SfxBuffer out;
    SfxFrame sfx_frame;
    SfxHandle *sfx = ply->sfx;
    mwsfsfx_set_picture(ply, frame, &sfx_frame);
    sfx_prepare_convert(sfx, &sfx_frame, pixels, &out, x, y, width, height);
    sfx_convert_frame(sfx, &sfx_frame, &out);
}

void mwsfsfx_convert_frame(MwsfdHandle *ply, MwsfdFrmObj *frame, int address)
{
    mwsfsfx_convert_rect(ply, frame, (unsigned char *)address, 0, 0,
                         frame->width, frame->height);
}

// compute maximum picture and chroma plane dimensions from cprm. round each
// chroma row up to a multiple of 32 bytes
static void mwsfcre_picture_size(MwsfdCrePrm *cprm, int *width, int *height,
                                 int *chroma_width, int *chroma_height)
{
    int max_width = cprm->max_width;
    int max_height = cprm->max_height;
    *chroma_width = (max_width / 2 + 31) / 32 * 32;
    *chroma_height = max_height / 2;
    *width = max_width;
    *height = max_height;
}
