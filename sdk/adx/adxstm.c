// ADXSTM stream pools and file server requests

#include <limits.h>
#include <sj.h>
#include <string.h>
#include <winbase.h>
#include "adx/adx_crs.h"
#include "adx/adxerr.h"
#include "adx/adxstm.h"
#include "adx/adxt.h"
#include "adx/cvfs.h"
#include "adx/sj.h"
#include "adx/svm.h"
#include "adx/adxstm/text.inc"
#include "adx/adxstm/values.inc"

#define DEF_REQ_RD_SCT 512 // the most sectors a new stream's read asks for
// a wait's sleep, in milliseconds, while another thread runs the file server
#define FSSVR_WAIT_MSEC 1

int adxstmf_rtim_num = ADXSTMF_RTIM_NUM_INITIAL;
int adxstmf_nrml_ofst = ADXSTMF_NRML_OFST_INITIAL;
int adxstmf_nrml_num = ADXSTMF_NRML_NUM_INITIAL;

int adxstm_init_count = 0;
int adxstmf_rtim_ofst = 0;
int adxstm_server_busy = 0; // 1 while a thread steps the streams
// consecutive read failures tolerated minus one. negative values allow
// unlimited retries. the count stays fixed
int adxstm_max_retries = 0;
// the steps that came to a read with no joint, or a joint with no table
int adxstm_sj_internal_error_cnt = 0;

// both pools. a pool is the num streams from index ofst, by its two variables
// above, which nothing changes
ADXSTM_OBJ adxstmf_obj[ADXSTM_OBJ_MAX];

int ADXSTM_Init(void)
{
    if (++adxstm_init_count == 1) {
        memset(adxstmf_obj, 0, sizeof(adxstmf_obj));
    }
    return 1;
}

void ADXSTM_Finish(void)
{
    if (--adxstm_init_count == 0) {
        memset(adxstmf_obj, 0, sizeof(adxstmf_obj));
    }
}

static void adxstmf_setup_handle_member(ADXSTM_OBJ *stm, CvFsFile *file,
                                        int ofst, int fsize, SJ_OBJ *sj)
{
    sj_lock();
    stm->stat = ADXSTM_STAT_STOP;
    stm->reading = 0;
    stm->sj = sj;
    stm->file = file;
    stm->ofst = ofst;
    stm->fsize = fsize;
    stm->fnsct = fsize / ADXSTM_SCT_SIZE + (fsize % ADXSTM_SCT_SIZE > 0);
    stm->maxsct = DEF_REQ_RD_SCT;
    stm->position = 0;
    stm->limit_sct = ADXSTM_SCT_ALL;
    stm->eossct = stm->fnsct;
    if (sj != 0) {
        stm->capacity = sj->vtbl->GetNumData(sj, SJ_LIN_DATA) +
                        sj->vtbl->GetNumData(sj, SJ_LIN_FREE);
        stm->rdsize = stm->capacity;
        stm->bufsize = stm->capacity;
    }
    stm->pause = 0;
    stm->used = 1;
    sj_unlock();
}

static ADXSTM_OBJ *adxstmf_create_realtime(CvFsFile *file, int ofst, int fsize,
                                           SJ_OBJ *sj)
{
    // @hack redundant: stm's null start, which nothing reads
    ADXSTM_OBJ *stm = 0;
    int i;
    for (i = 0; i < adxstmf_rtim_num; i++) {
        stm = &adxstmf_obj[adxstmf_rtim_ofst + i];
        if (stm->used == 0) {
            break;
        }
    }
    if (i == adxstmf_rtim_num) {
        return 0;
    }
    adxstmf_setup_handle_member(stm, file, ofst, fsize, sj);
    stm->realtime = 1;
    return stm;
}

static ADXSTM_OBJ *adxstmf_create_normal(CvFsFile *file, int ofst, int fsize,
                                         SJ_OBJ *sj)
{
    // @hack redundant: stm's null start, which nothing reads
    ADXSTM_OBJ *stm = 0;
    int i;
    for (i = 0; i < adxstmf_nrml_num; i++) {
        stm = &adxstmf_obj[adxstmf_nrml_ofst + i];
        if (stm->used == 0) {
            break;
        }
    }
    if (i == adxstmf_nrml_num) {
        return 0;
    }
    adxstmf_setup_handle_member(stm, file, ofst, fsize, sj);
    stm->realtime = 0;
    return stm;
}

