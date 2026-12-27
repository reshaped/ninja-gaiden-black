// the parts of XCalculateSignature: a signature in progress, the hooks for the
// kind XOnline signs, and the HMAC-SHA1 of saved games
#ifndef XAPI_SIGNATURE_H
#define XAPI_SIGNATURE_H
#include <windef.h>
#include <winnt.h>
#include "xboxkrnl/crypto.h"

// a signature in progress, which XCalculateSignatureBegin's handle points at.
// a hook's handle must begin with flags too
typedef struct XapiSignatureContext {
    unsigned long flags; // its XCALCSIG_FLAG_ kind
    const unsigned char *key; // the HMAC's key, or null for content
    unsigned char sha[XC_SHA_CONTEXT_SIZE];
} XapiSignatureContext;

// XCalculateSignatureBegin, Update and End hand a signature of
// XCALCSIG_FLAG_ONLINE to these, and return what they do
typedef void *(__stdcall *XapiSignatureBeginHook)(unsigned long flags);
typedef unsigned long(__stdcall *XapiSignatureUpdateHook)(
    XapiSignatureContext *context, const unsigned char *data,
    unsigned long size);
typedef unsigned long(__stdcall *XapiSignatureEndHook)(
    XapiSignatureContext *context, unsigned char *signature);

#ifdef __cplusplus
extern "C" {
#endif

// null until XOnline's initializer sets them
extern XapiSignatureBeginHook XapiOnlineSignatureBegin;
extern XapiSignatureUpdateHook XapiOnlineSignatureUpdate;
extern XapiSignatureEndHook XapiOnlineSignatureEnd;

// an HMAC-SHA1 in context, XC_SHA_CONTEXT_SIZE bytes. a key past 64 bytes is
// cut to 64, though the standard hashes it. XShaHmacComputeFinal takes the key
// the HMAC began with, and writes XC_SERVICE_DIGEST_SIZE bytes to digest
void __stdcall XShaHmacInitialize(const unsigned char *key,
                                  unsigned long key_length,
                                  unsigned char *context);
void __stdcall XShaHmacUpdate(unsigned char *context, const unsigned char *data,
                              unsigned long length);
void __stdcall XShaHmacComputeFinal(unsigned char *context,
                                    const unsigned char *key,
                                    unsigned long key_length,
                                    unsigned char *digest);

#ifdef __cplusplus
}
#endif

#endif
