// ADX error reporting. ADXERR_ItoA leaves the output string empty

#include <string.h>
#include "adx/adxerr.h"
#include "adx/mwerr.h"
#include "adx/svm.h"
#include "adx/adxerr/text.inc"

#define ITOA_BUF_SIZE 32

// ADXERR_ItoA reads these digits in reverse but never fills the buffer
char adxerr_digits[ITOA_BUF_SIZE] = {0};

// registered callback and context
MW_ERRFN adxerr_func = 0;
void *adxerr_obj = 0;

// the text of the last error
char adxerr_msg[256];

void ADXERR_Init(void)
{
    memset(adxerr_msg, 0, sizeof(adxerr_msg));
    adxerr_func = 0;
    adxerr_obj = 0;
}

void ADXERR_EntryErrFunc(MW_ERRFN func, void *obj)
{
    adxerr_func = func;
    adxerr_obj = obj;
    SVM_EntryErrFunc(func, obj);
}

void ADXERR_CallErrFunc1(const char *msg)
{
    strncpy(adxerr_msg, msg, sizeof(adxerr_msg) - 1);
    if (adxerr_func != 0) {
        adxerr_func(adxerr_obj, adxerr_msg);
    }
    // @bug memory: the text is the format, so a % in it reads an argument
    // that was never passed
    // @bug memory: SVM_CallErrFmt formats into 128 bytes unchecked, and the
    // text may be up to 255 long
    SVM_CallErrFmt(adxerr_msg);
}

void ADXERR_CallErrFunc2(const char *msg1, const char *msg2)
{
    strncpy(adxerr_msg, msg1, sizeof(adxerr_msg) - 1);
    // @bug memory: the bound is the whole text's room, but strncat takes the
    // room left. a msg1 and msg2 of more than 255 bytes together run past
    // adxerr_msg
    strncat(adxerr_msg, msg2, sizeof(adxerr_msg) - 1);
    if (adxerr_func != 0) {
        adxerr_func(adxerr_obj, adxerr_msg);
    }
    // @bug memory: SVM_CallErrFmt takes the text as its format, and writes it
    // to 128 bytes, as in ADXERR_CallErrFunc1
    SVM_CallErrFmt(adxerr_msg);
}

// the decimal conversion writes one byte per digit regardless of size
void ADXERR_ItoA(int num, char *str, int size)
{
    int i;
    int len;
    // @bug logic: the loop writes remainders directly to str. adxerr_digits
    // stays empty, so the final terminator erases the result
    for (i = 0; i < ITOA_BUF_SIZE; i++) {
        str[i] = num % 10;
        num /= 10;
        if (num == 0) {
            str[i] = '\0';
            break;
        }
    }
    len = strlen(adxerr_digits);
    if (len >= size - 1) {
        len = size - 1;
    }
    for (i = 0; i < len; i++) {
        str[i] = adxerr_digits[len - 1 - i];
    }
    str[i] = '\0';
}

void ADXERR_ItoA2(int num1, int num2, char *str, int size)
{
    ADXERR_ItoA(num1, str, size);
    strncat(str, SEPARATOR_TEXT, size - strlen(str) - 1);
    // @bug logic: sizeof(str) is the four-byte pointer size. the empty result
    // from ADXERR_ItoA hides the incorrect length
    ADXERR_ItoA(num2, str + strlen(str), sizeof(str) - strlen(str));
}
