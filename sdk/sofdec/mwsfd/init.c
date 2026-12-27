// MWSFD startup, shared state and SFD error handling

#include <cri_adxt.h>
#include <cri_lsc.h>
#include <cri_mwsfd.h>
#include <sj.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "sofdec/mpv/mpv.h"
#include "sofdec/mwsfd/handle.h"
#include "sofdec/mwsfd/library.h"
#include "sofdec/mwsfd/server.h"
#include "sofdec/mwsfd/sfx.h"
#include "sofdec/sfd/condition.h"
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/library.h"
#include "sofdec/sfd/track.h"
#include "sofdec/mwsfd/init/text.inc"
#include "sofdec/mwsfd/init/values.inc"

#define VSYNC_SERVER_ID 2 // MWSFD's place among SVM_SVTYPE_VSYNC's servers
#define DEFAULT_VHZ 59.94F // the vertical blanks a second of NTSC
#define ERROR_CODES 16

// the version, then its terminator and a note of its build
const char mwsfd_version_text[77] = {
#include "sofdec/mwsfd/init/mwsfd_version_text.inc"
};

// every kind of track MWSFD plays
const SfdTrackFunc *const sfd_default_tracks[SFD_TRACK_KINDS] = {
    SFD_tr_in_mem,  SFD_tr_sd_mps,    SFD_tr_vd_mpv,     SFD_tr_vo_manu,
    SFD_tr_ad_adxt, SFD_tr_ao_auto_p, sfd_private_track,
};

// mwPlySfdInit replaces its rate
const SfdInitParam mwsfd_sfd_init_param = {sfd_default_tracks,
                                           DEFAULT_VHZ_X1000};

const int mwsfd_handle_size = sizeof(MwsfdHandle); // nothing reads it

// SFD's errors in turn. a full table puts each new one in its last entry
int mwsfd_error_codes[ERROR_CODES] = {0};

const char *mwsfd_version = NULL; // nothing reads it

int mwsfd_error_count = 0; // the entry the next error goes in

char mwsfd_sfd_error_text[256] = {0};

int mwsfd_init_count = 0; // the first call alone sets MWSFD up

int mwsfd_sfd_ready = 0;

// the player of SFD's last error, or null. nothing reads it
MwsfdHandle *mwsfd_error_handle;

MwsfdLibrary mwsfd_library;

// mwsfd_error_handle's SFD handle, or null. nothing reads it
struct SfdHandle *mwsfd_error_sfd;

MwsfdLibrary *mwsfd_get_library(void)
{
    return &mwsfd_library;
}

void mwsfd_enter_servers(void)
{
    mwsfd_svr_set_vsync_proc(VSYNC_SERVER_ID, MWSFSVR_VsyncThrdProc, NULL,
                             VSYNC_SERVER_NAME_TEXT);
    mwsfd_svr_set_main_proc(MWSFSVR_MainThrdProc, NULL, MAIN_SERVER_NAME_TEXT);
    mwsfd_svr_set_idle_proc(MWSFSVR_IdleThrdProc, NULL, IDLE_SERVER_NAME_TEXT);
}

static void mwsfd_init_library(MwsfdInitPrm *prm)
{
    memset(&mwsfd_library, 0, sizeof(mwsfd_library));
    // @hack redundant: the exec and vsync locks cleared again after the
    // memset, which clears them
    mwsfsvr_set_exec_lock(0);
    mwsfd_library.vsync_lock = 0;
    // @hack redundant: mwPlyInitSfdFx always passes a non-null prm
    if (prm != NULL) {
        mwsfd_library.prm.vhz = prm->vhz;
        mwsfd_library.prm.vsyncs = prm->vsyncs;
        mwsfd_library.prm.latency = prm->latency;
        mwsfd_library.prm.server_on_main = prm->server;
    } else {
        mwsfd_library.prm.vhz = DEFAULT_VHZ;
        mwsfd_library.prm.vsyncs = 1;
        mwsfd_library.prm.latency = 1;
        mwsfd_library.prm.server_on_main = 0;
    }
    // @hack redundant: pause_waits and busy cleared again after the memset
    mwsfd_library.pause_waits = 0;
    mwsfd_library.busy = 0;
    mwsfd_library.picture_user_data = 1;
}

int mwsfd_picture_user_data_enabled(void)
{
    return mwsfd_library.picture_user_data;
}

int mwsfd_pause_waits(void)
{
    return mwsfd_library.pause_waits;
}

void mwsfd_set_error_code(int code)
{
    mwsfd_library.error_code = code;
}

