// stored accounts. lists the users a title can log on with, from the
// configuration and the memory units, and saves the machine account

#include <stddef.h>
#include <string.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <xinput.h>
#include <xonline.h>
#include "xboxkrnl/console.h"
#include "xboxkrnl/crypto.h"
#include "xnet/config.h"
#include "xonline/cache.h"
#include "xonline/client.h"
#include "xonline/section.h"
#include "xonline/users.h"
#include "xpp/devices.h"
#include "xpp/mu/device.h"
#include "xpp/usbd/device.h"
#include "xonline/users/text.inc"

// the bytes of a stored user that its signature covers
#define SIGNED_SIZE offsetof(XoStoredUser, signature)

// a user's entry in the XO_CONFIG_USER_LIST sector
struct XoUserListEntry {
    DWORD present;
    BYTE chain[XC_SERVICE_DES_BLOCKLEN]; // what the user's key is sealed with
};

static inline BOOL xo_config_write(HANDLE config, DWORD sector,
                                   const void *buffer)
{
    return xnet_config_write(config, sector, buffer, XN_CONFIG_DATA_SIZE);
}

void CXo::users_cache_open_finish()
{
    if (users_cache.state == XO_CACHE_SLOT_OPENING) {
        HRESULT hr;
        do {
            hr = task_continue(users_cache.task);
        } while (hr == XONLINETASK_S_RUNNING);
        if (hr < 0) {
            users_cache_close();
            return;
        }
        users_cache.state = XO_CACHE_SLOT_OPEN;
    }
}

void CXo::user_from_stored(const XoStoredUser *stored, DWORD options,
                           XONLINE_USER *user)
{
    memcpy(user, stored, sizeof(*stored));
    user->xuid.dwUserFlags = 0;
    user->hr = S_OK;
    if (options & XO_USER_FROM_MU) {
        user->dwUserOptions |= options;
    }
}

void CXo::stored_user_seal(XoStoredUser *stored, const BYTE *chain)
{
    BYTE digest[XC_SERVICE_DIGEST_SIZE];

    if (chain != 0) {
        XcHMAC(XboxHDKey, XO_KEY_SIZE, (const BYTE *)stored, SIGNED_SIZE, 0, 0,
               digest);
        xo_key_crypt(CIPHER_SEED_0_TEXT, CIPHER_SEED_1_TEXT, XboxHDKey, chain,
                     stored->key, XC_SERVICE_ENCRYPT);
    } else {
        XcHMAC((const BYTE *)MU_SIGNATURE_KEY_TEXT, XO_KEY_SIZE,
               (const BYTE *)stored, SIGNED_SIZE, 0, 0, digest);
        xo_key_crypt(CIPHER_SEED_0_TEXT, CIPHER_SEED_1_TEXT,
                     (const BYTE *)MU_KEY_TEXT, MU_CHAIN_TEXT, stored->key,
                     XC_SERVICE_ENCRYPT);
    }
    memcpy(stored->signature, digest, sizeof(stored->signature));
}

BOOL CXo::stored_user_unseal(XoStoredUser *stored, const BYTE *chain)
{
    BYTE digest[XC_SERVICE_DIGEST_SIZE];

    if (chain != 0) {
        xo_key_crypt(CIPHER_SEED_0_TEXT, CIPHER_SEED_1_TEXT, XboxHDKey, chain,
                     stored->key, XC_SERVICE_DECRYPT);
        XcHMAC(XboxHDKey, XO_KEY_SIZE, (const BYTE *)stored, SIGNED_SIZE, 0, 0,
               digest);
    } else {
        xo_key_crypt(CIPHER_SEED_0_TEXT, CIPHER_SEED_1_TEXT,
                     (const BYTE *)MU_KEY_TEXT, MU_CHAIN_TEXT, stored->key,
                     XC_SERVICE_DECRYPT);
        XcHMAC((const BYTE *)MU_SIGNATURE_KEY_TEXT, XO_KEY_SIZE,
               (const BYTE *)stored, SIGNED_SIZE, 0, 0, digest);
    }
    if (memcmp(stored->signature, digest, sizeof(stored->signature)) != 0) {
        return FALSE;
    }
    if (stored->dwUserOptions & XO_USER_MU_MASK) {
        return FALSE;
    }
    if (stored->xuid.dwUserFlags != 0) {
        return FALSE;
    }
    if (stored->szGamertag[sizeof(stored->szGamertag) - 1] != 0) {
        return FALSE;
    }
    if (stored->domain[sizeof(stored->domain) - 1] != 0) {
        return FALSE;
    } else {
        return stored->kerberosRealm[sizeof(stored->kerberosRealm) - 1] == 0;
    }
}

