// name and timeout conversion for Xbox kernel calls
#ifndef XAPI_FORMAT_H
#define XAPI_FORMAT_H
#include <winnt.h>
#include <xboxkrnl.h>

#ifdef __cplusplus
extern "C" {
#endif

// prepare to create the object at path or open it if it exists. return
// attributes, which points to name. name references path directly
OBJECT_ATTRIBUTES *__stdcall
XapiFormatObjectAttributes(OBJECT_ATTRIBUTES *attributes, STRING *name,
                           const char *path);
// set *timeout to milliseconds from now, in the kernel's units. it returns
// timeout, or null for INFINITE, with *timeout left unset
LARGE_INTEGER *__stdcall XapiFormatTimeOut(LARGE_INTEGER *timeout,
                                           unsigned long milliseconds);

#ifdef __cplusplus
}
#endif

#endif
