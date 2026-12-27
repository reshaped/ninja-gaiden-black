// MWRNA and MWSND share an error record. other CRI modules also use the
// MW_ERRFN callback type
#ifndef ADX_MWERR_H
#define ADX_MWERR_H

#define MW_ERR_MSG_LEN 256 // an error's text, in bytes with its terminator

// the error callback receives its registered object and the error message
typedef void (*MW_ERRFN)(void *obj, const char *msg);

#ifdef __cplusplus
extern "C" {
#endif

// have func hear each error from now on, with obj. a null func ends the
// reports, and so does the first mwRnaInit
void mwRnaErrEntryFunc(MW_ERRFN func, void *obj);
// report an error, formatted as printf does it. the text must fit in
// MW_ERR_MSG_LEN bytes, which nothing tests
void mwRnaErrCallFunc(const char *format, ...);

#ifdef __cplusplus
}
#endif

#endif
