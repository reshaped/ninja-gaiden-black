// ADXF file handles, ADXSTM reads, AFS partition loading and command history

#include <cri_adxf.h>
#include <limits.h>
#include <sj.h>
#include <string.h>
#include "adx/adx_crs.h"
#include "adx/adxerr.h"
#include "adx/adxf.h"
#include "adx/adxstm.h"
#include "adx/sj.h"
#include "adx/adxf/text.inc"

// sector buffer alignment in bytes for ADXF_LoadPartitionNw
#define SCT_BUF_ALIGN 32

// the buffer a partition load reads its header into, and its size in sectors
unsigned char *adxf_ldptnw_buf = 0;
int adxf_ldptnw_nsct = 0;

int adxf_ldptnw_ptid;
int adxf_ldptnw_stat;
ADXF_CMD_HSTRY adxf_cmd_hstry[ADXF_CMD_HSTRY_MAX];
int adxf_hstry_no;
int adxf_ocbi_fg;
short adxf_cmd_ncall[ADXF_CMD_NUM_MAX];
ADX_FS *adxf_ldptnw_hn;
int adxf_flno;
ADXF_PTINFO *adxf_ptinfo[ADXF_PART_MAX];
ADX_FS adxf_obj[ADXF_OBJ_MAX];

// ADXF_LoadPartitionNw's buffer: a sector from the first SCT_BUF_ALIGN
// boundary past its start
char adxf_sct_buf[ADXF_DEF_SCT_SIZE + SCT_BUF_ALIGN];

static int adxf_GetStat(ADX_FS *adxf)
{
    if (adxf == 0) {
        ADXERR_CallErrFunc1(GET_STAT_NULL_ADXF_TEXT);
        return ADXF_ERR_PRM;
    }
    return adxf->stat;
}

static int adxf_bytes_to_sectors(int bytes)
{
    int nsct = bytes / ADXF_DEF_SCT_SIZE;
    if (bytes % ADXF_DEF_SCT_SIZE > 0) {
        nsct++;
    }
    return nsct;
}

void adxf_SetCmdHstry(int cmdid, int fg, int prm0, int prm1, int prm2)
{
    ADXF_CMD_HSTRY *entry;
    adxf_hstry_no %= ADXF_CMD_HSTRY_MAX;
    entry = &adxf_cmd_hstry[adxf_hstry_no];
    if (fg == ADXF_HSTRY_ENTRY) {
        adxf_cmd_ncall[cmdid]++;
    }
    entry->cmdid = cmdid;
    entry->fg = fg;
    entry->ncall = adxf_cmd_ncall[cmdid];
    entry->prm[0] = prm0;
    entry->prm[1] = prm1;
    entry->prm[2] = prm2;
    adxf_hstry_no++;
}

int adxf_ChkPrmPt(int ptid, ADXF_PTINFO *ptinfo)
{
    if (ptid < 0 || ptid >= ADXF_PART_MAX) {
        ADXERR_CallErrFunc1(CHK_PRM_PT_RANGE_TEXT);
        return ADXF_ERR_PRM;
    }
    if (ptinfo == 0) {
        ADXERR_CallErrFunc1(CHK_PRM_PT_NULL_PTINFO_TEXT);
        return ADXF_ERR_PRM;
    }
    return ADXF_ERR_OK;
}

static ADX_FS *adxf_CreateAdxFs(void)
{
    ADX_FS *adxf;
    int i;
    adxf = 0;
    for (i = 0; i < ADXF_OBJ_MAX; i++) {
        if (adxf_obj[i].used == 0) {
            adxf = &adxf_obj[i];
            break;
        }
    }
    if (adxf == 0) {
        ADXERR_CallErrFunc1(CREATE_NO_HANDLE_TEXT);
        return 0;
    }
    adxf->stm = ADXSTM_Create(0, ADXSTM_POOL_NORMAL);
    if (adxf->stm == 0) {
        ADXERR_CallErrFunc1(CREATE_NO_STREAM_TEXT);
        return 0;
    }
    adxf->rdstpos = 0;
    adxf->rqsct = 0;
    adxf->rdsct = 0;
    adxf->sjflag = 0;
    adxf->sj = 0;
    adxf->stopping = 0;
    adxf->stat = ADXF_STAT_STOP;
    adxf->rqrdsct = ADXF_DEF_REQ_RD_SCT;
    adxf->used = 1;
    return adxf;
}

