// MPS initialization, decoder handles and error reporting

#include <stddef.h>
#include "sofdec/mps/mps.h"
#include "sofdec/uty.h"
#include "sofdec/mps/mps/values.inc"

// the handle MPSLIB_CheckHn was given last. nothing reads it
static MpsHandle *mps_last_checked;

static void mps_error_init(MpsError *error)
{
    error->func = NULL;
    error->object = NULL;
    error->code = 0;
}

static void mps_error_set_func(MpsError *error, MpsErrorFunc func, void *object)
{
    error->func = func;
    error->object = object;
}

static void mps_error_report(MpsError *error, int code)
{
    error->code = code;
    if (code != 0 && error->func != NULL) {
        error->func(error->object, code);
    }
}

static void mps_pack_reset(MpsPackInfo *pack)
{
    pack->scr = MPS_UNKNOWN;
    pack->mpeg1 = MPS_UNKNOWN;
    pack->mux_rate = MPS_UNKNOWN;
}

static void mps_system_reset(MpsSystemInfo *system)
{
    system->length = MPS_UNKNOWN;
    system->rate_bound = MPS_UNKNOWN;
    system->audio_bound = MPS_UNKNOWN;
    system->video_bound = MPS_UNKNOWN;
    system->fixed = MPS_UNKNOWN;
    system->flags[MPS_FLAG_CSPS] = MPS_UNKNOWN;
    system->flags[MPS_FLAG_AUDIO_LOCK] = MPS_UNKNOWN;
    system->flags[MPS_FLAG_VIDEO_LOCK] = MPS_UNKNOWN;
}

static void mps_packet_reset(MpsPacket *packet)
{
    packet->pts = MPS_UNKNOWN;
    packet->dts = MPS_UNKNOWN;
    packet->stream_id = MPS_UNKNOWN;
    packet->kind = MPS_UNKNOWN;
    packet->channel = MPS_UNKNOWN;
    packet->length = MPS_UNKNOWN;
    packet->buffer_size = MPS_UNKNOWN;
    packet->size = MPS_UNKNOWN;
}

// MPS's name, version and build time, and then a second text of the compiler
// and the SDK it was built with
const char mps_version_text[77] = {
#include "sofdec/mps/mps/mps_version_text.inc"
};

const int unread_3e7cd8 = UNREAD_WORD;

const char *mps_version = NULL; // nothing reads it

MpsLibrary *mps_work;

int MPSLIB_CheckHn(MpsHandle *mps)
{
    mps_last_checked = mps;
    if (mps == NULL) {
        return -1;
    }
    if (mps->stat == MPS_STAT_FREE) {
        return -1;
    }
    return 0;
}

int MPSLIB_SetErr(MpsHandle *mps, int code)
{
    if (mps == NULL) {
        mps_error_report(&mps_work->error, code);
    } else {
        mps_error_report(&mps->error, code);
    }
    return code;
}

int MPS_SetErrFn(MpsHandle *mps, MpsErrorFunc func, void *object)
{
    if (mps == NULL) {
        mps_error_set_func(&mps_work->error, func, object);
        return 0;
    }
    if (MPSLIB_CheckHn(mps) != 0) {
        return MPSLIB_SetErr(NULL, MPS_ERR_SET_ERR_FN);
    }
    mps_error_set_func(&mps->error, func, object);
    return 0;
}

static MpsHandle *mps_handle_init(MpsHandle *mps)
{
    int i;
    UTY_MemsetDword(mps, 0, sizeof(MpsHandle) / sizeof(int));
    mps->stat = MPS_STAT_USED;
    // @hack redundant: the error cleared again
    mps_error_init(&mps->error);
    mps->length_bytes = MPS_LENGTH_BYTES;
    mps_pack_reset(&mps->pack);
    mps_system_reset(&mps->last_system);
    for (i = 0; i < MPS_SYSTEM_KINDS; i++) {
        mps_system_reset(&mps->systems[i]);
    }
    mps_packet_reset(&mps->packet);
    mps->decode = mps_decode_headers;
    // @hack redundant: these six fields cleared again
    mps->unk_d0 = 0;
    mps->unk_d8 = 0;
    mps->unk_dc = 0;
    mps->unk_e0 = 0;
    mps->system_func = NULL;
    mps->system_object = NULL;
    return mps;
}

int MPS_Destroy(MpsHandle *mps)
{
    if (MPSLIB_CheckHn(mps) != 0) {
        return MPSLIB_SetErr(NULL, MPS_ERR_DESTROY);
    }
    mps->stat = MPS_STAT_FREE;
    return 0;
}

static int mps_work_init(int count, MpsLibrary *work)
{
    MpsHandle *handles;
    int i;
    // @hack spelling: after the clear, the code reaches the work area through
    // mps_work. work holds the same address
    mps_work = work;
    UTY_MemsetDword(work, 0,
                    (sizeof(MpsLibrary) + (count - 1) * sizeof(MpsHandle)) /
                        sizeof(int));
    // @hack redundant: the error cleared again
    mps_error_init(&mps_work->error);
    mps_work->count = count;
    handles = mps_work->handles;
    for (i = 0; i < count; i++) {
        handles[i].stat = MPS_STAT_FREE;
    }
    return 0;
}

void MPS_Finish(void)
{
    int count = mps_work->count;
    MpsHandle *handles = mps_work->handles;
    int i;
    for (i = 0; i < count; i++) {
        if (handles[i].stat != MPS_STAT_FREE) {
            MPS_Destroy(&handles[i]);
        }
    }
    MPSDEC_Finish();
    MPSGET_Finish();
}

MpsHandle *MPS_Create(void)
{
    int count = mps_work->count;
    MpsHandle *mps = mps_work->handles;
    int i;
    for (i = 0; i < count; i++, mps++) {
        if (mps->stat == MPS_STAT_FREE) {
            return mps_handle_init(mps);
        }
    }
    return NULL;
}

int MPS_Init(int count, void *work)
{
    int result;
    mps_version = mps_version_text;
    result = mps_work_init(count, work);
    if (result != 0) {
        return result;
    }
    MPSDEC_Init();
    MPSGET_Init();
    return 0;
}
