// online signatures, those of XCALCSIG_FLAG_ONLINE, which are made under a key
// that the logon gets
#ifndef XONLINE_SIGNATURE_H
#define XONLINE_SIGNATURE_H

#include <windef.h>

// a signature is a copy of header, and then an HMAC-SHA1 under key. the HMAC is
// of the data's SHA-1 digest
struct XoSignatureKey {
    BYTE header[0x50];
    BYTE key[20];
};

// have XCalculateSignatureBegin, Update and End make online signatures here.
// the C runtime calls it before main. it returns 0
int __cdecl xo_signature_install(void);

#endif