int adxf_SetFileInfoEx(ADX_FS *adxf, const char *fname, void *dir)
{
    if (fname == 0) {
        ADXERR_CallErrFunc1(SET_FILE_INFO_NULL_FNAME_TEXT);
        return ADXF_ERR_FATAL;
    }
    adxf->fname = fname;
    adxf->dir = dir;
    adxf->skpos = 0;
    ADXSTM_BindFile(adxf->stm, fname, dir, 0, ADXSTM_SCT_ALL);
    if (ADXSTM_GetStat(adxf->stm) == ADXSTM_STAT_ERROR) {
        ADXSTM_ReleaseFile(adxf->stm);
        return ADXF_ERR_FATAL;
    }
    adxf->fsize = ADXSTM_GetFileLen(adxf->stm);
    adxf->fnsct = ADXSTM_GetFileSct(adxf->stm);
    adxf->open_fnsct = adxf->fnsct;
    adxf->open_ofst = 0;
    return ADXF_ERR_OK;
}

static int adxf_SetFileInfoRange(ADX_FS *adxf, const char *fname, void *dir,
                                 int ofst, int nsct)
{
    adxf->ofst = ofst;
    adxf->open_ofst = ofst;
    adxf->dir = dir;
    adxf->fname = fname;
    adxf->open_fnsct = nsct;
    adxf->skpos = 0;
    ADXSTM_BindFile(adxf->stm, fname, dir, ofst, nsct);
    if (ADXSTM_GetStat(adxf->stm) == ADXSTM_STAT_ERROR) {
        ADXSTM_ReleaseFile(adxf->stm);
        return ADXF_ERR_FATAL;
    }
    adxf->fnsct = nsct;
    adxf->fsize = nsct * ADXF_DEF_SCT_SIZE;
    return ADXF_ERR_OK;
}

void adxf_CloseSjStm(ADX_FS *adxf)
{
    SJ_OBJ *sj;
    if (adxf->sj != 0 && adxf->sjflag == 0) {
        if (adxf_ocbi_fg == 1) {
            ADXF_Ocbi(adxf->buf, adxf->bsize);
        }
        sj = adxf->sj;
        adxf->sj = 0;
        sj->vtbl->Destroy(sj);
    }
}

// start ADXF_ReadSj32's or ADXF_ReadNw's request, and return its sectors
int adxf_read_sj32(ADX_FS *adxf, int nsct, SJ_OBJ *sj)
{
    int rqsct;
    int result;
    if (ADXSTM_GetStat(adxf->stm) != ADXSTM_STAT_STOP) {
        ADXSTM_Stop(adxf->stm);
    }
    sj_lock();
    adxf->rdstpos = adxf->ofst + adxf->skpos;
    rqsct = adxf->fnsct - adxf->skpos;
    if (nsct < rqsct) {
        rqsct = nsct;
    }
    adxf->rqsct = rqsct;
    adxf->rdsct = 0;
    if (rqsct == 0) {
        adxf->stat = ADXF_STAT_READEND;
        result = 0;
    } else {
        ADXSTM_SetEos(adxf->stm, ADXSTM_EOS_RANGE_END);
        ADXSTM_SetSj(adxf->stm, sj);
        ADXSTM_SetReqRdSize(adxf->stm, adxf->rqrdsct);
        adxf->stat = ADXF_STAT_READING;
        adxf->stopping = 0;
        ADXSTM_SetPause(adxf->stm, 0);
        ADXSTM_Seek(adxf->stm, adxf->skpos);
        ADXSTM_Start2(adxf->stm, adxf->rqsct);
        result = adxf->rqsct;
    }
    sj_unlock();
    return result;
}

static int adxf_ReadSj32(ADX_FS *adxf, int nsct, SJ_OBJ *sj)
{
    int result;
    if (adxf == 0) {
        ADXERR_CallErrFunc1(READ_SJ32_NULL_ADXF_TEXT);
        return ADXF_ERR_PRM;
    }
    if (nsct < 0) {
        ADXERR_CallErrFunc1(READ_SJ32_NEGATIVE_NSCT_TEXT);
        return ADXF_ERR_PRM;
    }
    if (sj == 0) {
        ADXERR_CallErrFunc1(READ_SJ32_NULL_SJ_TEXT);
        return ADXF_ERR_PRM;
    }
    if (adxf->stat == ADXF_STAT_READING) {
        return 0;
    }
    result = adxf_read_sj32(adxf, nsct, sj);
    adxf->sjflag = 1;
    return result;
}

