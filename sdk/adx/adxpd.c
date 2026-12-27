// ADXPD decoder pool and block dispatch

#include <string.h>
#include "adx/adx_header.h"
#include "adx/adxpd.h"

// set once a stereo run expands an odd count of blocks. nothing reads it
int adxpd_internal_error = 0;

ADXPD_OBJ adxpd_obj[ADXPD_OBJ_MAX];

int ADXPD_GetStat(ADXPD_OBJ *xpd)
{
    return xpd->stat;
}

void ADXPD_Init(void)
{
    memset(adxpd_obj, 0, sizeof(adxpd_obj));
}

ADXPD_OBJ *ADXPD_Create(void)
{
    ADXPD_OBJ *xpd;
    int i;
    for (i = 0; i < ADXPD_OBJ_MAX; i++) {
        if (adxpd_obj[i].used == 0) {
            break;
        }
    }
    if (i == ADXPD_OBJ_MAX) {
        return 0;
    }
    xpd = &adxpd_obj[i];
    memset(xpd, 0, sizeof(ADXPD_OBJ));
    // @hack redundant: mode and stat cleared, which memset has just cleared
    xpd->mode = 0;
    xpd->stat = ADXPD_STAT_STOP;
    xpd->used = 1;
    xpd->id = i;
    ADX_GetCoefficient(ADXPD_DEF_COF, ADXPD_DEF_SFREQ, &xpd->k0, &xpd->k1);
    // @hack redundant: dly cleared, which memset has cleared
    memset(xpd->dly, 0, sizeof(xpd->dly));
    return xpd;
}

void ADXPD_SetCoef(ADXPD_OBJ *xpd, int sfreq, int cof)
{
    ADX_GetCoefficient(cof, sfreq, &xpd->k0, &xpd->k1);
}

void ADXPD_SetDly(ADXPD_OBJ *xpd, short *dly0, short *dly1)
{
    xpd->dly[0][0] = dly0[0];
    xpd->dly[0][1] = dly1[0];
    xpd->dly[1][0] = dly0[1];
    xpd->dly[1][1] = dly1[1];
}

void ADXPD_GetDly(ADXPD_OBJ *xpd, short *dly0, short *dly1)
{
    dly0[0] = xpd->dly[0][0];
    dly1[0] = xpd->dly[0][1];
    dly0[1] = xpd->dly[1][0];
    dly1[1] = xpd->dly[1][1];
}

void ADXPD_SetExtPrm(ADXPD_OBJ *xpd, short key, short mul, short add)
{
    xpd->key = key;
    xpd->key_mul = mul;
    xpd->key_add = add;
}

void ADXPD_GetExtPrm(ADXPD_OBJ *xpd, short *key, short *mul, short *add)
{
    *key = xpd->key;
    *mul = xpd->key_mul;
    *add = xpd->key_add;
}

void ADXPD_Destroy(ADXPD_OBJ *xpd)
{
    if (xpd != 0) {
        // @hack redundant: the store to used, which memset then clears
        xpd->used = 0;
        memset(xpd, 0, sizeof(ADXPD_OBJ));
    }
}

int ADXPD_EntryMono(ADXPD_OBJ *xpd, void *ibuf, int nblk, short *obufl,
                    short *obufr)
{
    if (xpd->stat == ADXPD_STAT_STOP) {
        xpd->ibuf = ibuf;
        xpd->nblk = nblk;
        xpd->nch = 1;
        xpd->obufl = obufl;
        xpd->obufr = obufr;
        return 1;
    }
    return 0;
}

int ADXPD_EntrySte(ADXPD_OBJ *xpd, void *ibuf, int nblk, short *obufl,
                   short *obufr)
{
    if (xpd->stat == ADXPD_STAT_STOP) {
        xpd->ibuf = ibuf;
        xpd->nblk = nblk;
        xpd->nch = 2;
        xpd->obufl = obufl;
        xpd->obufr = obufr;
        return 1;
    }
    return 0;
}

void ADXPD_Start(ADXPD_OBJ *xpd)
{
    if (xpd->stat == ADXPD_STAT_STOP) {
        xpd->ndecblk = 0;
        xpd->stat = ADXPD_STAT_START;
    }
}

void ADXPD_Stop(ADXPD_OBJ *xpd)
{
    xpd->stat = ADXPD_STAT_STOP;
    memset(xpd->dly, 0, sizeof(xpd->dly));
}

void ADXPD_Reset(ADXPD_OBJ *xpd)
{
    if (xpd->stat == ADXPD_STAT_END) {
        xpd->stat = ADXPD_STAT_STOP;
    }
}

int ADXPD_GetNumBlk(ADXPD_OBJ *xpd)
{
    return xpd->ndecblk;
}

void ADXPD_ExecHndl(ADXPD_OBJ *xpd)
{
    if (xpd->stat == ADXPD_STAT_START) {
        xpd->stat = ADXPD_STAT_EXEC;
    }
    if (xpd->stat != ADXPD_STAT_EXEC) {
        return;
    }
    if (xpd->nch == 1) {
        xpd->ndecblk = adxpd_decode_mono(xpd->ibuf, xpd->nblk, xpd->obufl,
                                         xpd->dly[0], xpd->k0, xpd->k1,
                                         &xpd->key, xpd->key_mul, xpd->key_add);
    } else {
        xpd->ndecblk =
            adxpd_decode_stereo(xpd->ibuf, xpd->nblk, xpd->obufl, xpd->dly[0],
                                xpd->obufr, xpd->dly[1], xpd->k0, xpd->k1,
                                &xpd->key, xpd->key_mul, xpd->key_add);
        if (xpd->ndecblk % 2 == 1) {
            adxpd_internal_error = 1;
        }
    }
    xpd->stat = ADXPD_STAT_END;
}
