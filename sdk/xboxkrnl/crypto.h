// the kernel's SHA-1, HMAC, RC4, DES, modular powers and PKCS #1 signatures
#ifndef XBOXKRNL_CRYPTO_H
#define XBOXKRNL_CRYPTO_H
#include <xboxkrnl.h>

#ifdef __cplusplus
extern "C" {
#endif

// every size is in bytes
#define XC_SHA_CONTEXT_SIZE 0x74
#define XC_SERVICE_DIGEST_SIZE 20 // SHA-1's, and HMAC's
#define XC_RC4_STATE_SIZE 0x104
#define XC_SERVICE_DES_KEYSIZE 8
#define XC_SERVICE_DES3_KEYSIZE 24
#define XC_SERVICE_DES3_TABLESIZE 0x180
#define XC_SERVICE_DES_BLOCKLEN 8

// for the cipher of XcKeyTable and XcBlockCryptCBC
#define XC_SERVICE_DES_CIPHER 0
#define XC_SERVICE_DES3_CIPHER 1
// for XcBlockCryptCBC's encrypt
#define XC_SERVICE_DECRYPT 0
#define XC_SERVICE_ENCRYPT 1

// context is the caller's, XC_SHA_CONTEXT_SIZE bytes. digest gets
// XC_SERVICE_DIGEST_SIZE bytes
void __stdcall XcSHAInit(UCHAR *context);
void __stdcall XcSHAUpdate(UCHAR *context, const UCHAR *data, ULONG length);
void __stdcall XcSHAFinal(UCHAR *context, UCHAR *digest);
// give the HMAC-SHA-1, under key, of data with data_2 after it. data_2 may be
// null where length_2 is 0
void __stdcall XcHMAC(const UCHAR *key, ULONG key_length, const UCHAR *data,
                      ULONG length, const UCHAR *data_2, ULONG length_2,
                      UCHAR *digest);
// XcRC4Key fills state, XC_RC4_STATE_SIZE bytes. XcRC4Crypt encrypts or
// decrypts data in place, and the next call goes on from there
void __stdcall XcRC4Key(UCHAR *state, ULONG key_length, const UCHAR *key);
void __stdcall XcRC4Crypt(UCHAR *state, ULONG length, UCHAR *data);
// give each byte of a DES key odd parity
void __stdcall XcDESKeyParity(UCHAR *key, ULONG length);
// fill table, for XcBlockCryptCBC, from cipher's key. XC_SERVICE_DES3_TABLESIZE
// bytes hold either cipher's table
void __stdcall XcKeyTable(ULONG cipher, UCHAR *table, const UCHAR *key);
// encrypt or decrypt whole blocks, length bytes in all. output may be input.
// chain is the initial vector, one block, and is written over
void __stdcall XcBlockCryptCBC(ULONG cipher, ULONG length, UCHAR *output,
                               const UCHAR *input, const UCHAR *table,
                               ULONG encrypt, UCHAR *chain);
// set result to base to the power of exponent, modulo modulus. each number has
// words 32-bit words, the lowest first. it returns 0 on failure
int __stdcall XcModExp(ULONG *result, const ULONG *base, const ULONG *exponent,
                       const ULONG *modulus, ULONG words);
// return TRUE when signature signs digest, a SHA-1 digest, under public_key
BOOLEAN __stdcall XcVerifyPKCS1Signature(const UCHAR *signature,
                                         const UCHAR *public_key,
                                         const UCHAR *digest);

#ifdef __cplusplus
}
#endif

#endif