int ADXSTM_GetStat(ADXSTM_OBJ *stm)
{
    int stat;
    ADXCRS_Lock();
    stat = stm->stat;
    ADXCRS_Unlock();
    return stat;
}

int ADXSTM_Seek(ADXSTM_OBJ *stm, int sct)
{
    int position;
    ADXCRS_Lock();
    stm->position = sct;
    if (sct > stm->fnsct) {
        stm->position = stm->fnsct;
    }
    position = stm->position;
    ADXCRS_Unlock();
    return position;
}

int ADXSTM_Tell(ADXSTM_OBJ *stm)
{
    int position;
    ADXCRS_Lock();
    if (stm->file != 0) {
        position = stm->position;
    } else {
        position = 0;
    }
    ADXCRS_Unlock();
    return position;
}

void ADXSTM_EntryEosFunc(ADXSTM_OBJ *stm, AdxstmEosFunc func, void *obj)
{
    ADXCRS_Lock();
    stm->eosfunc = func;
    stm->eosobj = obj;
    ADXCRS_Unlock();
}

void ADXSTM_SetEos(ADXSTM_OBJ *stm, int sct)
{
    ADXCRS_Lock();
    if (sct >= 0) {
        stm->eossct = sct;
    } else {
        stm->eossct = stm->fnsct;
    }
    ADXCRS_Unlock();
}

static __forceinline void adxstmf_retry_or_fail(ADXSTM_OBJ *stm)
{
    if (adxstm_max_retries >= 0 && stm->nretry > adxstm_max_retries) {
        stm->stat = ADXSTM_STAT_ERROR;
        return;
    }
    if (stm->nretry < INT_MAX) {
        stm->nretry++;
    }
}

// a reading stream's step: end the read that is out, or start the next
void adxstmf_read_exec(ADXSTM_OBJ *stm)
{
    SJ_OBJ *sj;
    int file_stat;
    int nbyte;
    int fnsct;
    int nsct;
    int held;
    SJCK ck;
    SJCK left;

    sj = stm->sj;
    file_stat = cvFsGetStat(stm->file);
    sj_lock();
    if (stm->reading == 1) {
        if (file_stat == CVFS_STAT_READEND) {
            stm->reading = 0;
            sj_unlock();
            nbyte = stm->rdsct * ADXSTM_SCT_SIZE;
            SJ_SplitChunk(&stm->ck, nbyte, &ck, &left);
            sj->vtbl->PutChunk(sj, SJ_LIN_DATA, &ck);
            sj->vtbl->UngetChunk(sj, SJ_LIN_FREE, &left);
            stm->position += stm->rdsct;
            stm->rdbyte += nbyte;
            stm->ck.data = 0;
            stm->ck.len = 0;
            // @hack spelling: save stm->fnsct in fnsct before eosfunc runs
            // instead of reading stm->fnsct in the test after the call
            fnsct = stm->fnsct;
            if (stm->position == stm->eossct && stm->eosfunc != 0) {
                stm->eosfunc(stm->eosobj);
            }
            // @hack type: cast stm->rdbyte to unsigned int before dividing
            // instead of using stm->rdbyte / ADXSTM_SCT_SIZE
            if (stm->position >= fnsct ||
                ((unsigned int)stm->rdbyte / ADXSTM_SCT_SIZE >=
                     stm->limit_sct &&
                 stm->limit_sct < ADXSTM_SCT_ALL)) {
                stm->stat = ADXSTM_STAT_READEND;
            }
            stm->nretry = 0;
        } else if (file_stat == CVFS_STAT_ERROR) {
            stm->reading = 0;
            sj_unlock();
            sj->vtbl->UngetChunk(sj, SJ_LIN_FREE, &stm->ck);
            stm->ck.data = 0;
            stm->ck.len = 0;
            adxstmf_retry_or_fail(stm);
        } else {
            sj_unlock();
        }
        return;
    }

    // the read counts as out from here, so that a stop asked for meanwhile is
    // left to the server
    stm->reading = 1;
    // @hack redundant: clearing ck, which is clear whenever no read is out
    stm->ck.data = 0;
    stm->ck.len = 0;
    sj_unlock();
    if (stm->pause == 1 || stm->stop_request == 1) {
        stm->reading = 0;
        return;
    }
    if (stm->fnsct == 0) {
        stm->rdsct = 0;
        stm->stat = ADXSTM_STAT_READEND;
        stm->reading = 0;
        return;
    }
    if (sj == 0 || sj->vtbl == 0) {
        stm->reading = 0;
        adxstm_sj_internal_error_cnt++;
        return;
    }
    // what isn't free is in the data line, or taken by sj's reader
    held = stm->capacity - sj->vtbl->GetNumData(sj, SJ_LIN_FREE);
    if (held >= stm->bufsize) {
        stm->reading = 0;
        return;
    }
    sj->vtbl->GetChunk(sj, SJ_LIN_FREE, stm->rdsize, &ck);
    nsct = ck.len / ADXSTM_SCT_SIZE;
    if (nsct >= stm->eossct - stm->position) {
        nsct = stm->eossct - stm->position;
    }
    if (nsct >= stm->fnsct - stm->position) {
        nsct = stm->fnsct - stm->position;
    }
    if (nsct >= stm->maxsct) {
        nsct = stm->maxsct;
    }
    cvFsSeek(stm->file, stm->ofst + stm->position, CVFS_SEEK_SET);
    // @hack spelling: write limit_sct less the sectors read in both the test,
    // cast to int, and the store to nsct, instead of using an int local
    if (stm->limit_sct != ADXSTM_SCT_ALL) {
        if (nsct >= (int)(stm->limit_sct - stm->rdbyte / ADXSTM_SCT_SIZE)) {
            nsct = stm->limit_sct - stm->rdbyte / ADXSTM_SCT_SIZE;
        }
    }
    stm->rdsct = cvFsReqRd(stm->file, nsct, ck.data);
    stm->ck.data = ck.data;
    stm->ck.len = ck.len;
    if (stm->rdsct > 0) {
        return;
    }
    // a zero-sector request or another pending read skips this request without
    // marking the stream failed
    sj->vtbl->UngetChunk(sj, SJ_LIN_FREE, &stm->ck);
    stm->ck.data = 0;
    stm->ck.len = 0;
    stm->reading = 0;
    // @bug logic: a request refused while another file reads leaves this file's
    // state as its last read left it. after a failed read, the refusal counts
    // as a second failure, and fails the stream without a retry
    if (cvFsGetStat(stm->file) == CVFS_STAT_ERROR) {
        adxstmf_retry_or_fail(stm);
    }
}

