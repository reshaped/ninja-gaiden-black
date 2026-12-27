// signatures for saved games and content. saved games use HMAC-SHA1 with the
// title key, and the non-roamable kind signs that again with the console key.
// content uses SHA-1 without a key

#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <xbox.h>
#include "xapi/image.h"
#include "xapi/init.h"
#include "xapi/signature.h"
#include "xboxkrnl/console.h"
#include "xboxkrnl/crypto.h"

// the bytes an HMAC's key is padded to, SHA-1's block
#define HMAC_BLOCK_SIZE 64
// a word of each pad
#define HMAC_INNER_PAD 0x36363636
#define HMAC_OUTER_PAD 0x5c5c5c5c

void __stdcall XShaHmacInitialize(const unsigned char *key,
                                  unsigned long key_length,
                                  unsigned char *context)
{
    unsigned char pad[HMAC_BLOCK_SIZE];
    unsigned int i;

    if (key_length > sizeof(pad)) {
        key_length = sizeof(pad);
    }
    memset(pad, 0, sizeof(pad));
    memcpy(pad, key, key_length);
    for (i = 0; i < sizeof(pad) / sizeof(unsigned long); i++) {
        ((unsigned long *)pad)[i] ^= HMAC_INNER_PAD;
    }
    XcSHAInit(context);
    XcSHAUpdate(context, pad, sizeof(pad));
}

void __stdcall XShaHmacUpdate(unsigned char *context, const unsigned char *data,
                              unsigned long length)
{
    XcSHAUpdate(context, data, length);
}

void __stdcall XShaHmacComputeFinal(unsigned char *context,
                                    const unsigned char *key,
                                    unsigned long key_length,
                                    unsigned char *digest)
{
    unsigned char pad[HMAC_BLOCK_SIZE + XC_SERVICE_DIGEST_SIZE];
    unsigned int i;

    if (key_length > HMAC_BLOCK_SIZE) {
        key_length = HMAC_BLOCK_SIZE;
    }
    memset(pad, 0, HMAC_BLOCK_SIZE);
    memcpy(pad, key, key_length);
    for (i = 0; i < HMAC_BLOCK_SIZE / sizeof(unsigned long); i++) {
        ((unsigned long *)pad)[i] ^= HMAC_OUTER_PAD;
    }
    // the inner digest goes after the outer pad, to be hashed with it
    XcSHAFinal(context, pad + HMAC_BLOCK_SIZE);
    XcSHAInit(context);
    XcSHAUpdate(context, pad, sizeof(pad));
    XcSHAFinal(context, digest);
}

// where the console's settings hold a key to stand in for XboxHDKey
#define SETTINGS_KEY_OFFSET 0x36

// sign signature, a saved game's, with the console's hard disk key, or with
// the settings' when XboxHDKey is all zeros. it uses context's SHA-1 state up,
// and returns TRUE
BOOL __stdcall XapiConvertSignatureToNonRoamable(XapiSignatureContext *context,
                                                 const unsigned char *signature,
                                                 unsigned char *non_roamable)
{
    const unsigned char *key = XboxHDKey;
    unsigned char any = 0;
    int i;
    unsigned long type;
    unsigned long size;
    unsigned char settings[SETTINGS_SIZE];

    for (i = 0; i < XC_SYMMETRIC_KEY_SIZE; i++) {
        any |= key[i];
    }
    if (!any) {
        // @bug uninitialized: a failed query isn't seen, and the key is then
        // what the stack held
        XQueryValue(XC_MAX_ALL, &type, settings, sizeof(settings), &size);
        key = settings + SETTINGS_KEY_OFFSET;
    }
    XShaHmacInitialize(key, XC_SYMMETRIC_KEY_SIZE, context->sha);
    XcSHAUpdate(context->sha, signature, XCALCSIG_SIGNATURE_SIZE);
    XShaHmacComputeFinal(context->sha, key, XC_SYMMETRIC_KEY_SIZE,
                         non_roamable);
    return TRUE;
}

// title_id is the running title, or an alternate one its certificate names
void *__stdcall XapipCalculateSaveGameSignatureBegin(unsigned long flags,
                                                     unsigned long title_id)
{
    XbeCertificate *certificate = XeImageHeader()->certificate;
    XapiSignatureContext *context;
    unsigned int i;

    context = XMemAllocDefault(sizeof(*context), XAPI_ALLOC_ATTRIBUTES);
    if (!context) {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        goto failed;
    }
    context->flags = flags;
    if (certificate->title_id != title_id) {
        for (i = 0; i < XBE_ALTERNATE_TITLE_COUNT; i++) {
            if (!certificate->alternate_title_ids[i]) {
                goto denied;
            }
            if (title_id == certificate->alternate_title_ids[i]) {
                break;
            }
        }
        // @bug logic: the bound is the list's bytes, not its entries. a full
        // list without title_id passes, and the key is read from past the end
        // of XboxAlternateSignatureKeys
        if (i >= sizeof(certificate->alternate_title_ids)) {
        denied:
            // @bug memory: context isn't freed
            SetLastError(ERROR_ACCESS_DENIED);
        failed:
            return INVALID_HANDLE_VALUE;
        }
        context->key = XboxAlternateSignatureKeys[i];
    } else {
        context->key = XboxSignatureKey;
    }
    XShaHmacInitialize(context->key, XC_SYMMETRIC_KEY_SIZE, context->sha);
    return context;
}

