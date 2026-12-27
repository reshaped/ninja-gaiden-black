// ADXRNA forwards calls to MWRNA unless noted. for example, ADXRNA_Init calls
// mwRnaInit. see adx/mwrna.h
#ifndef ADX_ADXRNA_H
#define ADX_ADXRNA_H

#include <sj.h>

#include "adx/mwerr.h"

struct MWRNA_OBJ;

#ifdef __cplusplus
extern "C" {
#endif

void ADXRNA_Init(void);
void ADXRNA_Finish(void);
void ADXRNA_EntryErrFunc(MW_ERRFN func, void *obj);
struct MWRNA_OBJ *ADXRNA_Create(SJ_OBJ **sjo, int maxnch);
// stop and destroy the renderer. this hangs if the play switch stays on
void ADXRNA_Destroy(struct MWRNA_OBJ *rna);
void ADXRNA_Stop(struct MWRNA_OBJ *rna);
void ADXRNA_SetTransSw(struct MWRNA_OBJ *rna, int sw);
void ADXRNA_SetPlaySw(struct MWRNA_OBJ *rna, int sw);
void ADXRNA_GetTime(struct MWRNA_OBJ *rna, int *ncount, int *tscale);
int ADXRNA_GetNumData(struct MWRNA_OBJ *rna);
// return INT_MAX, since the renderer limits nothing written to it
int ADXRNA_GetNumRoom(struct MWRNA_OBJ *rna);
void ADXRNA_ExecServer(void);
void ADXRNA_SetNumChan(struct MWRNA_OBJ *rna, int nch);
// does nothing
void ADXRNA_SetTotalNumSmpl(struct MWRNA_OBJ *rna, int nsmpl);
void ADXRNA_SetSfreq(struct MWRNA_OBJ *rna, int sfreq);
void ADXRNA_SetOutVol(struct MWRNA_OBJ *rna, int vol);
void ADXRNA_SetOutPan(struct MWRNA_OBJ *rna, int ch, int pan);
void ADXRNA_SetBitPerSmpl(struct MWRNA_OBJ *rna, int bps);
// drop nothing, and return 0
int ADXRNA_DiscardData(struct MWRNA_OBJ *rna, int nsmpl);
// return what mwRnaSetStmHdInfo puts in *res. a null rna is reported, and the
// call then returns an unset int
int ADXRNA_SetStmHdInfo(struct MWRNA_OBJ *rna, void *hdinfo);

#ifdef __cplusplus
}
#endif

#endif