// a stream's step: while no read is out, stop, close and open as asked, in that
// order. then read
void adxstmf_stat_exec(ADXSTM_OBJ *stm)
{
    CvFsFile *file;
    int file_sectors;
    int file_bytes;

    if (stm->reading == 0) {
        if (stm->stop_request == 1) {
            stm->stop_request = 0;
            // a restart cancels the pending stop
            if (stm->started == 0) {
                stm->stat = ADXSTM_STAT_STOP;
            }
        }
        if (stm->close_request == 1) {
            if (stm->file != 0) {
                file = stm->file;
                stm->file = 0;
                cvFsClose(file);
            }
            stm->close_request = 0;
            stm->opened = 0;
        }
        sj_lock();
        if (stm->open_request == 1) {
            stm->opened = 1;
            sj_unlock();
            if (stm->file == 0) {
                stm->file = cvFsOpen(stm->fname, stm->dir, CVFS_OPEN_READ);
                if (stm->file == 0) {
                    ADXERR_CallErrFunc2(OPEN_FAILED_TEXT, stm->fname);
                    stm->opened = 0;
                    stm->open_request = 0;
                    stm->stat = ADXSTM_STAT_ERROR;
                    return;
                }
                cvFsSeek(stm->file, 0, CVFS_SEEK_END);
                file_sectors = cvFsTell(stm->file);
                // cvFsGetFileSize can't look in a directory record
                if (stm->dir == 0) {
                    file_bytes = cvFsGetFileSize(stm->fname);
                } else {
                    file_bytes = file_sectors * ADXSTM_SCT_SIZE;
                }
                cvFsSeek(stm->file, 0, CVFS_SEEK_SET);
                if (stm->fsize == ADXSTM_SCT_ALL * ADXSTM_SCT_SIZE) {
                    stm->fsize = file_bytes;
                    stm->fnsct = file_sectors;
                }
                if (stm->ofst > file_sectors) {
                    stm->ofst = file_sectors;
                }
                if (stm->ofst + stm->fnsct > file_sectors) {
                    stm->fnsct = file_sectors - stm->ofst;
                    stm->fsize = stm->fnsct * ADXSTM_SCT_SIZE;
                }
                ADXSTM_Seek(stm, 0);
                stm->open_request = 0;
            }
        } else {
            sj_unlock();
        }
        // @hack redundant: started is either 0 or 1, so clearing it
        // unconditionally has the same effect
        if (stm->started == 1) {
            stm->started = 0;
        }
    }
    if (stm->stat == ADXSTM_STAT_READING && stm->opened == 1) {
        adxstmf_read_exec(stm);
    }
}

