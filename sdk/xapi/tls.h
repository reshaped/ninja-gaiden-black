// XAPI reserves XapiTlsSize bytes at the top of each thread's stack. the first
// word points just past itself to the thread's copy of the TLS template
#ifndef XAPI_TLS_H
#define XAPI_TLS_H
#include <windef.h>
#include <xboxkrnl.h>
#include "xapi/image.h"
#include "xboxkrnl/thread.h"

// return whether the caller has a last error to set. it has one when its thread
// has local storage and it runs below DISPATCH_LEVEL
__forceinline BOOL XapiIsXapiThread(void)
{
    return KeGetCurrentIrql() < DISPATCH_LEVEL &&
           KeGetCurrentThread()->TlsData != 0;
}

#ifdef __cplusplus
extern "C" {
#endif

extern const IMAGE_TLS_DIRECTORY _tls_used;
extern unsigned long XapiTlsSize; // bytes. mainCRTStartup sets it

// the compiler finds each thread's copy at fs:_tls_array[_tls_index]. the
// absolute symbol _tls_array is 4, the offset of the stack top pointer in fs.
// mainCRTStartup sets _tls_index to -XapiTlsSize / 4 through _tls_used
extern unsigned long _tls_index;
extern unsigned long _tls_array;

#ifdef __cplusplus
}
#endif

#endif
