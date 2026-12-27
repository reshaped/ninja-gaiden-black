// online signatures, as XAPI's hooks for them

#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include "xapi/signature.h"
#include "xboxkrnl/crypto.h"
#include "xonline/client.h"
#include "xonline/section.h"
#include "xonline/signature.h"

void *__stdcall xo_signature_begin(DWORD flags)
{
    XoSignatureKey *key = 0;
    if (xo_object != 0) {
        key = xo_object->signature_key_get();
    }
    if (key == 0) {
        SetLastError(ERROR_NOT_READY);
    } else {
        XapiSignatureContext *context =
            (XapiSignatureContext *)LocalAlloc(0, sizeof(XapiSignatureContext));
        if (context == 0) {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        } else {
            context->flags = flags;
            context->key = key->key;
            XcSHAInit(context->sha);
            return context;
        }
    }
    return INVALID_HANDLE_VALUE;
}

DWORD __stdcall xo_signature_update(XapiSignatureContext *context,
                                    const BYTE *data, DWORD size)
{
    if (xo_object == 0) {
        return ERROR_NOT_READY;
    }
    if (xo_object->signature_key_get() == 0) {
        return ERROR_NOT_READY;
    }
    XcSHAUpdate(context->sha, data, size);
    return ERROR_SUCCESS;
}

DWORD __stdcall xo_signature_end(XapiSignatureContext *context, BYTE *signature)
{
    // @bug memory: an end after XOnlineCleanup leaks context. the game makes no
    // signature of this kind
    if (xo_object == 0) {
        return ERROR_NOT_READY;
    }
    XoSignatureKey *key = xo_object->signature_key_get();
    if (key == 0) {
        return ERROR_NOT_READY;
    }
    if (signature != 0) {
        BYTE digest[XC_SERVICE_DIGEST_SIZE];
        // @hack redundant: memcpy copies the header and the key, but the HMAC
        // overwrites the key
        memcpy(signature, key, sizeof(XoSignatureKey));
        XcSHAFinal(context->sha, digest);
        // @bug memory: context->key lies in the object that began the
        // signature. where XOnlineCleanup has freed that object and another has
        // been made, the freed key is read
        XShaHmacInitialize(context->key, sizeof(key->key), context->sha);
        XShaHmacUpdate(context->sha, digest, sizeof(digest));
        XShaHmacComputeFinal(context->sha, context->key, sizeof(key->key),
                             signature + sizeof(key->header));
    }
    LocalFree(context);
    return ERROR_SUCCESS;
}

int __cdecl xo_signature_install(void)
{
    XapiOnlineSignatureBegin = xo_signature_begin;
    XapiOnlineSignatureUpdate = xo_signature_update;
    XapiOnlineSignatureEnd = xo_signature_end;
    return 0;
}