unsigned long __stdcall
XapipCalculateSaveGameSignatureEnd(XapiSignatureContext *context,
                                   unsigned char *signature)
{
    BOOL non_roamable = context->flags & XCALCSIG_FLAG_NON_ROAMABLE;
    BOOL succeeded = TRUE;
    unsigned char roamable[XCALCSIG_SIGNATURE_SIZE];

    if (signature) {
        XShaHmacComputeFinal(context->sha, context->key, XC_SYMMETRIC_KEY_SIZE,
                             non_roamable ? roamable : signature);
        if (non_roamable) {
            succeeded =
                XapiConvertSignatureToNonRoamable(context, roamable, signature);
        }
    }
    XMemFreeDefault(context, XAPI_ALLOC_ATTRIBUTES);
    if (succeeded) {
        return ERROR_SUCCESS;
    }
    return GetLastError();
}

void *__stdcall XapipCalculateContentSignatureBegin(void)
{
    XapiSignatureContext *context =
        XMemAllocDefault(sizeof(*context), XAPI_ALLOC_ATTRIBUTES);
    if (!context) {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return INVALID_HANDLE_VALUE;
    }
    context->key = 0;
    context->flags = XCALCSIG_FLAG_CONTENT;
    XcSHAInit(context->sha);
    return context;
}

// the linker folds this and XapipCalculateContentSignatureUpdate into one
unsigned long __stdcall
XapipCalculateSaveGameSignatureUpdate(XapiSignatureContext *context,
                                      const unsigned char *data,
                                      unsigned long size)
{
    XcSHAUpdate(context->sha, data, size);
    return ERROR_SUCCESS;
}

unsigned long __stdcall
XapipCalculateContentSignatureUpdate(XapiSignatureContext *context,
                                     const unsigned char *data,
                                     unsigned long size)
{
    XcSHAUpdate(context->sha, data, size);
    return ERROR_SUCCESS;
}

unsigned long __stdcall
XapipCalculateContentSignatureEnd(XapiSignatureContext *context,
                                  unsigned char *signature)
{
    if (signature) {
        XcSHAFinal(context->sha, signature);
    }
    XMemFreeDefault(context, XAPI_ALLOC_ATTRIBUTES);
    return ERROR_SUCCESS;
}

void *__stdcall XCalculateSignatureBeginEx(unsigned long flags,
                                           unsigned long title_id)
{
    switch (flags) {
    case XCALCSIG_FLAG_SAVE_GAME:
    case XCALCSIG_FLAG_NON_ROAMABLE:
        return XapipCalculateSaveGameSignatureBegin(flags, title_id);
    case XCALCSIG_FLAG_CONTENT:
    case XCALCSIG_FLAG_DIGEST:
        return XapipCalculateContentSignatureBegin();
    case XCALCSIG_FLAG_ONLINE:
        return XapiOnlineSignatureBegin(flags);
    default:
        SetLastError(ERROR_NOT_SUPPORTED);
        return INVALID_HANDLE_VALUE;
    }
}

void *__stdcall XCalculateSignatureBegin(unsigned long flags)
{
    return XCalculateSignatureBeginEx(flags,
                                      XeImageHeader()->certificate->title_id);
}

unsigned long __stdcall XCalculateSignatureUpdate(void *handle,
                                                  const unsigned char *data,
                                                  unsigned long size)
{
    XapiSignatureContext *context = handle;

    switch (context->flags) {
    case XCALCSIG_FLAG_SAVE_GAME:
    case XCALCSIG_FLAG_NON_ROAMABLE:
        return XapipCalculateSaveGameSignatureUpdate(context, data, size);
    case XCALCSIG_FLAG_CONTENT:
    case XCALCSIG_FLAG_DIGEST:
        return XapipCalculateContentSignatureUpdate(context, data, size);
    case XCALCSIG_FLAG_ONLINE:
        return XapiOnlineSignatureUpdate(context, data, size);
    default:
        return ERROR_NOT_SUPPORTED;
    }
}

unsigned long __stdcall XCalculateSignatureEnd(void *handle,
                                               unsigned char *signature)
{
    XapiSignatureContext *context = handle;

    switch (context->flags) {
    case XCALCSIG_FLAG_SAVE_GAME:
    case XCALCSIG_FLAG_NON_ROAMABLE:
        return XapipCalculateSaveGameSignatureEnd(context, signature);
    case XCALCSIG_FLAG_CONTENT:
    case XCALCSIG_FLAG_DIGEST:
        return XapipCalculateContentSignatureEnd(context, signature);
    case XCALCSIG_FLAG_ONLINE:
        return XapiOnlineSignatureEnd(context, signature);
    default:
        return ERROR_NOT_SUPPORTED;
    }
}
