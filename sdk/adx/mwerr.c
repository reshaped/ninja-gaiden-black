// shared error reporting for MWRNA and MWSND

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "adx/mwerr.h"

MW_ERRFN mwg_rna_err_func = 0;

void *mwg_rna_err_obj = 0;

char mwg_rna_err_msg[MW_ERR_MSG_LEN];

void mwRnaErrEntryFunc(MW_ERRFN func, void *obj)
{
    if (func == 0) {
        mwg_rna_err_func = 0;
        mwg_rna_err_obj = 0;
    } else {
        mwg_rna_err_func = func;
        mwg_rna_err_obj = obj;
    }
    memset(mwg_rna_err_msg, 0, sizeof(mwg_rna_err_msg));
}

void mwRnaErrCallFunc(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vsprintf(mwg_rna_err_msg, format, args);
    va_end(args);
    if (mwg_rna_err_func != 0) {
        mwg_rna_err_func(mwg_rna_err_obj, mwg_rna_err_msg);
    }
}
