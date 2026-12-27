#include "libcmt/internal.h"
#include "libcmt/mtdll.h"

void __stdcall _mtxthreadnotification(int create)
{
    if (create) {
        if (_FPmtinit) {
            _FPmtinit();
        }
    } else {
        if (_FPmtterm) {
            _FPmtterm();
        }
        _freeptd(0);
    }
}
