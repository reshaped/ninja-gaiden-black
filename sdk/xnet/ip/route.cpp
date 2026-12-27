// IP's routes, the headers it fills and the TCP it receives outside the
// security. associations are found here by their peers, and given their keys

#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "xnet/section.h"
#include "xboxkrnl/crypto.h"
#include "xnet/addr.h"
#include "xnet/base.h"
#include "xnet/ip/ip.h"
#include "xnet/ip/dh.h"
#include "xnet/ip/sec.h"
#include "xnet/stack.h"
#include "xnet/wire.h"
#include "xnet/xnet.h"
#include "xonline/client.h"
#include "xonline/kerberos.h"

void XnStack::ip_recv_tcp(XnPacket *packet, XnIpHeader *ip,
                          XnTcpHeader *tcp_header, UINT size)
{
    if (packet->flags & PKTF_BROADCAST) {
        return;
    }
    if (ip->dst == IPADDR_BROADCAST) {
        return;
    }
    if (size < sizeof(XnTcpHeader)) {
        return;
    }
    UINT header_size = TCP_HEADER_LENGTH_SIZE(tcp_header->tail.header_length);
    if (header_size < sizeof(XnTcpHeader) || header_size > size) {
        return;
    }
    if (tcp_header->dst_port == 0 || tcp_header->src_port == 0) {
        return;
    }
    if (!(packet->flags & PKTF_LOOPBACK)) {
        XnPseudoHeader pseudo;
        pseudo.src = ip->src;
        pseudo.dst = ip->dst;
        pseudo.zero = 0;
        pseudo.protocol = IPPROTO_TCP;
        pseudo.length = HTONS((WORD)size);
        if (xnet_checksum(xnet_checksum(0, &pseudo, sizeof(pseudo)), tcp_header,
                          size) != XNET_CHECKSUM_VALID) {
            return;
        }
    }
    if (ip->src == 0) {
        return;
    }
    tcp_recv_segment(packet, ip, XnIpPort(tcp_header->src_port),
                     XnIpPort(tcp_header->dst_port), &tcp_header->tail,
                     (BYTE *)tcp_header + header_size, size - header_size);
}

void XnStack::ip_header_fill(XnPacket *packet, XnIpAddr dst, BYTE protocol)
{
    XnIpHeader *ip = (XnIpHeader *)packet->data;
    ip->version_length =
        IP_VERSION_4 | sizeof(XnIpHeader) / IP_HEADER_LENGTH_UNIT;
    ip->tos = params.ip_tos;
    ip->length = 0;
    ip->id = HTONS((WORD)InterlockedIncrement(&ip_id));
    ip->fragment = 0;
    ip->ttl = params.ip_ttl;
    ip->protocol = protocol;
    ip->src = 0;
    ip->dst = dst;
}

void XnStack::ip_reassembly_flush(void)
{
    while (reassembly_count > 0) {
        ip_reassembly_free(reassemblies.first());
    }
}

void XnStack::route_delete(XnRoute *route)
{
    route_cache_dst = 0;
    route_cache = 0;
    RemoveEntryList(&route->link);
    route->flags |= ROUTE_DELETED;
    route_release(route);
}

XnRoute *XnStack::route_lookup(XnIpAddr dst)
{
    if (dst == 0) {
        return 0;
    }
    if (dst == route_cache_dst) {
        if (route_cache) {
            InterlockedIncrement(&route_cache->refs);
        }
        return route_cache;
    }
    XnRoute *route = 0;
    for (LIST_ENTRY *entry = routes.Flink; entry != &routes;
         entry = entry->Flink) {
        XnRoute *candidate = CONTAINING_RECORD(entry, XnRoute, link);
        if ((dst & candidate->mask) == candidate->dst) {
            route = candidate;
            InterlockedIncrement(&route->refs);
            break;
        }
    }
    route_cache = route;
    route_cache_dst = dst;
    return route;
}

