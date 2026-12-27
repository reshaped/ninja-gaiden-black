// shared error reporting for AIXD and AIXP

#include "adx/adxerr.h"
#include "adx/aixd.h"

void AIXD_Error(const char *msg)
{
    ADXERR_CallErrFunc1(msg);
}
