// file streaming for Sofdec movies

#include <sj.h>
#include <stddef.h>
#include "adx/adxstm.h"
#include "sofdec/mwsfd/mwstm.h"

int MWSTM_IsFsStatErr(ADXSTM_OBJ *stm)
{
    return ADXSTM_GetStat(stm) == ADXSTM_STAT_ERROR;
}

void MWSTM_SetBufSize(ADXSTM_OBJ *stm, int buffer_min, int read_max)
{
    if (stm != NULL) {
        ADXSTM_SetBufSize(stm, buffer_min, read_max);
    }
}

ADXSTM_OBJ *MWSTM_Create(SJ_OBJ *sj)
{
    return ADXSTM_Create(sj, ADXSTM_POOL_RT);
}

void MWSTM_Destroy(ADXSTM_OBJ *stm)
{
    ADXSTM_Destroy(stm);
}

void MWSTM_SetFileRange(ADXSTM_OBJ *stm, const char *name, void *directory,
                        int offset, int sectors)
{
    ADXSTM_ReleaseFileNw(stm);
    ADXSTM_BindFileNw(stm, name, directory, offset, sectors);
    ADXSTM_SetEos(stm, sectors);
}

int MWSTM_ReqStart(ADXSTM_OBJ *stm)
{
    return ADXSTM_Start(stm);
}

void MWSTM_ReqStop(ADXSTM_OBJ *stm)
{
    ADXSTM_StopNw(stm);
    ADXSTM_ReleaseFileNw(stm);
}

int MWSTM_GetStat(ADXSTM_OBJ *stm)
{
    return ADXSTM_GetStat(stm);
}