void adxstm_exec_server(void)
{
    int i;
    if (SVM_TestAndSet(&adxstm_server_busy) == 0) {
        return;
    }
    for (i = 0; i < ADXSTM_OBJ_MAX; i++) {
        if (adxstmf_obj[i].used == 1) {
            adxstmf_stat_exec(&adxstmf_obj[i]);
        }
    }
    adxstm_server_busy = 0;
}

void adxstm_exec_cvfs_server(void)
{
    ADXCRS_Lock();
    cvFsExecServer();
    ADXCRS_Unlock();
}

int ADXSTM_SetBufSize(ADXSTM_OBJ *stm, int bufsize, int rdsize)
{
    ADXCRS_Lock();
    stm->bufsize = bufsize;
    stm->rdsize = rdsize;
    ADXCRS_Unlock();
    return 1;
}

int ADXSTM_SetReqRdSize(ADXSTM_OBJ *stm, int nsct)
{
    ADXCRS_Lock();
    stm->maxsct = nsct;
    ADXCRS_Unlock();
    return 1;
}

int ADXSTM_GetFileLen(ADXSTM_OBJ *stm)
{
    int fsize;
    ADXCRS_Lock();
    fsize = stm->fsize;
    ADXCRS_Unlock();
    return fsize;
}

int ADXSTM_GetFileSct(ADXSTM_OBJ *stm)
{
    int fnsct;
    ADXCRS_Lock();
    fnsct = stm->fnsct;
    ADXCRS_Unlock();
    return fnsct;
}

void ADXSTM_SetPause(ADXSTM_OBJ *stm, int pause)
{
    ADXCRS_Lock();
    stm->pause = pause;
    ADXCRS_Unlock();
}

static void adxstm_wait_until_open(ADXSTM_OBJ *stm)
{
    if (stm->fname == 0 || stm->file != 0) {
        return;
    }
    stm->open_request = 1;
    do {
        if (SVM_TestAndSet(&adxstm_server_busy) == 1) {
            adxstmf_stat_exec(stm);
            adxstm_server_busy = 0;
        }
    } while (stm->open_request != 0);
}

ADXSTM_OBJ *ADXSTM_Create(SJ_OBJ *sj, int pool)
{
    ADXSTM_OBJ *stm;
    ADXCRS_Lock();
    if (pool < ADXSTM_POOL_NORMAL) {
        stm = adxstmf_create_realtime(0, 0, 0, sj);
    } else {
        stm = adxstmf_create_normal(0, 0, 0, sj);
    }
    ADXCRS_Unlock();
    return stm;
}

void ADXSTM_BindFileNw(ADXSTM_OBJ *stm, const char *fname, void *dir,
                       int offset, int nsct)
{
    ADXCRS_Lock();
    sj_lock();
    stm->ofst = offset;
    stm->fsize = nsct * ADXSTM_SCT_SIZE;
    stm->fnsct = nsct;
    stm->fname = fname;
    stm->dir = dir;
    stm->open_request = 1;
    sj_unlock();
    ADXCRS_Unlock();
}

static void adxstm_bind_file(ADXSTM_OBJ *stm, const char *fname, void *dir,
                             int offset, int nsct)
{
    ADXSTM_BindFileNw(stm, fname, dir, offset, nsct);
    ADXT_ExecFsSvr();
    while (stm->open_request != 0) {
        if (adxt_fssvr_stat != ADXT_FSSVR_IDLE) {
            Sleep(FSSVR_WAIT_MSEC);
        }
        ADXT_ExecFsSvr();
    }
}

int ADXSTM_Start(ADXSTM_OBJ *stm)
{
    return ADXSTM_Start2(stm, ADXSTM_SCT_ALL);
}

