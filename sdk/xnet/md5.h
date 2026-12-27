// MD5, for PPP's authentication and XOnline's Kerberos
#ifndef XNET_MD5_H
#define XNET_MD5_H
#include <windef.h>

// the digest of one message, from xnet_md5_init to xnet_md5_final
struct XnMd5Context {
    DWORD signature; // XN_MD5_SIGNATURE while a message is open, and then 0
    DWORD block[16]; // the message's bytes past its last whole 64-byte block
    DWORD state[4];
    // the message's length in bits
    DWORD bits_low;
    DWORD bits_high;
    BYTE digest[16]; // xnet_md5_final's result
    BYTE pad_6c[4];
};

#define XN_MD5_SIGNATURE ' 5DM'

// each returns TRUE. xnet_md5_update and xnet_md5_final return FALSE for a
// context with no message open, and xnet_md5_final then leaves a digest that
// means nothing

BOOL __stdcall xnet_md5_init(XnMd5Context *context);
BOOL __stdcall xnet_md5_update(XnMd5Context *context, const BYTE *data,
                               UINT size);
// put the message's digest in context's digest, and close the message
BOOL __stdcall xnet_md5_final(XnMd5Context *context);

#endif