void mwsfd_sfd_error(MwsfdHandle *ply, int code)
{
    // @hack spelling: the non-null ply arm calls mwPlyGetSfdHn first, and each
    // arm stores both globals. the alternative is mwsfd_error_handle = ply
    // followed by mwsfd_error_sfd = ply != NULL ? mwPlyGetSfdHn(ply) : NULL
    if (ply != NULL) {
        struct SfdHandle *sfd = mwPlyGetSfdHn(ply);
        mwsfd_error_handle = ply;
        mwsfd_error_sfd = sfd;
    } else {
        mwsfd_error_handle = NULL;
        mwsfd_error_sfd = NULL;
    }
    if (code != 0) {
        mwsfd_error_codes[mwsfd_error_count] = code;
        if (mwsfd_error_count < ERROR_CODES - 1) {
            mwsfd_error_count++;
        }
    }
    switch (code) {
    case MPV_END_OF_INPUT:
    case MPV_MISSED_DELIMITER:
        sprintf(mwsfd_sfd_error_text, DATA_ERROR_TEXT, code);
        break;
    case SFD_ERR_FRAME_ID_UNKNOWN:
        sprintf(mwsfd_sfd_error_text, FRAME_RELEASED_TWICE_TEXT, code);
        break;
    case SFD_ERR_SUPPLY_INVALID:
    case SFD_ERR_RING_TOO_SMALL:
    case SFD_ERR_VIDEO_STREAM_FULL:
        sprintf(mwsfd_sfd_error_text, READ_BUFFER_SMALL_TEXT, code);
        break;
    case SFD_ERR_PICTURE_TOO_LARGE:
    case SFD_ERR_OUTPUT_TOO_SMALL:
        sprintf(mwsfd_sfd_error_text, MAX_SIZE_SMALL_TEXT, code);
        break;
    case SFD_ERR_NO_FRAME_POOL:
        sprintf(mwsfd_sfd_error_text, FRAME_POOL_INVALID_TEXT, code);
        break;
    case SFD_ERR_NO_ADXT_PLAYER:
        sprintf(mwsfd_sfd_error_text, ADXT_HANDLES_FULL_TEXT, code);
        break;
    default:
        sprintf(mwsfd_sfd_error_text, SFD_ERROR_TEXT, code);
        break;
    }
    mwsfd_error(mwsfd_sfd_error_text);
}

// initialize SFD with the vertical blank rate in thousandths of a hertz. return
// 0, -1 or an MWSFD_ERR_ code
static int mwPlySfdInit(int vhz_x1000)
{
    SfdInitParam prm = mwsfd_sfd_init_param;
    prm.vhz_x1000 = vhz_x1000;
    // @hack redundant: the test of SFD_HANDLE_SIZE against itself can't fail
    if (sfd_is_version_compatible(SFD_VERSION_TEXT, SFD_HANDLE_SIZE) != 1) {
        mwsfd_error(SFD_INCOMPATIBLE_TEXT);
        return -1;
    }
    if (SFD_Init(&prm) != 0) {
        mwsfd_set_error_code(MWSFD_ERR_INIT);
        return MWSFD_ERR_INIT;
    }
    if (SFD_SetErrFn(NULL, mwsfd_sfd_error, NULL) != 0) {
        mwsfd_set_error_code(MWSFD_ERR_ERROR_FN);
        return MWSFD_ERR_ERROR_FN;
    }
    return 0;
}

void mwPlyInitSfdFx(MwsfdInitPrm *iprm)
{
    MwsfdInitPrm prm;
    if (iprm == NULL) {
        mwsfd_error(INIT_IPRM_NULL_TEXT);
        return;
    }
    // @hack redundant: prm cleared, though the copy below writes every field
    memset(&prm, 0, sizeof(prm));
    prm.vhz = iprm->vhz;
    prm.vsyncs = iprm->vsyncs;
    prm.latency = iprm->latency;
    prm.server = iprm->server;
    prm.unk_10 = iprm->unk_10;
    prm.unk_14 = iprm->unk_14;
    prm.unk_18 = iprm->unk_18;
    prm.unk_1c = iprm->unk_1c;
    mwsfd_version = mwsfd_version_text;
    mwsfd_svr_init();
    prm.latency -= 2;
    if (prm.latency < 0) {
        prm.latency = 0;
    }
    if (mwsfd_init_count == 0) {
        ADXT_Init();
        SJRBF_Init();
        SJMEM_Init();
        SJUNI_Init();
        // @hack redundant: a call of adx_gsc_init, which does nothing and
        // returns 0, and a test of its result
        if (adx_gsc_init() != 0) {
            mwsfd_set_error_code(MWSFD_ERR_GSC_INIT);
            mwsfd_error(GSC_INIT_FAILED_TEXT);
        }
        mwsfd_init_library(&prm);
        mwsfd_vsync_count = 0;
        if (mwPlySfdInit((int)(prm.vhz * 1000.0F + 0.5F)) != 0) {
            mwsfd_error(SFD_INIT_FAILED_TEXT);
        }
        mwsfd_sfd_ready = 1;
        mwsfd_set_cond(NULL, SFD_COND_AUDIO_SERVER_FREQUENCY, (int)prm.vhz);
        mwsfd_set_cond(NULL, SFD_COND_DECODE_EMPTY, 1);
        LSC_Init();
        LSC_EntryErrFunc(mwsfd_forward_error, NULL);
        mwsfsfx_init();
        mwsfd_enter_servers();
    }
    mwsfd_init_count++;
}
