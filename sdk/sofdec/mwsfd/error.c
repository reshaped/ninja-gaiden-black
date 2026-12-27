// MWSFD error reporting and the shared UTY_MulAbDivC helper

#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "adx/svm.h"
#include "sofdec/mwsfd/library.h"
#include "sofdec/uty.h"

char mwsfd_error_text[256] = {0}; // last error message

void mwsfd_error(const char *format, ...)
{
    va_list args;
    memset(mwsfd_error_text, 0, sizeof(mwsfd_error_text));
    va_start(args, format);
    vsprintf(mwsfd_error_text, format, args);
    va_end(args);
    SVM_CallErr1(mwsfd_error_text);
}

int UTY_MulAbDivC(int left, int right, int divisor)
{
    if (divisor == 0) {
        return (left ^ right) < 0 ? INT_MIN : INT_MAX;
    }
    return (int)((__int64)left * right / divisor);
}