void XnStack::route_add(XnIpAddr dst, XnIpAddr mask, XnIpAddr next, WORD flags,
                        WORD metric)
{
    dst = dst & mask;
    if (!dst.is_valid_unicast() && !(flags & ROUTE_ANY_DST)) {
        return;
    }
    if (!next.is_valid_unicast()) {
        return;
    }
    if (!mask.is_valid_mask()) {
        return;
    }
    XnRoute *route;
    LIST_ENTRY *entry;
    LIST_ENTRY *next_entry;
    // @hack spelling: the next entry read before the tests, where the loop's
    // step would read entry->Flink
    for (entry = routes.Flink; entry != &routes; entry = next_entry) {
        next_entry = entry->Flink;
        route = CONTAINING_RECORD(entry, XnRoute, link);
        if (route->dst == dst && route->mask == mask &&
            (mask != 0 || route->next_hop == next)) {
            RemoveEntryList(&route->link);
            // @hack spelling: goto found skips the allocation. a break plus a
            // check of entry after the loop avoids the jump
            goto found;
        }
    }
    route = (XnRoute *)pool_alloc_zeroed(sizeof(XnRoute), '7TEN');
    if (route == 0) {
        return;
    }
    route->refs = 1;
found:
    route_cache_dst = 0;
    route_cache = 0;
    route->flags = flags;
    route->metric = metric;
    route->dst = dst;
    route->mask = mask;
    route->next_hop = next;
    // @hack spelling: the next entry read before the tests, where the loop's
    // step would read entry->Flink
    for (entry = routes.Flink; entry != &routes; entry = next_entry) {
        next_entry = entry->Flink;
        XnRoute *other = CONTAINING_RECORD(entry, XnRoute, link);
        if (mask > other->mask) {
            break;
        }
        if (mask == other->mask && metric < other->metric) {
            break;
        }
    }
    route->link.Flink = entry;
    route->link.Blink = entry->Blink;
    entry->Blink->Flink = &route->link;
    entry->Blink = &route->link;
}

#define ROUTE_HOST_MASK 0xffffffff

void XnStack::route_redirect(XnIpAddr dst, XnIpAddr old, XnIpAddr new_next)
{
    if (!dst.is_valid_unicast() || !new_next.is_valid_unicast()) {
        return;
    }
    if ((addr & mask) != (new_next & mask)) {
        return;
    }
    XnRoute *route = route_lookup(dst);
    if (route == 0) {
        return;
    }
    if (route->next_hop != old) {
        route_release(route);
    } else {
        // @bug memory: route_lookup's reference is never let go, so the pool
        // never gets the route's block back
        route_add(dst, ROUTE_HOST_MASK, new_next, ROUTE_REDIRECT, 1);
    }
}

XnSecAssoc *XnStack::sec_assoc_lookup_peer(const XNADDR *xnaddr,
                                           const XNKID *xnkid)
{
    XnSecAssoc *assoc = sec_assocs;
    for (UINT left = params.startup.cfgSecRegMax; left > 0; assoc++, left--) {
        if (assoc->state != SEC_STATE_FREE &&
            !(assoc->flags & SEC_ASSOC_SERVER) &&
            memcmp(assoc->peer_xnaddr.abEnet, xnaddr->abEnet,
                   sizeof(xnaddr->abEnet)) == 0 &&
            memcmp(&assoc->key_reg->xnkid, xnkid, sizeof(XNKID)) == 0) {
            return assoc;
        }
    }
    return 0;
}

XnSecAssoc *XnStack::sec_assoc_lookup_server(XnIpAddr addr, DWORD service_id,
                                             XoGatewayKeyExchange *info)
{
    XnSecAssoc *assoc = sec_assocs;
    for (UINT left = params.startup.cfgSecRegMax; left > 0; assoc++, left--) {
        if (assoc->state != SEC_STATE_FREE &&
            (assoc->flags & SEC_ASSOC_SERVER) && assoc->peer_addr == addr) {
            if (assoc->service_id == service_id) {
                return assoc;
            }
            XoGatewayKeyExchange *assoc_info =
                xo ? xo->service_key_exchange_for_xnet(assoc->service_id) : 0;
            if (assoc_info && info->ticket_index == assoc_info->ticket_index) {
                return assoc;
            }
        }
    }
    return 0;
}

void XnStack::sec_assoc_set_times(XnSecAssoc *assoc)
{
    assoc->recv_tick = ticks;
    assoc->xmit_tick = ticks;
    assoc->pulse_tick = ticks;
    assoc->pulse_interval_ticks = params.sec_pulse_seconds * TICKS_PER_SECOND;
    assoc->timeout_ticks = params.sec_timeout_tens * 10 * TICKS_PER_SECOND;
}

