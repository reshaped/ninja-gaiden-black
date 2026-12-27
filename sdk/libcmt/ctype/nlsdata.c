#include <stdlib.h>
#include "libcmt/ctype/c_locale.h"
#include "libcmt/ctype/nlsdata/text.inc"
#include "libcmt/ctype/nlsdata/values.inc"

int __mb_cur_max = C_LOCALE_MB_CUR_MAX;

char __decimal_point[] = C_LOCALE_DECIMAL_POINT_TEXT;

// nothing reads it
size_t __decimal_point_length = C_LOCALE_DECIMAL_POINT_LENGTH;