int ADXSTM_Start2(ADXSTM_OBJ *stm, int nsct)
{
    ADXCRS_Lock();
    sj_lock();
    stm->rdbyte = 0;
    stm->nretry = 0;
    stm->stat = stm->fnsct == 0 ? ADXSTM_STAT_READEND : ADXSTM_STAT_READING;
    stm->reading = 0;
    stm->ck.data = 0;
    stm->ck.len = 0;
    stm->started = 1;
    stm->limit_sct = nsct;
    sj_unlock();
    ADXCRS_Unlock();
    return 1;
}

void ADXSTM_StopNw(ADXSTM_OBJ *stm)
{
    ADXCRS_Lock();
    sj_lock();
    if (stm->stat == ADXSTM_STAT_READING && stm->reading == 1) {
        stm->stop_request = 1;
        // @hack redundant: test stm->started == 1 before clearing it. started
        // holds only 0 or 1, so stm->started = 0 needs no test
        if (stm->started == 1) {
            stm->started = 0;
        }
    } else {
        stm->stat = ADXSTM_STAT_STOP;
    }
    sj_unlock();
    ADXCRS_Unlock();
}

static void adxstm_stop_and_wait(ADXSTM_OBJ *stm)
{
    ADXSTM_StopNw(stm);
    for (;;) {
        ADXT_ExecFsSvr();
        if (stm->stat == ADXSTM_STAT_STOP && stm->ck.data == 0) {
            break;
        }
        if (adxt_fssvr_stat != ADXT_FSSVR_IDLE) {
            Sleep(FSSVR_WAIT_MSEC);
        }
    }
}

void ADXSTM_ExecServer(void)
{
    ADXCRS_Lock();
    adxstm_exec_server();
    ADXCRS_Unlock();
}

void ADXSTM_SetSj(ADXSTM_OBJ *stm, SJ_OBJ *sj)
{
    ADXCRS_Lock();
    stm->sj = sj;
    sj_lock();
    stm->capacity = sj->vtbl->GetNumData(sj, SJ_LIN_DATA) +
                    sj->vtbl->GetNumData(sj, SJ_LIN_FREE);
    sj_unlock();
    stm->rdsize = stm->capacity;
    stm->bufsize = stm->capacity;
    ADXCRS_Unlock();
}

void ADXSTM_WaitOpen(ADXSTM_OBJ *stm)
{
    ADXCRS_Lock();
    adxstm_wait_until_open(stm);
    ADXCRS_Unlock();
}

void ADXSTM_BindFile(ADXSTM_OBJ *stm, const char *fname, void *dir, int offset,
                     int nsct)
{
    ADXCRS_Lock();
    adxstm_bind_file(stm, fname, dir, offset, nsct);
    ADXCRS_Unlock();
}

void ADXSTM_Stop(ADXSTM_OBJ *stm)
{
    ADXCRS_Lock();
    adxstm_stop_and_wait(stm);
    ADXCRS_Unlock();
}

void ADXSTM_ReleaseFileNw(ADXSTM_OBJ *stm)
{
    ADXCRS_Lock();
    ADXSTM_StopNw(stm);
    sj_lock();
    if (stm->opened == 1) {
        stm->close_request = 1;
    }
    stm->open_request = 0;
    sj_unlock();
    ADXCRS_Unlock();
}

static void adxstm_release_file(ADXSTM_OBJ *stm)
{
    ADXSTM_Stop(stm);
    ADXSTM_ReleaseFileNw(stm);
    while (stm->opened != 0) {
        ADXT_ExecFsSvr();
        if (adxt_fssvr_stat != ADXT_FSSVR_IDLE) {
            Sleep(FSSVR_WAIT_MSEC);
        }
    }
}

void ADXSTM_ReleaseFile(ADXSTM_OBJ *stm)
{
    ADXCRS_Lock();
    adxstm_release_file(stm);
    ADXCRS_Unlock();
}

void ADXSTM_Destroy(ADXSTM_OBJ *stm)
{
    ADXCRS_Lock();
    if (stm != 0) {
        ADXSTM_Stop(stm);
        ADXSTM_ReleaseFile(stm);
        // @hack redundant: the store to used, which the memset makes
        stm->used = 0;
        memset(stm, 0, sizeof(*stm));
    }
    ADXCRS_Unlock();
}
