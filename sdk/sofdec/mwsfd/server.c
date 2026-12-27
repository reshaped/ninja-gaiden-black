// each server pass advances the SFD handle of every active player. player state
// determines when to start the stream and decoder or signal end of input

#include <cri_lsc.h>
#include <cri_mwsfd.h>
#include <sj.h>
#include <stddef.h>
#include "adx/adxm.h"
#include "adx/adxstm.h"
#include "adx/wxci.h"
#include "sofdec/mwsfd/create.h"
#include "sofdec/mwsfd/handle.h"
#include "sofdec/mwsfd/library.h"
#include "sofdec/mwsfd/mwstm.h"
#include "sofdec/mwsfd/server.h"
#include "sofdec/mwsfd/sound.h"
#include "sofdec/sfd/condition.h"
#include "sofdec/sfd/library.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/mwsfd/server/text.inc"

// the vertical blanks mwsfsvr_wait_executed waits at the most
#define WAIT_VSYNCS 10

int mwsfsvr_vsync_count = 0; // as mwsfd_vsync_count. nothing reads it

// @hack type: volatile on a count nothing reads. the declaration could drop
// volatile and remain int
volatile int mwsfd_vsync_count;

MwsfdHandle *mwsfsvr_current_handle; // nothing reads it

static void mwsfsvr_set_waiting(MwsfdHandle *ply, int on)
{
    // @hack spelling: library holds mwsfd_get_library() before the ply test.
    // the last store could be mwsfd_get_library()->waiting = on
    MwsfdLibrary *library = mwsfd_get_library();
    if (ply != NULL) {
        ply->waiting = on;
    }
    library->waiting = on;
}

static void mwsfsvr_call_before(void)
{
    MwsfdLibrary *library = mwsfd_get_library();
    if (library->before_func != NULL) {
        library->before_func(library->before_object);
    }
}

static void mwsfsvr_call_after(void)
{
    MwsfdLibrary *library = mwsfd_get_library();
    if (library->after_func != NULL) {
        library->after_func(library->after_object);
    }
}

static void mwsfsvr_call_idle(void)
{
    MwsfdLibrary *library = mwsfd_get_library();
    if (library->idle_func != NULL) {
        library->idle_func(library->idle_object);
    }
}

// start from standby as in mwsfd_start_when_ready. a sound delays startup while
// its SJ has data and its state differs from 2. resume sounds unless ply is
// paused. no player in this build uses these sound slots
static void mwsfd_start_with_sounds(MwsfdHandle *ply)
{
    MwsfdSound *first;
    MwsfdSound *second;
    if (SFD_GetHnStat(ply->sfd) != SFD_STAT_STANDBY) {
        return;
    }
    first = &ply->sounds[0];
    if (first->used == 1 && mwsfd_sound_get_stat(first) != 2 &&
        first->sj->vtbl->GetNumData(first->sj, SJ_LIN_DATA) != 0) {
        return;
    }
    second = &ply->sounds[1];
    if (second->used == 1 && mwsfd_sound_get_stat(second) != 2 &&
        second->sj->vtbl->GetNumData(second->sj, SJ_LIN_DATA) != 0) {
        return;
    }
    mwPlySfdStart(ply);
    // @hack redundant: a call of mwPlyPause to resume a handle that isn't
    // paused, which returns at once
    if (!ply->paused) {
        mwPlyPause(ply, 0);
    }
    if (ply->linked == 1 && SFD_SetConcatPlay(ply->sfd) != 0) {
        mwsfd_error(START_LINK_FAILED_TEXT);
    }
    if (!ply->paused) {
        mwsfd_sound_pause(first, 0);
        mwsfd_sound_pause(second, 0);
    }
}

// start ply's SFD handle once it stands by
static void mwsfd_start_when_ready(MwsfdHandle *ply)
{
    SfdHandle *sfd = ply->sfd;
    if (SFD_GetHnStat(sfd) != SFD_STAT_STANDBY) {
        return;
    }
    mwPlySfdStart(ply);
    // @hack redundant: a call of mwPlyPause to resume a handle that isn't
    // paused, which returns at once
    if (!ply->paused) {
        mwPlyPause(ply, 0);
    }
    if (ply->linked == 1 && SFD_SetConcatPlay(ply->sfd) != 0) {
        mwsfd_error(START_LINK_FAILED_TEXT);
    }
}