void XnStack::sec_keys_derive_exchange(XnSecAssoc *assoc, const XNADDR *xnaddr,
                                       const BYTE *key, UINT key_size,
                                       const BYTE *x, const BYTE *gx,
                                       const BYTE *gy, BOOL initiator)
{
    BYTE secret[DH_VALUE_SIZE];
    BYTE ivs[XC_SERVICE_DIGEST_SIZE];
    UINT secret_size;
    if (assoc->flags & SEC_ASSOC_ONLINE_PEER) {
        memcpy(secret + (initiator ? 0 : sizeof(XNADDR)), xnaddr,
               sizeof(XNADDR));
        memcpy(secret + (initiator ? sizeof(XNADDR) : 0), &assoc->peer_xnaddr,
               sizeof(XNADDR));
        secret_size = 2 * sizeof(XNADDR);
    } else {
        if (memcmp(gy, xnet_dh_generator, DH_VALUE_SIZE) == 0) {
            // the peer's y is 1, so the secret is gx itself
            memcpy(secret, gx, DH_VALUE_SIZE);
        } else {
            XcModExp((DWORD *)secret, (const DWORD *)gy, (const DWORD *)x,
                     (const DWORD *)xnet_dh_prime,
                     sizeof(secret) / sizeof(DWORD));
        }
        secret_size = DH_VALUE_SIZE;
    }
    BYTE *out = initiator ? (BYTE *)&assoc->keys[SEC_KEYS_XMIT]
                          : (BYTE *)&assoc->keys[SEC_KEYS_RECV];
    for (int i = 0; i < SEC_DERIVE_DIGESTS; i++) {
        XcHMAC(key, key_size, secret, secret_size, (BYTE *)assoc->nonces,
               sizeof(assoc->nonces), out);
        out += XC_SERVICE_DIGEST_SIZE;
        secret[0]++;
        if (i == SEC_DERIVE_DIGESTS - 2) {
            out = ivs;
        } else if (i & 1) {
            out = initiator ? (BYTE *)&assoc->keys[SEC_KEYS_RECV]
                            : (BYTE *)&assoc->keys[SEC_KEYS_XMIT];
        }
    }
    XcDESKeyParity(assoc->keys[SEC_KEYS_XMIT].keys.des,
                   sizeof(assoc->keys[SEC_KEYS_XMIT].keys.des));
    XcDESKeyParity(assoc->keys[SEC_KEYS_RECV].keys.des,
                   sizeof(assoc->keys[SEC_KEYS_RECV].keys.des));
    memcpy(assoc->keys[SEC_KEYS_XMIT].keys.iv,
           initiator ? ivs : ivs + ESP_BLOCK_SIZE, ESP_BLOCK_SIZE);
    memcpy(assoc->keys[SEC_KEYS_RECV].keys.iv,
           initiator ? ivs + ESP_BLOCK_SIZE : ivs, ESP_BLOCK_SIZE);
}

BOOL XnStack::sec_addr_is_reset(XnIpAddr addr)
{
    if (addr.is_secure()) {
        XnDpcScope dpc;
        XnSecAssoc *assoc = sec_assoc_lookup(addr);
        return assoc == 0 || assoc->state == SEC_STATE_RESET;
    }
    return FALSE;
}

BOOL XnStack::esp_unwrap_tcp(XnPacket *packet, XnIpAddr addr)
{
    XnSecAssoc *assoc = sec_assoc_lookup(addr);
    if (assoc == 0) {
        return FALSE;
    }
    if (assoc->state < SEC_STATE_READY) {
        return FALSE;
    }
    XnEspHeader *esp = (XnEspHeader *)packet->ip_body();
    BYTE *trailer = packet->data + packet->size - ESP_TRAILER_SIZE;
    UINT data_size;
    UINT pad_size;
    UINT overlap;
    UINT carried;
    UINT vdp_size;
    packet->esp_layout(&data_size, &pad_size, &overlap, &carried, &vdp_size, 0,
                       0);
    DWORD seq = ((DWORD)packet->esp_seq_high << 16) | *(WORD *)trailer;
    BYTE *data = (BYTE *)(esp + 1);
    // the digest covers the trailer as esp_xmit hashed it
    BYTE digest[ESP_DIGEST_SIZE];
    memcpy(digest, trailer + ESP_TRAILER_DIGEST, sizeof(digest));
    *(WORD *)(trailer + ESP_TRAILER_DIGEST) = (WORD)(seq >> 16);
    *(DWORD *)(trailer + ESP_TRAILER_SPI) = esp->spi;
    *(DWORD *)(trailer + ESP_TRAILER_ZEROS) = 0;
    if (!xnet_hmac_verify(assoc->keys[SEC_KEYS_XMIT].keys.hmac,
                          sizeof(assoc->keys[SEC_KEYS_XMIT].keys.hmac),
                          data + data_size,
                          ESP_DIGEST_COVERED(carried - overlap + vdp_size),
                          data, data_size, digest, sizeof(digest))) {
        return FALSE;
    }
    if (data_size > 0) {
        if (data_size % ESP_BLOCK_SIZE != 0) {
            return FALSE;
        }
        BYTE iv[ESP_BLOCK_SIZE];
        esp_iv((const DWORD *)assoc->keys[SEC_KEYS_XMIT].keys.iv, seq,
               (DWORD *)iv);
        des_crypt(XC_SERVICE_DECRYPT, assoc->keys[SEC_KEYS_XMIT].keys.des,
                  assoc->keys[SEC_KEYS_XMIT].des_size, iv, data, data_size);
    }
    return TRUE;
}