static int adxf_ReadNw32(ADX_FS *adxf, int nsct, void *buf)
{
    SJ_OBJ *sj;
    int bsize;
    int result;
    adxf_SetCmdHstry(ADXF_CMD_READ_NW32, ADXF_HSTRY_ENTRY, (int)adxf, nsct,
                     (int)buf);
    if (adxf == 0) {
        ADXERR_CallErrFunc1(READ_NW32_NULL_ADXF_TEXT);
        return ADXF_ERR_PRM;
    }
    if (nsct < 0) {
        ADXERR_CallErrFunc1(READ_NW32_NEGATIVE_NSCT_TEXT);
        return ADXF_ERR_PRM;
    }
    if (buf == 0) {
        ADXERR_CallErrFunc1(READ_NW32_NULL_BUF_TEXT);
        return ADXF_ERR_PRM;
    }
    if (adxf->stat == ADXF_STAT_READING) {
        return 0;
    }
    if (adxf->sj != 0) {
        ADXERR_CallErrFunc1(READ_NW32_SJ_LEFT_TEXT);
        return ADXF_ERR_FATAL;
    }
    bsize = nsct * ADXF_DEF_SCT_SIZE;
    sj = SJRBF_Create(buf, bsize, 0);
    if (sj == 0) {
        return ADXF_ERR_INTERNAL;
    }
    sj_lock();
    adxf->buf = buf;
    adxf->bsize = bsize;
    adxf->sj = sj;
    if (adxf_ocbi_fg == 1) {
        ADXF_Ocbi(buf, bsize);
    }
    sj_unlock();
    result = adxf_read_sj32(adxf, nsct, adxf->sj);
    if (result <= 0) {
        sj_lock();
        if (adxf->sj != 0) {
            adxf->sj->vtbl->Destroy(adxf->sj);
            adxf->sj = 0;
        }
        sj_unlock();
    }
    adxf->sjflag = 0;
    adxf_SetCmdHstry(ADXF_CMD_READ_NW32, ADXF_HSTRY_EXIT, (int)adxf, nsct,
                     (int)buf);
    return result;
}

// required buffer alignment in bytes for ADXF_ReadNw
#define READ_BUF_ALIGN 4

static int adxf_ReadNw(ADX_FS *adxf, int nsct, void *buf)
{
    if (((int)buf & (READ_BUF_ALIGN - 1)) != 0) {
        ADXERR_CallErrFunc1(READ_NW_MISALIGNED_TEXT);
        return ADXF_ERR_PRM;
    }
    return adxf_ReadNw32(adxf, nsct, buf);
}

static int adxf_Stop(ADX_FS *adxf)
{
    adxf_SetCmdHstry(ADXF_CMD_STOP, ADXF_HSTRY_ENTRY, (int)adxf,
                     ADXF_HSTRY_NO_PRM, ADXF_HSTRY_NO_PRM);
    if (adxf == 0) {
        ADXERR_CallErrFunc1(STOP_NULL_ADXF_TEXT);
        return ADXF_ERR_PRM;
    }
    if (adxf->stat == ADXF_STAT_STOP) {
        return adxf->skpos;
    }
    if (adxf->stat == ADXF_STAT_READEND) {
        adxf->stat = ADXF_STAT_STOP;
        return adxf->skpos;
    }
    if (adxf->stm == 0) {
        ADXERR_CallErrFunc1(STOP_NULL_STM_TEXT);
        return ADXF_ERR_FATAL;
    }
    ADXSTM_Stop(adxf->stm);
    sj_lock();
    adxf->rdsct = ADXSTM_Tell(adxf->stm) - adxf->skpos;
    adxf_CloseSjStm(adxf);
    adxf->stat = ADXF_STAT_STOP;
    sj_unlock();
    adxf_SetCmdHstry(ADXF_CMD_STOP, ADXF_HSTRY_EXIT, (int)adxf,
                     ADXF_HSTRY_NO_PRM, ADXF_HSTRY_NO_PRM);
    return adxf->skpos;
}

void adxf_ExecOne(ADX_FS *adxf)
{
    if (adxf->stat == ADXF_STAT_READING) {
        adxf->stat = ADXSTM_GetStat(adxf->stm);
        adxf->rdsct = ADXSTM_Tell(adxf->stm) - adxf->skpos;
        if (adxf->stat == ADXF_STAT_READEND || adxf->stat == ADXF_STAT_ERROR) {
            adxf->skpos += adxf->rdsct;
            adxf_CloseSjStm(adxf);
        }
    }
    if (adxf->stopping == 1 && ADXSTM_GetStat(adxf->stm) == ADXSTM_STAT_STOP) {
        adxf->rdsct = ADXSTM_Tell(adxf->stm) - adxf->skpos;
        adxf_CloseSjStm(adxf);
        adxf->stat = ADXF_STAT_STOP;
        adxf->stopping = 0;
    }
}

static void adxf_ExecServer(void)
{
    int i;
    ADX_FS *adxf;
    sj_lock();
    for (i = 0; i < ADXF_OBJ_MAX; i++) {
        adxf = &adxf_obj[i];
        if (adxf->used == 1) {
            adxf_ExecOne(adxf);
        }
    }
    sj_unlock();
}

