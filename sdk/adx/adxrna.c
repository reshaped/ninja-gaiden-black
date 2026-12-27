// ADXT audio output through MWRNA

#include <limits.h>
#include <sj.h>
#include "adx/adxrna.h"
#include "adx/mwerr.h"
#include "adx/mwrna.h"

void ADXRNA_SetTotalNumSmpl(MWRNA_OBJ *rna, int nsmpl)
{
}

void ADXRNA_Init(void)
{
    mwRnaInit();
}

void ADXRNA_Finish(void)
{
    mwRnaFinish();
}

void ADXRNA_EntryErrFunc(MW_ERRFN func, void *obj)
{
    mwRnaEntryErrFunc(func, obj);
}

MWRNA_OBJ *ADXRNA_Create(SJ_OBJ **sjo, int maxnch)
{
    return mwRnaCreate(sjo, maxnch);
}

void ADXRNA_Destroy(MWRNA_OBJ *rna)
{
    mwRnaStop(rna);
    mwRnaDestroy(rna);
}

void ADXRNA_Stop(MWRNA_OBJ *rna)
{
    mwRnaStop(rna);
}

void ADXRNA_SetTransSw(MWRNA_OBJ *rna, int sw)
{
    mwRnaSetTransSw(rna, sw);
}

void ADXRNA_SetPlaySw(MWRNA_OBJ *rna, int sw)
{
    mwRnaSetPlaySw(rna, sw);
}

void ADXRNA_GetTime(MWRNA_OBJ *rna, int *ncount, int *tscale)
{
    mwRnaGetTime(rna, ncount, tscale);
}

int ADXRNA_GetNumData(MWRNA_OBJ *rna)
{
    return mwRnaGetNumData(rna);
}

int ADXRNA_GetNumRoom(MWRNA_OBJ *rna)
{
    return INT_MAX;
}

void ADXRNA_ExecServer(void)
{
    mwRnaExecServer();
}

void ADXRNA_SetNumChan(MWRNA_OBJ *rna, int nch)
{
    mwRnaSetNumChan(rna, nch);
}

void ADXRNA_SetSfreq(MWRNA_OBJ *rna, int sfreq)
{
    mwRnaSetSfreq(rna, sfreq);
}

void ADXRNA_SetOutVol(MWRNA_OBJ *rna, int vol)
{
    mwRnaSetOutVol(rna, vol);
}

void ADXRNA_SetOutPan(MWRNA_OBJ *rna, int ch, int pan)
{
    mwRnaSetOutPan(rna, ch, pan);
}

void ADXRNA_SetBitPerSmpl(MWRNA_OBJ *rna, int bps)
{
    mwRnaSetBitPerSmpl(rna, bps);
}

int ADXRNA_DiscardData(MWRNA_OBJ *rna, int nsmpl)
{
    return mwRnaDiscardData(rna, nsmpl);
}

int ADXRNA_SetStmHdInfo(MWRNA_OBJ *rna, void *hdinfo)
{
    // @bug uninitialized: mwRnaSetStmHdInfo writes no res for a null rna.
    // ADXT, the one caller, passes a renderer it created
    int res;
    mwRnaSetStmHdInfo(rna, hdinfo, &res);
    return res;
}
