// a console keeps its own account and those of its users in configuration
// sectors. memory units hold users too. each account key is sealed
#ifndef XONLINE_USERS_H
#define XONLINE_USERS_H

#include <string.h>
#include <xonline.h>
#include "xboxkrnl/crypto.h"
#include "xnet/config.h"

// the 32-bit service ID for GSRV. these titles use dedicated sectors and skip
// memory units
#define XO_SERVICE_GSRV 0x56525347
#define XO_CONFIG_GSRV_BASE 12

// the sectors of the accounts, counted from xo_config_base's
#define XO_CONFIG_MACHINE 1 // the console's own account
#define XO_CONFIG_USER_LIST 3 // which users there are
#define XO_CONFIG_USERS 4 // the first of the users, a sector each

// the bits of dwUserOptions that say which memory unit a user was read from. a
// stored user has none of them
#define XO_USER_MU_MASK 0xf0000000
#define XO_USER_FROM_MU 0x80000000
// starting bit of port * 2 + slot
#define XO_USER_MU_SHIFT 28

// bytes, of a user's, a ticket's or the hard disk's key
#define XO_KEY_SIZE 16

#pragma pack(push, 4)

// XONLINE_USER without its hr, as a sector or a memory unit holds it
struct XoStoredUser {
    XUID xuid;
    char szGamertag[16];
    DWORD dwUserOptions;
    BYTE passcode[4];
    char domain[20];
    char kerberosRealm[24];
    BYTE key[16]; // sealed
    DWORD version;
    // the start of an HMAC of the fields before it, with key unsealed
    BYTE signature[8];
};

#pragma pack(pop)

// an entry of XO_CACHE_USERS
struct XoUserCacheEntry {
    ULONGLONG id;
    ULONGLONG time; // the FILETIME of the user's last logon
    DWORD unk_10;
    DWORD unk_14;
};

// return the sector that XO_CONFIG_MACHINE and the rest are counted from.
// service_name is the certificate's online service
__forceinline DWORD xo_config_base(const char *service_name)
{
    return *(const DWORD *)service_name == XO_SERVICE_GSRV ? XO_CONFIG_GSRV_BASE
                                                           : 0;
}

// read a sector into buffer, of XN_CONFIG_DATA_SIZE bytes. it returns FALSE
// where the sector can't be read
static inline BOOL xo_config_read(HANDLE config, DWORD sector, void *buffer)
{
    return xnet_config_read(config, sector, buffer, XN_CONFIG_DATA_SIZE);
}

// seal or unseal data, a key, in place, under a cipher's key made from key and
// the two seeds. encrypt is XC_SERVICE_ENCRYPT or XC_SERVICE_DECRYPT, and chain
// the initialization vector, of XC_SERVICE_DES_BLOCKLEN bytes
__forceinline void xo_key_crypt(const char *seed_0, const char *seed_1,
                                const BYTE *key, const void *chain, BYTE *data,
                                DWORD encrypt)
{
    BYTE table[XC_SERVICE_DES3_TABLESIZE];
    BYTE cipher_key[XC_SERVICE_DES3_KEYSIZE];
    BYTE feedback[XC_SERVICE_DES_BLOCKLEN];
    memcpy(feedback, chain, sizeof(feedback));
    XcHMAC((const BYTE *)seed_0, XO_KEY_SIZE, key, XO_KEY_SIZE, 0, 0,
           cipher_key);
    XcHMAC((const BYTE *)seed_1, XO_KEY_SIZE, key, XO_KEY_SIZE, 0, 0,
           cipher_key + sizeof(cipher_key) - XC_SERVICE_DIGEST_SIZE);
    XcDESKeyParity(cipher_key, sizeof(cipher_key));
    XcKeyTable(XC_SERVICE_DES3_CIPHER, table, cipher_key);
    XcBlockCryptCBC(XC_SERVICE_DES3_CIPHER, XO_KEY_SIZE, data, data, table,
                    encrypt, feedback);
}

#endif