void CXo::user_list_add(XoStoredUser *stored, const BYTE *chain, DWORD options,
                        ULONGLONG *times, XONLINE_USER *list, DWORD *count)
{
    if (!stored_user_unseal(stored, chain)) {
        return;
    }
    // users without a cached timestamp sort last with time 0
    XoUserCacheEntry entry;
    memset(&entry, 0, sizeof(entry));
    if (users_cache.cache != 0) {
        XoCacheItem lookup;
        memset(&lookup, 0, sizeof(lookup));
        entry.id = stored->xuid.qwUserID;
        lookup.key = (BYTE *)&entry;
        cache_lookup(users_cache.cache, &lookup);
    }
    // @hack spelling: existing_count copies *count. each move increments j and
    // decrements the destination index to
    DWORD existing_count = *count;
    DWORD i;
    for (i = 0; i < *count; i++) {
        if (list[i].xuid.qwUserID == stored->xuid.qwUserID) {
            if (list[i].version < stored->version) {
                user_from_stored(stored, options, &list[i]);
            }
            return;
        }
    }
    for (i = 0; i < *count; i++) {
        if (times[i] < entry.time) {
            break;
        }
    }
    DWORD to = existing_count;
    for (DWORD j = i; existing_count > j; j++) {
        list[to] = list[to - 1];
        times[to] = times[to - 1];
        to--;
    }
    user_from_stored(stored, options, &list[i]);
    times[i] = entry.time;
    (*count)++;
}

#define USER_LIST_ENTRIES 8 // in the XO_CONFIG_USER_LIST sector
#define CONTROLLER_PORTS 4
#define PORT_SLOTS 2 // for memory units
#define MU_USER_OFFSET 0x50 // of a memory unit's user, in its first sector

HRESULT CXo::users_get(XONLINE_USER *list, DWORD *count)
{
    ULONGLONG times[XONLINE_MAX_STORED_ONLINE_USERS];
    BYTE sector[XN_CONFIG_DATA_SIZE];
    XoUserListEntry entries[USER_LIST_ENTRIES];

    if (this == 0) {
        return XONLINE_E_NOT_INITIALIZED;
    }
    memset(list, 0, sizeof(XONLINE_USER) * XONLINE_MAX_STORED_ONLINE_USERS);
    *count = 0;
    users_cache_open_finish();
    if (!xo_config_read(config,
                        xo_config_base(service_name) + XO_CONFIG_USER_LIST,
                        sector)) {
        memset(sector, 0, sizeof(sector));
    }
    memcpy(entries, sector, sizeof(entries));
    for (DWORD i = 0; i < USER_LIST_ENTRIES; i++) {
        if (entries[i].present != 0) {
            if (!xo_config_read(
                    config, xo_config_base(service_name) + XO_CONFIG_USERS + i,
                    sector)) {
                memset(sector, 0, sizeof(sector));
            }
            user_list_add((XoStoredUser *)sector, entries[i].chain, 0, times,
                          list, count);
        }
    }
    if (*(DWORD *)service_name != XO_SERVICE_GSRV) {
        DWORD devices = xpp_peek_devices(XDEVICE_TYPE_MEMORY_UNIT, 0, 0);
        for (DWORD port = 0; port < CONTROLLER_PORTS; port++) {
            for (DWORD slot = 0; slot < PORT_SLOTS; slot++) {
                if (devices & (1 << (port + slot * XPP_PORT_BOTTOM_SLOT))) {
                    // @bug mismatched-call: XReadMUMetaData returns a Win32
                    // error, and SUCCEEDED passes every one. after a failed
                    // read, user_list_add gets what sector held before. that
                    // fails to unseal, so no user goes in
                    if (SUCCEEDED(XReadMUMetaData(port, slot, sector,
                                                  MU_USER_OFFSET,
                                                  sizeof(XoStoredUser)))) {
                        user_list_add((XoStoredUser *)sector, 0,
                                      XO_USER_FROM_MU | (port << 1 | slot)
                                                            << XO_USER_MU_SHIFT,
                                      times, list, count);
                    }
                }
            }
        }
    }
    return S_OK;
}

BOOL CXo::machine_account_save()
{
    BYTE sector[XN_CONFIG_DATA_SIZE];

    // the sector's bytes past the account stay as they are
    if (!xo_config_read(
            config, xo_config_base(service_name) + XO_CONFIG_MACHINE, sector)) {
        memset(sector, 0, sizeof(sector));
    }
    memcpy(sector, &machine, sizeof(machine));
    stored_user_seal((XoStoredUser *)sector, (const BYTE *)MACHINE_CHAIN_TEXT);
    // @hack redundant: the BOOL from xo_config_write is compared with FALSE,
    // though it can be returned as is
    return xo_config_write(config,
                           xo_config_base(service_name) + XO_CONFIG_MACHINE,
                           sector) != FALSE;
}
