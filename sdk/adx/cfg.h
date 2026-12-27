// CFG supplies missing ADX headers for Sofdec. its table of named values stays
// empty in this build
#ifndef ADX_CFG_H
#define ADX_CFG_H

#include <cri_adxt.h>

#define CFG_NAME_LEN 12 // the characters CFG_GetValue compares of a name

// why CFG_GetValue fails
#define CFG_ERR_NO_TABLE (-1)
#define CFG_ERR_NOT_FOUND (-3)

#ifdef __cplusplus
extern "C" {
#endif

// count CFG's users, and do nothing else
void CFG_Init(void);
void CFG_Finish(void);
// give a started player the header of the ADX data to come. nch is at most
// ADXENC_MAX_NCH, and total is the samples of a channel. the player's input
// must have room for the header in one chunk, or the call loops for ever
void CFG_PutAdxHeader(ADX_TALK *adxt, int nch, int sfreq, int total);
// set *value to the value of a name. it returns 0, or a CFG_ERR_ that leaves
// *value as it was: always CFG_ERR_NO_TABLE here
int CFG_GetValue(const char *name, int *value);

#ifdef __cplusplus
}
#endif

#endif