static int adxf_GetFsizeByte(ADX_FS *adxf)
{
    if (adxf == 0) {
        ADXERR_CallErrFunc1(GET_FSIZE_NULL_ADXF_TEXT);
        return ADXF_ERR_PRM;
    }
    // for an open-ended read, fsize represents ADXSTM_SCT_ALL sectors in bytes.
    // only the stream knows the actual file size
    if (adxf->fsize >= ADXSTM_SCT_ALL * ADXSTM_SCT_SIZE) {
        ADXSTM_WaitOpen(adxf->stm);
        if (ADXSTM_GetStat(adxf->stm) == ADXSTM_STAT_ERROR) {
            return ADXF_ERR_STM_OPEN;
        }
        adxf->fsize = ADXSTM_GetFileLen(adxf->stm);
    }
    return adxf->fsize;
}

int adxf_ChkPrmGfr(int ptid, int flid)
{
    if (ptid < 0 || ptid >= ADXF_PART_MAX || adxf_ptinfo[ptid] == 0) {
        ADXERR_CallErrFunc1(CHK_PRM_GFR_PTID_TEXT);
        return ADXF_ERR_PRM;
    }
    if (flid < 0 || flid >= adxf_ptinfo[ptid]->nfile) {
        ADXERR_CallErrFunc1(CHK_PRM_GFR_FLID_RANGE_TEXT);
        return ADXF_ERR_PRM;
    }
    return ADXF_ERR_OK;
}

// also store the file size in *fsize. sector tables report a byte count rounded
// to whole sectors
static int adxf_GetFnameRangeEx(int ptid, int flid, char *fname, void **dir,
                                int *ofst, int *fnsct, int *fsize)
{
    ADXF_PTINFO *ptinfo;
    int result;
    int start;
    int i;
    int *top32;
    int *sizes32;
    unsigned short *top16;
    unsigned short *sizes16;
    result = adxf_ChkPrmGfr(ptid, flid);
    if (result < 0) {
        *dir = 0;
        *ofst = -1;
        *fnsct = -1;
        *fsize = -1;
        return result;
    }
    ptinfo = adxf_ptinfo[ptid];
    if (ptinfo->wide == 1) {
        top32 = &ptinfo->top.l[0];
        sizes32 = top32 + 1;
        start = adxf_bytes_to_sectors(*top32);
        for (i = 0; i < flid; i++) {
            start += adxf_bytes_to_sectors(sizes32[i]);
        }
        *fnsct = adxf_bytes_to_sectors(sizes32[flid]);
        *fsize = sizes32[flid];
    } else {
        top16 = &ptinfo->top.w[0];
        sizes16 = top16 + 1;
        start = *top16;
        for (i = 0; i < flid; i++) {
            start += sizes16[i];
        }
        *fnsct = sizes16[flid];
        *fsize = sizes16[flid] * ADXF_DEF_SCT_SIZE;
    }
    strncpy(fname, ptinfo->fname, ADXF_FNAME_MAX);
    *dir = ptinfo->curdir;
    *ofst = ptinfo->ofst + start;
    return result;
}

int adxf_SetAfsFileInfo(ADX_FS *adxf, int ptid, int flid)
{
    char fname[ADXF_FNAME_MAX];
    void *dir;
    int ofst;
    int fnsct;
    int fsize;
    if (adxf_GetFnameRangeEx(ptid, flid, fname, &dir, &ofst, &fnsct, &fsize) <
        0) {
        return ADXF_ERR_PRM;
    }
    adxf->ofst = ofst;
    adxf->dir = dir;
    // the handle borrows the partition's name, since fname is a local
    adxf->fname = adxf_ptinfo[ptid]->fname;
    adxf->open_ofst = ofst;
    adxf->open_fnsct = fnsct;
    adxf->skpos = 0;
    ADXSTM_BindFile(adxf->stm, adxf->fname, dir, ofst, fnsct);
    if (ADXSTM_GetStat(adxf->stm) == ADXSTM_STAT_ERROR) {
        ADXSTM_ReleaseFile(adxf->stm);
        return ADXF_ERR_FATAL;
    }
    adxf->fnsct = fnsct;
    adxf->fsize = fsize;
    return ADXF_ERR_OK;
}

