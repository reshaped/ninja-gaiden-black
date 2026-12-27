// IP startup, release of routes and reassemblies, and security keys and ciphers

#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winnt.h>
#include <winsockx.h>
#include <xboxkrnl.h>
#include "xnet/section.h"
#include "xapi/image.h"
#include "xboxkrnl/console.h"
#include "xboxkrnl/crypto.h"
#include "xboxkrnl/types.h"
#include "xnet/base.h"
#include "xnet/ip/ip.h"
#include "xnet/ip/dh.h"
#include "xnet/ip/logon.h"
#include "xnet/ip/sec.h"
#include "xnet/stack.h"
#include "xnet/timer.h"
#include "xnet/xnet.h"

const unsigned char xnet_dh_prime[DH_VALUE_SIZE] = {
#include "xnet/ip/ip/xnet_dh_prime.inc"
};

const unsigned char xnet_dh_generator[DH_VALUE_SIZE] = {
#include "xnet/ip/ip/xnet_dh_generator.inc"
};

void XnStack::logon_challenge_free(void)
{
    if (logon_challenge) {
        LocalFree(logon_challenge);
    }
}

void XnStack::ip_reassembly_free(XnPacket *packet)
{
    reassemblies.remove(packet);
    reassembly_count--;
    timer_set(&((XnIpReassembly *)packet)->timer, TIMER_INFINITE);
    packet_free(packet);
}

void XnStack::ip_reassembly_timeout(XnTimer *timer)
{
    ip_reassembly_free(CONTAINING_RECORD(timer, XnIpReassembly, timer));
}

void XnStack::route_release(XnRoute *route)
{
    if (InterlockedDecrement(&route->refs) == 0) {
        pool_free(route);
    }
}

XnKeyReg *XnStack::key_reg_lookup(const XNKID *xnkid)
{
    XnKeyReg *key_reg = key_regs;
    UINT left = key_reg_count;
    while (left-- > 0) {
        if (memcmp(&key_reg->xnkid, xnkid, sizeof(XNKID)) == 0) {
            return key_reg;
        }
        key_reg++;
    }
    return 0;
}

void XnStack::des_crypt(DWORD op, const BYTE *key, UINT key_size,
                        const BYTE *iv, BYTE *data, UINT size)
{
    BYTE table[XC_SERVICE_DES3_TABLESIZE];
    BYTE chain[ESP_BLOCK_SIZE];
    DWORD cipher = key_size != XC_SERVICE_DES_KEYSIZE ? XC_SERVICE_DES3_CIPHER
                                                      : XC_SERVICE_DES_CIPHER;
    XcKeyTable(cipher, table, key);
    memcpy(chain, iv, sizeof(chain));
    XcBlockCryptCBC(cipher, size, data, data, table, op, chain);
}

void XnStack::sec_keys_derive_secret(XnSecAssoc *assoc, const BYTE *key,
                                     UINT key_size, BYTE *data, UINT data_size,
                                     BOOL initiator)
{
    BYTE ivs[XC_SERVICE_DIGEST_SIZE];
    BYTE *out = initiator ? (BYTE *)&assoc->keys[SEC_KEYS_XMIT]
                          : (BYTE *)&assoc->keys[SEC_KEYS_RECV];
    BYTE first = data[0];
    for (int i = 0; i < SEC_DERIVE_DIGESTS; i++) {
        XcHMAC(key, key_size, data, data_size, (BYTE *)assoc->nonces,
               sizeof(assoc->nonces), out);
        out += XC_SERVICE_DIGEST_SIZE;
        data[0]++;
        if (i == SEC_DERIVE_DIGESTS - 2) {
            out = ivs;
        } else if (i & 1) {
            out = initiator ? (BYTE *)&assoc->keys[SEC_KEYS_RECV]
                            : (BYTE *)&assoc->keys[SEC_KEYS_XMIT];
        }
    }
    data[0] = first;
    XcDESKeyParity(assoc->keys[SEC_KEYS_XMIT].keys.des,
                   sizeof(assoc->keys[SEC_KEYS_XMIT].keys.des));
    XcDESKeyParity(assoc->keys[SEC_KEYS_RECV].keys.des,
                   sizeof(assoc->keys[SEC_KEYS_RECV].keys.des));
    memcpy(assoc->keys[SEC_KEYS_XMIT].keys.iv,
           initiator ? ivs : ivs + ESP_BLOCK_SIZE, ESP_BLOCK_SIZE);
    memcpy(assoc->keys[SEC_KEYS_RECV].keys.iv,
           initiator ? ivs + ESP_BLOCK_SIZE : ivs, ESP_BLOCK_SIZE);
}

