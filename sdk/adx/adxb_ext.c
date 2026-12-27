// ADXB can delegate AHX and ADXB_FORMAT_EXT streams to external decoders. this
// build installs neither hook

#include <limits.h>
#include <sj.h>
#include "adx/adxb.h"

typedef void (*AdxbExtInSjFunc)(void *ext, SJ_OBJ *sj);
typedef void (*AdxbExtTermSupplyFunc)(void *ext);
typedef void (*AdxbExtExecFunc)(ADXB_OBJ *adxb);
typedef void (*AdxbAhxInSjFunc)(void *ahx, SJ_OBJ *sj);
typedef void (*AdxbAhxDecSmplFunc)(void *ahx, int nsmpl);
typedef void (*AdxbAhxTermSupplyFunc)(void *ahx);
typedef void (*AdxbAhxExecFunc)(ADXB_OBJ *adxb);

AdxbExtInSjFunc adxb_ext_in_sj_func = 0;

AdxbExtTermSupplyFunc adxb_ext_term_supply_func = 0;

AdxbExtExecFunc adxb_ext_exec_func = 0;

AdxbAhxInSjFunc adxb_ahx_in_sj_func = 0;

AdxbAhxDecSmplFunc adxb_ahx_dec_smpl_func = 0;

AdxbAhxTermSupplyFunc adxb_ahx_term_supply_func = 0;

AdxbAhxExecFunc adxb_ahx_exec_func = 0;

void ADXB_SetExtInSj(ADXB_OBJ *adxb, SJ_OBJ *sj)
{
    if (adxb->ext != 0) {
        adxb_ext_in_sj_func(adxb->ext, sj);
    }
}

void ADXB_SetExtDecSmpl(ADXB_OBJ *adxb, int nsmpl)
{
    adxb->ext_maxsmpl = nsmpl;
    adxb->ext_maxblk = nsmpl / ADXB_EXT_MAXBLK_SMPL;
}

void ADXB_ExtTermSupply(ADXB_OBJ *adxb)
{
    if (adxb->ext != 0) {
        adxb_ext_term_supply_func(adxb->ext);
    }
}

void adxb_exec_ext(ADXB_OBJ *adxb)
{
    if (adxb->ext != 0) {
        adxb_ext_exec_func(adxb);
    }
}

// the rate and the block given to a stream taken for ADXB_FORMAT_EXT
#define EXT_SFREQ 44100
#define EXT_BLKLEN 0x7f
#define EXT_BLKSMPL 0x1000

int adxb_decode_header_ext(ADXB_OBJ *adxb, char *hdr, int size)
{
    if (adxb->ext == 0) {
        return 0;
    }
    adxb->unk_02 = 1;
    adxb->sfreq = EXT_SFREQ;
    adxb->nch = 2;
    adxb->bps = 16;
    adxb->total = INT_MAX;
    adxb->blklen = EXT_BLKLEN;
    adxb->blksmpl = EXT_BLKSMPL;
    adxb->format = ADXB_FORMAT_EXT;
    adxb->dec_nch = adxb->nch;
    adxb->dec_blklen = adxb->blklen;
    adxb->dec_blksmpl = adxb->blksmpl;
    adxb->dec_pcmbuf = adxb->pcmbuf;
    adxb->dec_pcmbsize = adxb->pcmbsize;
    adxb->dec_pcmbdist = adxb->pcmbdist;
    adxb->wpos = 0;
    adxb->cof = 0;
    adxb->nloop = 0;
    adxb->lp_type = 0;
    adxb->lp_ins_nsmpl = 0;
    adxb->lp_start_pos = 0;
    adxb->lp_start_ofst = 0;
    adxb->lp_end_pos = 0;
    adxb->lp_end_ofst = 0;
    adxb->nsmpl = 0;
    return 1;
}

void ADXB_SetAhxInSj(ADXB_OBJ *adxb, SJ_OBJ *sj)
{
    if (adxb->ahx != 0) {
        adxb_ahx_in_sj_func(adxb->ahx, sj);
    }
}

void ADXB_SetAhxDecSmpl(ADXB_OBJ *adxb, int nsmpl)
{
    if (adxb->ahx != 0) {
        adxb_ahx_dec_smpl_func(adxb->ahx, nsmpl);
    }
    adxb->ahx_maxsmpl = nsmpl;
    adxb->ahx_maxblk = nsmpl / ADXB_AHX_BLKSMPL;
}

void adxb_exec_ahx(ADXB_OBJ *adxb)
{
    adxb_ahx_exec_func(adxb);
}

void ADXB_AhxTermSupply(ADXB_OBJ *adxb)
{
    if (adxb->ahx != 0) {
        adxb_ahx_term_supply_func(adxb->ahx);
    }
}