static void adxf_Close(ADX_FS *adxf)
{
    ADXSTM_OBJ *stm;
    adxf_SetCmdHstry(ADXF_CMD_CLOSE, ADXF_HSTRY_ENTRY, (int)adxf,
                     ADXF_HSTRY_NO_PRM, ADXF_HSTRY_NO_PRM);
    if (adxf == 0) {
        return;
    }
    if (adxf->stat == ADXF_STAT_READING) {
        adxf_Stop(adxf);
    }
    stm = adxf->stm;
    if (stm != 0) {
        adxf->used = 0;
        adxf->stm = 0;
        ADXSTM_ReleaseFile(stm);
        ADXSTM_Destroy(stm);
    }
    memset(adxf, 0, sizeof(ADX_FS));
    adxf_SetCmdHstry(ADXF_CMD_CLOSE, ADXF_HSTRY_EXIT, (int)adxf,
                     ADXF_HSTRY_NO_PRM, ADXF_HSTRY_NO_PRM);
}

int ADXF_ReadSj32(ADX_FS *adxf, int nsct, SJ_OBJ *sj)
{
    int result;
    ADXCRS_Lock();
    result = adxf_ReadSj32(adxf, nsct, sj);
    ADXCRS_Unlock();
    return result;
}

int ADXF_ReadNw(ADX_FS *adxf, int nsct, void *buf)
{
    int result;
    ADXCRS_Lock();
    result = adxf_ReadNw(adxf, nsct, buf);
    ADXCRS_Unlock();
    return result;
}

int ADXF_Stop(ADX_FS *adxf)
{
    int result;
    ADXCRS_Lock();
    result = adxf_Stop(adxf);
    ADXCRS_Unlock();
    return result;
}

void ADXF_ExecServer(void)
{
    ADXCRS_Lock();
    adxf_ExecServer();
    ADXCRS_Unlock();
}

int ADXF_GetFsizeByte(ADX_FS *adxf)
{
    int result;
    ADXCRS_Lock();
    result = adxf_GetFsizeByte(adxf);
    ADXCRS_Unlock();
    return result;
}

int ADXF_GetStat(ADX_FS *adxf)
{
    int result;
    ADXCRS_Lock();
    result = adxf_GetStat(adxf);
    ADXCRS_Unlock();
    return result;
}

int ADXF_GetFnameRangeEx(int ptid, int flid, char *fname, void **dir, int *ofst,
                         int *fnsct)
{
    int result;
    int fsize;
    ADXCRS_Lock();
    result = adxf_GetFnameRangeEx(ptid, flid, fname, dir, ofst, fnsct, &fsize);
    ADXCRS_Unlock();
    return result;
}

static void adxf_CloseLdptnwHn(void)
{
    adxf_Close(adxf_ldptnw_hn);
    adxf_ldptnw_hn = 0;
    adxf_flno = 0;
    adxf_ldptnw_nsct = 0;
}

static void adxf_stop_partition_load(void)
{
    if (adxf_ldptnw_hn != 0 && adxf_ldptnw_ptid >= 0) {
        if (adxf_GetStat(adxf_ldptnw_hn) != ADXF_STAT_STOP) {
            adxf_Stop(adxf_ldptnw_hn);
        }
        // @bug logic: stopping leaves adxf_ldptnw_stat unchanged. if it still
        // holds ADXF_STAT_READING, adxf_load_partition rejects all subsequent
        // loads as concurrent until the outermost ADXF_Finish
        adxf_CloseLdptnwHn();
    }
}

// an AFS archive's header is little-endian words: a signature, the count of
// files, and each file's offset and size. it is read a buffer at a time
#define AFS_WORD_BYTES 4
#define AFS_NFILE_AT 4 // the byte the count starts at
#define AFS_TOP_AT 8 // the byte the first offset starts at
#define AFS_PAIR_WORDS 2 // a file's offset and size
// the word of the first size in the first buffer, and in each later one
#define AFS_FIRST_SIZE_WORD 3
#define AFS_NEXT_SIZE_WORD 1

#define LE32(p) ((((((p)[3] << 8) | (p)[2]) << 8) | (p)[1]) << 8 | (p)[0])