// return -1 while the stream is still reading the previous file. otherwise
// empty supply_sj, start reading the new file into it, use it as SFD input and
// return 1
static int mwsfd_start_stream(MwsfdHandle *ply)
{
    if (MWSTM_GetStat(ply->stm) == ADXSTM_STAT_READING) {
        return -1;
    }
    if (ply->supply_sj != NULL) {
        ply->supply_sj->vtbl->Reset(ply->supply_sj);
    }
    MWSTM_SetFileRange(ply->stm, ply->file_name, ply->file_directory,
                       ply->file_offset, ply->file_sectors);
    // @hack redundant: MWSTM_ReqStart always returns 1
    if (MWSTM_ReqStart(ply->stm) == -1) {
        ply->stat = MWE_PLY_STAT_ERROR;
        mwsfd_set_error_code(MWSFD_ERR_GSC_OPEN);
        mwsfd_error(STREAM_START_FAILED_TEXT, ply->file_name);
        ply->stream_pending = 0;
        return -1;
    }
    MWSFCRE_SetSupplySj(ply);
    return 1;
}

static void mwlSfdExecDecSvrPlaying(MwsfdHandle *ply)
{
    SfdHandle *sfd = ply->sfd;
    if (ply->link_ended == 1 && LSC_GetNumStm(ply->lsc) == 0) {
        if (SFD_TermSupply(sfd) != 0) {
            mwsfd_error(TERM_SUPPLY_FAILED_TEXT);
        }
        ply->link_ended = 0;
    }
    if (!ply->linked && !ply->link_ended && LSC_GetNumStm(ply->lsc) == 0) {
        mwsfd_end_supply_at_eof(ply);
    }
    if (SFD_GetHnStat(sfd) == SFD_STAT_FINISHED) {
        ply->stat = MWE_PLY_STAT_PLAYEND;
    }
}

void mwsfsvr_vsync(void)
{
    mwsfsvr_vsync_count++;
    mwsfd_vsync_count++;
    if (mwsfd_sfd_ready == 1) {
        MwsfdLibrary *library = mwsfd_get_library();
        if (wxci_test_and_set(&library->vsync_lock) == 1) {
            // @hack redundant: mwsfd_sfd_ready, tested above and not cleared
            if (mwsfd_sfd_ready == 1) {
                SFD_VbIn();
            }
            library->vsync_lock = 0;
        }
    }
}

void mwsfsvr_set_exec_lock(int value)
{
    mwsfd_get_library()->exec_lock = value;
}

void mwsfsvr_set_executing(MwsfdHandle *ply, int value)
{
    ply->executing = value;
}

void mwsfsvr_set_decoding(MwsfdHandle *ply, int value)
{
    ply->decoding = value;
}

void mwsfsvr_set_busy(int busy)
{
    mwsfd_get_library()->busy = busy;
}

static void mwsfsvr_wait_executed(MwsfdHandle *ply)
{
    int i;
    for (i = 0; i < WAIT_VSYNCS; i++) {
        mwsfsvr_set_waiting(ply, 1);
        adxm_wait_vsync();
        mwsfsvr_set_waiting(ply, 0);
        if (ply->executing != 1) {
            break;
        }
    }
}

static void mwsfd_exec_starting(MwsfdHandle *ply)
{
    SfdHandle *sfd = ply->sfd;
    int stat;
    if (ply->stream_pending == 1 && mwsfd_start_stream(ply) == 1) {
        ply->stream_pending = 0;
    }
    if (ply->sounds[0].used == 1 || ply->sounds[1].used == 1) {
        mwsfd_start_with_sounds(ply);
    } else {
        mwsfd_start_when_ready(ply);
    }
    stat = SFD_GetHnStat(sfd);
    if (stat == SFD_STAT_PLAYING || stat == SFD_STAT_FINISHED) {
        ply->stat = MWE_PLY_STAT_PLAYING;
    }
}

// process the current player state and return 0. a stream or LSC failure sets
// ply->stat to MWE_PLY_STAT_ERROR
static int mwsfsvr_exec_stat(MwsfdHandle *ply)
{
    switch (ply->stat) {
    case MWE_PLY_STAT_PREP:
        mwsfd_exec_starting(ply);
        break;
    case MWE_PLY_STAT_PLAYING:
        mwlSfdExecDecSvrPlaying(ply);
        break;
    }
    if (ply->stm != NULL && MWSTM_IsFsStatErr(ply->stm) != 0) {
        ply->stat = MWE_PLY_STAT_ERROR;
    }
    if (ply->lsc != NULL && mwsfsvr_lsc_failed(ply->lsc) == 1) {
        ply->stat = MWE_PLY_STAT_ERROR;
    }
    // @hack redundant: a call of mwsfsvr_handle_hook, which does nothing
    mwsfsvr_handle_hook(ply);
    return 0;
}

