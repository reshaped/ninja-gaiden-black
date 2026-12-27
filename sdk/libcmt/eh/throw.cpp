// compiler support for C++ throw expressions

#include <winbase.h>
#include "libcmt/eh/ehdata.h"

// the record of every throw, but for its object and ThrowInfo
extern const EHExceptionRecord ExceptionTemplate = {
#include "libcmt/eh/throw/ExceptionTemplate.inc"
};

// the compiler declares this itself, with a _ThrowInfo of its own that
// ehdata.h's ThrowInfo would conflict with
extern "C" void __stdcall _CxxThrowException(void *object,
                                             _ThrowInfo *throw_info)
{
    EHExceptionRecord record = ExceptionTemplate;

    record.params.pExceptionObject = object;
    record.params.pThrowInfo = (ThrowInfo *)throw_info;

    RaiseException(record.ExceptionCode, record.ExceptionFlags,
                   record.NumberParameters, (unsigned long *)&record.params);
}