static int adxf_GetPtStat(int ptid)
{
    // @hack redundant: each pointer first set to null, in this order,
    // though every path sets the pointers it reads
    unsigned short *sizes16 = 0;
    unsigned short *top16 = 0;
    int *sizes32 = 0;
    int *top32 = 0;
    ADXF_PTINFO *ptinfo;
    int nfile;
    int word;
    int nword;
    int fsize;
    int fnsct;
    if (ptid != adxf_ldptnw_ptid) {
        ADXERR_CallErrFunc1(GET_PT_STAT_PTID_TEXT);
        return ADXF_ERR_PRM;
    }
    if (adxf_ldptnw_hn == 0 && adxf_ldptnw_ptid != ADXF_LDPTNW_NONE) {
        return adxf_ldptnw_stat;
    }
    adxf_ldptnw_stat = adxf_GetStat(adxf_ldptnw_hn);
    if (adxf_ldptnw_stat != ADXF_STAT_READEND) {
        return adxf_ldptnw_stat;
    }
    ptinfo = adxf_ptinfo[ptid];
    if (ptinfo->wide == 1) {
        top32 = &ptinfo->top.l[0];
        sizes32 = top32 + 1;
    } else {
        top16 = &ptinfo->top.w[0];
        sizes16 = top16 + 1;
    }
    if (ptinfo->nfile == 0) {
        if (memcmp(adxf_ldptnw_buf, AFS_SIGNATURE_TEXT,
                   sizeof(AFS_SIGNATURE_TEXT) - 1) != 0) {
            ADXERR_CallErrFunc1(GET_PT_STAT_NOT_AFS_TEXT);
            adxf_ldptnw_stat = ADXF_STAT_ERROR;
            adxf_CloseLdptnwHn();
            return adxf_ldptnw_stat;
        }
        nfile = LE32(adxf_ldptnw_buf + AFS_NFILE_AT);
        // @bug logic: ADXF_FILE_MAX passes the check but wraps to zero in the
        // 16-bit nentry field. the load stops after reading one size and lists
        // no files
        if (nfile > ADXF_FILE_MAX) {
            ADXERR_CallErrFunc1(GET_PT_STAT_NFILE_TEXT);
            adxf_ldptnw_stat = ADXF_STAT_ERROR;
            adxf_CloseLdptnwHn();
            return adxf_ldptnw_stat;
        }
        ptinfo->nentry =
            (unsigned short)(adxf_ldptnw_buf[AFS_NFILE_AT + 1] << 8 |
                             adxf_ldptnw_buf[AFS_NFILE_AT]);
        ptinfo->nfile = ptinfo->nentry;
        if (ptinfo->wide == 1) {
            ptinfo->size =
                (sizeof(ADXF_PTINFO) + (ptinfo->nfile + 1) * sizeof(int)) /
                sizeof(int) * sizeof(int);
        } else {
            ptinfo->size =
                (sizeof(ADXF_PTINFO) + ptinfo->nfile * sizeof(short)) /
                sizeof(int) * sizeof(int);
        }
        if (ptinfo->wide == 1) {
            *top32 = LE32(adxf_ldptnw_buf + AFS_TOP_AT);
        } else {
            *top16 = LE32(adxf_ldptnw_buf + AFS_TOP_AT) / ADXF_DEF_SCT_SIZE;
        }
        word = AFS_FIRST_SIZE_WORD;
    } else {
        word = AFS_NEXT_SIZE_WORD;
    }
    nword = adxf_ldptnw_nsct * ADXF_DEF_SCT_SIZE / AFS_WORD_BYTES;
    for (; word < nword; word += AFS_PAIR_WORDS) {
        if (ptinfo->wide == 1) {
            sizes32[adxf_flno] = LE32(adxf_ldptnw_buf + word * AFS_WORD_BYTES);
        } else {
            fsize = LE32(adxf_ldptnw_buf + word * AFS_WORD_BYTES);
            fnsct = adxf_bytes_to_sectors(fsize);
            if ((fnsct & ~USHRT_MAX) != 0) {
                ADXERR_CallErrFunc1(GET_PT_STAT_FILE_SIZE_TEXT);
                adxf_ldptnw_stat = ADXF_STAT_ERROR;
                adxf_CloseLdptnwHn();
                return adxf_ldptnw_stat;
            }
            sizes16[adxf_flno] = fnsct;
        }
        adxf_flno++;
        if (adxf_flno >= ptinfo->nfile) {
            adxf_ldptnw_stat = ADXF_STAT_READEND;
            adxf_CloseLdptnwHn();
            break;
        }
    }
    if (word >= nword) {
        if (adxf_ReadNw(adxf_ldptnw_hn, adxf_ldptnw_nsct, adxf_ldptnw_buf) <
            0) {
            adxf_ldptnw_stat = ADXF_STAT_ERROR;
            adxf_CloseLdptnwHn();
            return adxf_ldptnw_stat;
        }
        adxf_ldptnw_stat = adxf_ldptnw_hn->stat;
    }
    return adxf_ldptnw_stat;
}

static ADX_FS *adxf_Open(const char *fname, void *dir)
{
    ADX_FS *adxf;
    adxf_SetCmdHstry(ADXF_CMD_OPEN, ADXF_HSTRY_ENTRY, (int)fname, (int)dir,
                     ADXF_HSTRY_NO_PRM);
    adxf = adxf_CreateAdxFs();
    if (adxf != 0) {
        if (adxf_SetFileInfoEx(adxf, fname, dir) < 0) {
            adxf_Close(adxf);
            adxf = 0;
        }
    }
    adxf_SetCmdHstry(ADXF_CMD_OPEN, ADXF_HSTRY_EXIT, (int)fname, (int)dir,
                     ADXF_HSTRY_NO_PRM);
    return adxf;
}