int MWSFSVR_VsyncThrdProc(void *object)
{
    mwsfsvr_vsync();
    return 0;
}

// move ply on by a pass. it returns 1 while the SFD handle has more to do
int mwsfsvr_exec_handle(MwsfdHandle *ply)
{
    // @hack spelling: sfd copies ply->sfd before the ply->used test. each use
    // could read the field from ply
    SfdHandle *sfd = ply->sfd;
    ply->executing = 1;
    if (ply->used != 1) {
        ply->executing = 0;
        return 0;
    }
    mwsfsvr_current_handle = ply;
    ply->decoding = 1;
    sfd_exec_handle(sfd);
    ply->decoding = 0;
    if (ply->stat == MWE_PLY_STAT_STOP) {
        ply->stat_ran = 0;
    } else {
        ply->stat_ran = 1;
        mwsfsvr_exec_stat(ply);
    }
    ply->executing = 0;
    return sfd_is_idle(sfd) != 1;
}

void mwsfsvr_wait_idle(MwsfdHandle *ply)
{
    // @hack redundant: a call of mwsfsvr_idle_enter, which does nothing
    mwsfsvr_idle_enter();
    mwsfsvr_set_waiting(ply, 1);
    mwsfd_svr_goto_idle_border();
    mwsfsvr_set_waiting(ply, 0);
    // @hack redundant: a call of mwsfsvr_idle_leave, which does nothing
    mwsfsvr_idle_leave();
    if (ply->executing == 1) {
        mwsfsvr_wait_executed(ply);
    }
}

// call mwsfsvr_exec_handle for an active player. return 0 if mwsfd_sfd_ready is
// clear, ply is null, unused or already running, or mwsfsvr_wait_idle is
// waiting
int mwPlyExecSvrHndl(MwsfdHandle *ply)
{
    if (mwsfd_sfd_ready != 1) {
        return 0;
    }
    if (ply == NULL) {
        mwsfd_error(EXEC_HANDLE_NULL_TEXT);
        return 0;
    }
    if (ply->used != 1) {
        return 0;
    }
    if (ply->executing == 1) {
        return 0;
    }
    if (mwsfd_get_library()->waiting == 1) {
        return 0;
    }
    return mwsfsvr_exec_handle(ply);
}

static int mwsfsvr_exec(void)
{
    MwsfdLibrary *library;
    int more;
    int i;
    if (mwsfd_sfd_ready != 1) {
        return 0;
    }
    library = mwsfd_get_library();
    if (wxci_test_and_set(&library->exec_lock) != 1) {
        return 0;
    }
    mwsfsvr_call_before();
    // @hack redundant: each read below calls mwsfd_get_library again even
    // though library holds the result
    if (mwsfd_get_library()->busy != 1) {
        for (i = 0; i < MWSFD_HANDLES; i++) {
            MwsfdHandle *ply = &library->handles[i];
            // @hack redundant: a test of ply, the address of an entry of
            // handles, which is never null
            if (ply != NULL) {
                mwPlyExecSvrHndl(ply);
            }
        }
    }
    mwsfd_get_library()->exec_lock = 0;
    if (mwsfd_get_library()->busy == 1) {
        more = 0;
    } else {
        more = sfd_all_idle() != 1;
    }
    mwsfsvr_call_after();
    if (more != 1 && mwsfd_get_library()->waiting != 1) {
        mwsfsvr_call_idle();
    }
    return more;
}

int MWSFSVR_MainThrdProc(void *object)
{
    int more = 0;
    MwsfsvrParam *prm = &mwsfd_get_library()->prm;
    if (prm->server_on_main == 1) {
        more = mwsfsvr_exec();
    }
    return more;
}

int MWSFSVR_IdleThrdProc(void *object)
{
    int more = 0;
    MwsfsvrParam *prm = &mwsfd_get_library()->prm;
    if (prm->server_on_main != 1) {
        more = mwsfsvr_exec();
    }
    return more;
}
