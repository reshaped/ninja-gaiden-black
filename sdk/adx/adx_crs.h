// this build leaves both critical section calls empty
#ifndef ADX_ADX_CRS_H
#define ADX_ADX_CRS_H

#ifdef __cplusplus
extern "C" {
#endif

void ADXCRS_Lock(void);
void ADXCRS_Unlock(void);

#ifdef __cplusplus
}
#endif

#endif