static ADX_FS *adxf_OpenRange(const char *fname, void *dir, int ofst, int nsct)
{
    ADX_FS *adxf;
    adxf_SetCmdHstry(ADXF_CMD_OPEN, ADXF_HSTRY_ENTRY, (int)fname, (int)dir,
                     ADXF_HSTRY_NO_PRM);
    adxf = adxf_CreateAdxFs();
    if (adxf != 0) {
        if (adxf_SetFileInfoRange(adxf, fname, dir, ofst, nsct) < 0) {
            adxf_Close(adxf);
            adxf = 0;
        }
    }
    adxf_SetCmdHstry(ADXF_CMD_OPEN, ADXF_HSTRY_EXIT, (int)fname, (int)dir,
                     ADXF_HSTRY_NO_PRM);
    return adxf;
}

static ADX_FS *adxf_OpenAfs(int ptid, int flid)
{
    ADX_FS *adxf;
    adxf_SetCmdHstry(ADXF_CMD_OPEN_AFS, ADXF_HSTRY_ENTRY, ptid, flid,
                     ADXF_HSTRY_NO_PRM);
    adxf = adxf_CreateAdxFs();
    if (adxf != 0) {
        if (adxf_SetAfsFileInfo(adxf, ptid, flid) < 0) {
            adxf_Close(adxf);
            adxf = 0;
        }
    }
    adxf_SetCmdHstry(ADXF_CMD_OPEN_AFS, ADXF_HSTRY_EXIT, ptid, flid,
                     ADXF_HSTRY_NO_PRM);
    return adxf;
}

void ADXF_Close(ADX_FS *adxf)
{
    ADXCRS_Lock();
    adxf_Close(adxf);
    ADXCRS_Unlock();
}

void ADXF_CloseAll(void)
{
    int i;
    ADX_FS *adxf;
    ADXCRS_Lock();
    for (i = 0; i < ADXF_OBJ_MAX; i++) {
        adxf = &adxf_obj[i];
        if (adxf->used == 1) {
            adxf_Close(adxf);
        }
    }
    ADXCRS_Unlock();
}

int ADXF_GetFsizeSct(ADX_FS *adxf)
{
    int fnsct;
    ADXCRS_Lock();
    // @bug logic: ADXF_ERR_STM_OPEN from adxf_GetFsizeByte rounds to 0
    // sectors. the call returns 0 and keeps it as fnsct
    fnsct =
        (adxf_GetFsizeByte(adxf) + ADXF_DEF_SCT_SIZE - 1) / ADXF_DEF_SCT_SIZE;
    // @bug memory: adxf_GetFsizeByte reports a null adxf, and this store
    // then writes through it
    adxf->fnsct = fnsct;
    ADXCRS_Unlock();
    return fnsct;
}

