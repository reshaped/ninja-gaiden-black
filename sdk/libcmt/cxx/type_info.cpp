// compiler-generated type records point to the type_info vtable. that table is
// the only reference to the destructor

#include <stdlib.h>
#include <typeinfo.h>
#include "libcmt/mtdll.h"

type_info::~type_info()
{
    _lock(_TYPEINFO_LOCK);
    __try {
        // @hack redundant: free already handles null, so the _m_data != 0 guard
        // adds nothing
        if (_m_data != 0) {
            free(_m_data);
        }
    } __finally {
        _unlock(_TYPEINFO_LOCK);
    }
}