void XnStack::event_timer_fire(XnTimer *timer)
{
    XnEventTimer *event_timer = (XnEventTimer *)timer;
    if (event_timer->event) {
        KeSetEvent(event_timer->event, EVENT_INCREMENT, FALSE);
        ObfDereferenceObject(event_timer->event);
        event_timer->event = 0;
    }
}

void XnStack::esp_iv(const DWORD *base_iv, DWORD seq, DWORD *iv)
{
    ULARGE_INTEGER first;
    ULARGE_INTEGER second;
    first.QuadPart = (ULONGLONG)base_iv[0] * seq;
    second.QuadPart = (ULONGLONG)base_iv[1] * seq;
    iv[0] = first.LowPart ^ second.HighPart;
    iv[1] = first.HighPart ^ second.LowPart;
}

void XnStack::dpc_level_set(BOOL raise)
{
    if (raise) {
        KeRaiseIrqlToDpcLevel();
    } else {
        KfLowerIrql(PASSIVE_LEVEL);
    }
}

NTSTATUS XnStack::ip_init(XnInitParams *init)
{
    BYTE digests[XC_SERVICE_DIGEST_SIZE * 2];
    // the system link's keys are cut from HMACs of this under XboxLANKey, one
    // HMAC for each index
    struct {
        BYTE index;
        BYTE lan_key[16]; // the title's
    } input;
    NTSTATUS status = enet_init(init);
    if (!NT_SUCCESS(status)) {
        return status;
    }
    flags_set(STACK_IP_INIT);
    status = addressing_init();
    if (!NT_SUCCESS(status)) {
        return status;
    }
    InitializeListHead(&routes);
    key_regs = (XnKeyReg *)sys_alloc_zeroed(
        params.startup.cfgKeyRegMax * sizeof(XnKeyReg), 'oTEN');
    // @bug logic: this return and the two below give WSAENOBUFS for a
    // failed allocation, where base_init and nic_init give XN_E_NOBUFS.
    // WSAENOBUFS is above 0, so sock_init takes it for success. the stack
    // then runs with IP half set up. sweep_each stays 0, and sec_assoc_sweep
    // divides by it at the clock's first tick
    if (key_regs == 0) {
        return WSAENOBUFS;
    }
    sec_assocs = (XnSecAssoc *)sys_alloc_zeroed(
        params.startup.cfgSecRegMax * sizeof(XnSecAssoc), 'pTEN');
    if (sec_assocs == 0) {
        return WSAENOBUFS;
    }
    logon_challenge =
        (XnLogonChallenge *)LocalAlloc(LMEM_ZEROINIT, sizeof(XnLogonChallenge));
    if (logon_challenge == 0) {
        return WSAENOBUFS;
    }
    memcpy(input.lan_key, XeImageHeader()->certificate->lan_key,
           sizeof(input.lan_key));
    input.index = 0;
    XcHMAC(XboxLANKey, sizeof(XboxLANKey), (BYTE *)&input, sizeof(input), 0, 0,
           digests);
    input.index = 1;
    XcHMAC(XboxLANKey, sizeof(XboxLANKey), (BYTE *)&input, sizeof(input), 0, 0,
           digests + XC_SERVICE_DIGEST_SIZE);
    memcpy(system_link_keys.hmac, digests, sizeof(system_link_keys.hmac));
    memcpy(system_link_keys.des, digests + sizeof(system_link_keys.hmac),
           sizeof(system_link_keys.des));
    XcDESKeyParity(system_link_keys.des, sizeof(system_link_keys.des));
    input.index = 2;
    XcHMAC(XboxLANKey, sizeof(XboxLANKey), (BYTE *)&input, sizeof(input), 0, 0,
           digests);
    memcpy(system_link_keys.iv, digests, sizeof(system_link_keys.iv));
    random_bytes((BYTE *)&sec_assoc_seq, sizeof(sec_assoc_seq));
    sweep_each = params.sec_sweep_seconds * TICKS_PER_SECOND;
    KeQuerySystemTime(&keyex_clock);
    secure_port = XNET_PORT_SECURE_DEFAULT;
    random_bytes((BYTE *)&ip_id, sizeof(ip_id));
    return 0;
}