// load nsct sectors from fname at sector ofst. a null fname selects file
// afs_flid in partition afs_ptid. each header read fills tmpbuf with as many
// whole sectors as tbsize bytes allow
int adxf_load_partition(int ptid, int afs_ptid, int afs_flid, const char *fname,
                        void *dir, int ofst, int nsct, ADXF_PTINFO *ptinfo,
                        void *tmpbuf, int tbsize, int wide)
{
    int result;
    int file_ofst;
    int file_fnsct;
    int file_fsize;
    if (adxf_ldptnw_stat == ADXF_STAT_READING) {
        ADXERR_CallErrFunc1(LOAD_PT_PARALLEL_TEXT);
        return ADXF_ERR_FATAL;
    }
    if (adxf_ldptnw_hn != 0) {
        adxf_Close(adxf_ldptnw_hn);
        adxf_ldptnw_hn = 0;
    }
    adxf_ldptnw_ptid = ADXF_LDPTNW_NONE;
    adxf_ldptnw_stat = ADXF_STAT_STOP;
    if (tmpbuf == 0) {
        ADXERR_CallErrFunc1(LOAD_PT_NULL_TMPBUF_TEXT);
        adxf_ldptnw_stat = ADXF_STAT_ERROR;
        return ADXF_ERR_PRM;
    }
    if (tbsize <= 0) {
        ADXERR_CallErrFunc1(LOAD_PT_TBSIZE_TEXT);
        adxf_ldptnw_stat = ADXF_STAT_ERROR;
        return ADXF_ERR_PRM;
    }
    result = adxf_ChkPrmPt(ptid, ptinfo);
    if (result < 0) {
        adxf_ldptnw_stat = ADXF_STAT_ERROR;
        return result;
    }
    // @bug logic: the test can't pass, since adxf_ldptnw_ptid was set to
    // ADXF_LDPTNW_NONE above
    if (adxf_ldptnw_ptid >= 0) {
        ADXERR_CallErrFunc1(LOAD_PT_MULTI_TEXT);
        adxf_ldptnw_stat = ADXF_STAT_ERROR;
        return ADXF_ERR_FATAL;
    }
    adxf_flno = 0;
    adxf_ldptnw_ptid = ptid;
    adxf_ldptnw_stat = ADXF_STAT_READING;
    memset(ptinfo, 0, sizeof(ADXF_PTINFO));
    adxf_ptinfo[ptid] = ptinfo;
    // @hack redundant: the store to next, which memset has just cleared
    ptinfo->next = 0;
    if (fname == 0) {
        adxf_ldptnw_hn = adxf_OpenAfs(afs_ptid, afs_flid);
        if (adxf_ldptnw_hn == 0) {
            ADXERR_CallErrFunc1(LOAD_PT_OPEN_TEXT);
            adxf_ldptnw_stat = ADXF_STAT_ERROR;
            return ADXF_ERR_FATAL;
        }
        result = adxf_GetFnameRangeEx(afs_ptid, afs_flid, ptinfo->fname, &dir,
                                      &file_ofst, &file_fnsct, &file_fsize);
        if (result < 0) {
            adxf_ldptnw_stat = ADXF_STAT_ERROR;
            return result;
        }
        ptinfo->ofst = file_ofst;
    } else {
        adxf_ldptnw_hn = adxf_OpenRange(fname, dir, ofst, nsct);
        if (adxf_ldptnw_hn == 0) {
            ADXERR_CallErrFunc1(LOAD_PT_OPEN_TEXT);
            adxf_ldptnw_stat = ADXF_STAT_ERROR;
            return ADXF_ERR_FATAL;
        }
        strncpy(ptinfo->fname, fname, ADXF_FNAME_MAX);
        ptinfo->ofst = ofst;
    }
    ptinfo->curdir = dir;
    ptinfo->wide = wide;
    // @hack redundant: the store to type, which memset has cleared
    ptinfo->type = 0;
    adxf_ldptnw_buf = tmpbuf;
    adxf_ldptnw_nsct = tbsize / ADXF_DEF_SCT_SIZE;
    result = adxf_ReadNw(adxf_ldptnw_hn, adxf_ldptnw_nsct, tmpbuf);
    if (result < 0) {
        // @bug memory: the handle is closed and freed, but adxf_ldptnw_hn
        // still points at it. ADXF_GetPtStat then returns its state, 0 while
        // it is free, in place of ADXF_STAT_ERROR. ADXF_StopPtLd and the next
        // load close it again, whoever has opened it since
        adxf_Close(adxf_ldptnw_hn);
        adxf_ldptnw_stat = ADXF_STAT_ERROR;
        return result;
    }
    // @hack redundant: the store to nfile, which memset has cleared
    ptinfo->nfile = 0;
    return ADXF_ERR_OK;
}

void ADXF_StopPtLd(void)
{
    ADXCRS_Lock();
    adxf_stop_partition_load();
    ADXCRS_Unlock();
}

ADX_FS *ADXF_Open(const char *fname, void *dir)
{
    ADX_FS *adxf;
    ADXCRS_Lock();
    adxf = adxf_Open(fname, dir);
    ADXCRS_Unlock();
    return adxf;
}

ADX_FS *ADXF_OpenAfs(int ptid, int flid)
{
    ADX_FS *adxf;
    ADXCRS_Lock();
    adxf = adxf_OpenAfs(ptid, flid);
    ADXCRS_Unlock();
    return adxf;
}

int ADXF_GetPtStat(int ptid)
{
    int result;
    ADXCRS_Lock();
    result = adxf_GetPtStat(ptid);
    ADXCRS_Unlock();
    return result;
}

int ADXF_LoadPartitionNw(int ptid, const char *fname, void *dir,
                         ADXF_PTINFO *ptinfo)
{
    int result;
    ADXCRS_Lock();
    result = adxf_load_partition(
        ptid, 0, 0, fname, dir, 0, ADXSTM_SCT_ALL, ptinfo,
        (void *)(((unsigned int)adxf_sct_buf + SCT_BUF_ALIGN) &
                 ~(SCT_BUF_ALIGN - 1)),
        ADXF_DEF_SCT_SIZE, 0);
    ADXCRS_Unlock();
    return result;
}
