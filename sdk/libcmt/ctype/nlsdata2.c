#include <locale.h>
#include <mbctype.h>
#include "libcmt/ctype/c_locale.h"

LCID __lc_handle[LC_MAX - LC_MIN + 1] = {
    _CLOCALEHANDLE, _CLOCALEHANDLE, _CLOCALEHANDLE,
    _CLOCALEHANDLE, _CLOCALEHANDLE, _CLOCALEHANDLE,
};

int __lc_codepage = _MB_CP_SBCS;
