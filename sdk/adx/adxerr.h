// ADX error codes and callback
#ifndef ADX_ADXERR_H
#define ADX_ADXERR_H

#include "adx/mwerr.h"

#ifdef __cplusplus
extern "C" {
#endif

// clear the last error's text, and ADXERR's copy of the function entered. SVM
// keeps its own, so the function still hears each error
void ADXERR_Init(void);
// have func hear each error from now on, with obj. it is entered with SVM
// (adx/svm.h) too, and so hears each of ADX's errors twice. a null func ends
// the reports
void ADXERR_EntryErrFunc(MW_ERRFN func, void *obj);
// report msg, or msg1 and msg2 run together. the text must be under 128
// bytes and hold no %, since SVM formats it into 128 bytes unchecked
void ADXERR_CallErrFunc1(const char *msg);
void ADXERR_CallErrFunc2(const char *msg1, const char *msg2);
// write a space alone to str. it was meant to write num1 and num2 in decimal,
// with the space between. str must hold 11 bytes whatever size is, and size
// must be 2 or more
void ADXERR_ItoA2(int num1, int num2, char *str, int size);

#ifdef __cplusplus
}
#endif

#endif
