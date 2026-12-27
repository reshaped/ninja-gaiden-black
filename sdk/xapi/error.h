// convert kernel status codes to Win32 last-error values
#ifndef XAPI_ERROR_H
#define XAPI_ERROR_H
#include <xboxkrnl.h>

#ifdef __cplusplus
extern "C" {
#endif

// what GetLastError returns
extern __declspec(thread) unsigned long XapiLastError;

// set the last error to the Win32 error of status, and return that error
unsigned long __stdcall XapiSetLastNTError(NTSTATUS status);

#ifdef __cplusplus
}
#endif

#endif
