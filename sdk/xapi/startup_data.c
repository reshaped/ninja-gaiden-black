// XAPI globals populated during startup

#include "xapi/signature.h"
#include "xapi/tls.h"

XapiSignatureBeginHook XapiOnlineSignatureBegin = 0;

XapiSignatureUpdateHook XapiOnlineSignatureUpdate = 0;

XapiSignatureEndHook XapiOnlineSignatureEnd = 0;

unsigned long _tls_index = 0;
