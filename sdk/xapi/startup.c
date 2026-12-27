// the title entry point starts a separate thread to run main

#include <winbase.h>
#include <xbox.h>
#include <xboxkrnl.h>
#include "xapi/debug.h"
#include "xapi/error.h"
#include "xapi/image.h"
#include "xapi/init.h"
#include "xapi/kernel_patches.h"
#include "xapi/tls.h"

// a thread's copy of the template and zeros is a multiple of this many bytes
#define TLS_ALIGNMENT 16

// location of XapiLastError for the debug monitor
typedef struct DebugMonitorErrorInfo {
    BOOLEAN valid; // set last
    long offset; // byte offset from the thread's TlsData
} DebugMonitorErrorInfo;

// the title defines it as void main(void), which a caller that pops its own
// arguments and ignores the result can still call
int __cdecl main(int argc, char **argv, char **envp);

unsigned long __stdcall XapiMainThreadStartup(void *parameter)
{
    DebugMonitor *monitor;
    DebugMonitorErrorInfo *info;

    XapiApplyKernelPatches();
    XapiInitProcess();
    monitor = KeGetCurrentPrcb()->DebugMonitorData;
    info = monitor ? monitor->error_info : 0;
    if (info) {
        info->offset =
            (char *)&XapiLastError - (char *)KeGetCurrentThread()->TlsData;
        info->valid = TRUE;
    }
    _rtinit();
    _cinit();
    main(0, 0, 0);
    XapiBootToDash(XLD_LAUNCH_DASHBOARD_ERROR, XLD_ERROR_INVALID_XBE, 0);
    return 0;
}

void __cdecl mainCRTStartup(void)
{
    XbeCertificate *certificate = XeImageHeader()->certificate;
    unsigned long size;
    void *thread;

    // the certificate lies in the headers, and can't run past their end
    size = XeImageHeader()->size_of_headers -
           ((unsigned long)certificate - XBE_IMAGE_BASE);
    if (size < certificate->size) {
        certificate->size = size;
    }

    XapiTlsSize =
        ((_tls_used.EndAddressOfRawData - _tls_used.StartAddressOfRawData +
          _tls_used.SizeOfZeroFill + TLS_ALIGNMENT - 1) &
         ~(TLS_ALIGNMENT - 1)) +
        sizeof(void *);
    *_tls_used.AddressOfIndex = -(long)XapiTlsSize / (long)sizeof(void *);

    thread = CreateThread(0, 0, XapiMainThreadStartup, 0, 0, 0);
    if (!thread) {
        XapiBootToDash(XLD_LAUNCH_DASHBOARD_ERROR, XLD_ERROR_INVALID_XBE, 0);
    }
    CloseHandle(thread);
}
