// optional amplitude monitors for ADX players

#include <sj.h>
#include <string.h>
#include "adx/adxamp.h"
#include "adx/sj.h"

void ADXAMP_Destroy(ADXAMP_OBJ *amp)
{
    if (amp != 0) {
        sj_lock();
        memset(amp, 0, sizeof(*amp));
        sj_unlock();
    }
}

void ADXAMP_Start(ADXAMP_OBJ *amp)
{
    int i;
    SJ_OBJ *sj;
    SJCK ck;
    for (i = 0; i < amp->maxnch; i++) {
        amp->nsmpl[i] = 0;
    }
    amp->nfrm = 0;
    // clear each chunk and return it to the same joint's free line. both lines
    // retain their reset state
    for (i = 0; i < amp->maxnch; i++) {
        sj = amp->sji[i];
        sj->vtbl->Reset(sj);
        sj->vtbl->GetChunk(sj, SJ_LIN_FREE,
                           sj->vtbl->GetNumData(sj, SJ_LIN_FREE), &ck);
        memset(ck.data, 0, ck.len);
        sj->vtbl->UngetChunk(sj, SJ_LIN_FREE, &ck);
    }
    for (i = 0; i < amp->maxnch; i++) {
        sj = amp->sjo[i];
        sj->vtbl->Reset(sj);
        sj->vtbl->GetChunk(sj, SJ_LIN_FREE,
                           sj->vtbl->GetNumData(sj, SJ_LIN_FREE), &ck);
        memset(ck.data, 0, ck.len);
        sj->vtbl->UngetChunk(sj, SJ_LIN_FREE, &ck);
    }
    amp->stat = ADXAMP_STAT_EXEC;
}

void ADXAMP_Stop(ADXAMP_OBJ *amp)
{
    amp->stat = ADXAMP_STAT_STOP;
}

void ADXAMP_SetSfreq(ADXAMP_OBJ *amp, int sfreq)
{
    amp->sfreq = sfreq;
}
