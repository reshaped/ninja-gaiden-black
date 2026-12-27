// LSC error reporting

#include <stdarg.h>
#include <stdio.h>
#include "adx/lsc.h"
#include "adx/mwerr.h"

MW_ERRFN lsc_err_func = 0;

void *lsc_err_obj = 0;

char lsc_err_msg[LSC_ERR_MSG_LEN];

void LSC_EntryErrFunc(MW_ERRFN func, void *obj)
{
    if (func == 0) {
        lsc_err_func = 0;
        lsc_err_obj = 0;
    } else {
        lsc_err_func = func;
        lsc_err_obj = obj;
    }
}

void LSC_CallErrFunc(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vsprintf(lsc_err_msg, format, args);
    va_end(args);
    if (lsc_err_func != 0) {
        lsc_err_func(lsc_err_obj, lsc_err_msg);
    }
}
