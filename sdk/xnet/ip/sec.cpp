// IP traffic inside and outside the security layer, association lifetimes,
// logon and the NAT probe

#include <stddef.h>
#include <string.h>
#include <windef.h>
#include <winnt.h>
#include <winsockx.h>
#include <xboxkrnl.h>
#include "xnet/section.h"
#include "xboxkrnl/console.h"
#include "xboxkrnl/crypto.h"
#include "xboxkrnl/io.h"
#include "xboxkrnl/types.h"
#include "xnet/addr.h"
#include "xnet/addressing/addressing.h"
#include "xnet/base.h"
#include "xnet/ip/ip.h"
#include "xnet/ip/keyex.h"
#include "xnet/ip/logon.h"
#include "xnet/ip/sec.h"
#include "xnet/stack.h"
#include "xnet/timer.h"
#include "xnet/wire.h"
#include "xnet/xnet.h"
#include "xonline/client.h"
#include "xonline/kerberos.h"
#include "xnet/ip/sec/text.inc"

// the size that KEYEX_OPT_PADDING brings a shorter request to a server up to
#define KEYEX_SERVER_MSG_SIZE 0x534

// the record that opens KEYEX_TICKET_REQUEST
struct XnKeyExTicketRequest {
    XnSecMsgHeader header;
    WORD unk_4; // sent as 0. nothing reads it
    WORD unk_6; // sent as 0. nothing reads it
    XNKID xnkid; // the one server_info.xnkid points to
    DWORD spi;
    BYTE nonce_initiator[8];
    DWORD user_flags; // XOnline's user_flags_word for the service
};

// the record that opens KEYEX_SERVER_REQUEST
struct XnKeyExServerRequest {
    XnSecMsgHeader header;
    WORD unk_4; // sent as 0. nothing reads it
    WORD flags; // KEYEX_SERVER_LOGON or 0
    DWORD spi;
    BYTE nonce_initiator[8];
    DWORD user_flags; // XOnline's user_flags_word for the service
};

#define KEYEX_SERVER_LOGON 0x1 // the request is to the logon server

// the SPI, which ends an ESP header. a key exchange's packet has one of 0 ahead
// of its message
#define ESP_SPI_SIZE (sizeof(XnEspHeader) - sizeof(XnUdpHeader))

// the disc's device. the logon's challenge asks for one of its sectors
extern "C" const STRING xnet_cdrom_name = {sizeof(CDROM_DEVICE_TEXT) - 1,
                                           sizeof(CDROM_DEVICE_TEXT),
                                           CDROM_DEVICE_TEXT};

__forceinline BOOL XnStack::keyex_write_ticket(XnSecAssoc *assoc,
                                               XnSecMsgHeader *header,
                                               UINT ticket_space,
                                               const BYTE *digest)
{
    UINT size = ticket_space - sizeof(*header);
    XnApRequestTime time;
    if (!xo->service_ap_request_for_xnet(assoc->service_id, &time, digest,
                                         XC_SERVICE_DIGEST_SIZE,
                                         (BYTE *)(header + 1), &size)) {
        return FALSE;
    }
    assoc->server_info.ap_request_times[assoc->server_info.ap_request_count %
                                        AP_REQUEST_TIMES] = time;
    assoc->server_info.ap_request_count++;
    header->type = KEYEX_OPT_TICKET;
    header->length = (WORD)(size + sizeof(*header));
    return TRUE;
}

void XnStack::ip_xmit(XnPacket *packet, XnRoute **route)
{
    XnIpHeader *ip = (XnIpHeader *)packet->data;
    XnIpAddr next = ip->dst;
    UINT header_size =
        (ip->version_length & IP_HEADER_LENGTH_MASK) * IP_HEADER_LENGTH_UNIT;
    UINT size = packet->size;
    ip->checksum = 0;
    ip->length = HTONS((WORD)size);
    ip->checksum = (WORD)~xnet_checksum(0, ip, header_size);
    size -= header_size;
    XnPseudoHeader pseudo;
    if (packet->is_udp() || packet->is_esp()) {
        XnUdpHeader *udp = (XnUdpHeader *)((BYTE *)ip + header_size);
        pseudo.src = ip->src;
        pseudo.dst = next;
        pseudo.zero = 0;
        pseudo.protocol = IPPROTO_UDP;
        pseudo.length = HTONS((WORD)size);
        udp->length = pseudo.length;
        udp->checksum = 0;
        DWORD checksum = ~xnet_checksum(
            xnet_checksum(0, &pseudo, sizeof(pseudo)), udp, size);
        // @bug arithmetic: a checksum of 0 is to go as 0xffff, since 0 stands
        // for none. the inverted DWORD's high half is all ones, so the test
        // never holds, and the 0 goes out
        udp->checksum = (WORD)(checksum - (checksum == 0));
    } else if (packet->is_tcp()) {
        XnTcpHeader *tcp = (XnTcpHeader *)((BYTE *)ip + header_size);
        pseudo.src = ip->src;
        pseudo.dst = next;
        pseudo.zero = 0;
        pseudo.protocol = IPPROTO_TCP;
        pseudo.length = HTONS((WORD)size);
        tcp->tail.urgent = 0;
        tcp->tail.checksum = 0;
        tcp->tail.checksum = (WORD)~xnet_checksum(
            xnet_checksum(0, &pseudo, sizeof(pseudo)), tcp, size);
    }
    DWORD packet_flags = packet->flags;
    if (packet_flags & PKTF_DROP) {
        packet->flags = packet_flags & ~PKTF_DROP;
        enet_xmit(packet, 0);
        return;
    }
    if (!(packet_flags & PKTF_FRAME) && next != addr && !next.is_loopback() &&
        next != IPADDR_BROADCAST && !next.is_multicast()) {
        if (addressing_state == ADDRESSING_PPP_UP) {
            packet->flags = packet_flags | PKTF_PPPOE;
            XnEnetHeader *enet = (XnEnetHeader *)packet->enet_header();
            XnPppoeSessionHeader *pppoe = (XnPppoeSessionHeader *)(enet + 1);
            memcpy(enet->dst, pppoe_ac, sizeof(enet->dst));
            memcpy(enet->src, enet_addr, sizeof(enet->src));
            enet->type = pppoe_type;
            pppoe->ver_type = PPPOE_VER_TYPE;
            pppoe->code = PPPOE_CODE_SESSION;
            pppoe->session = pppoe_session;
            pppoe->length =
                HTONS((WORD)(packet->size + sizeof(pppoe->protocol)));
            pppoe->protocol = PPP_PROTO_IP;
        } else {
            XnRoute *held = route ? *route : 0;
            if (held == 0 || (held->flags & ROUTE_DELETED)) {
                if (held) {
                    route_release(held);
                }
                held = route_lookup(next);
                if (route) {
                    *route = held;
                }
                if (held == 0) {
                    enet_xmit(packet, 0);
                    return;
                }
            }
            if (!(held->flags & ROUTE_LOCAL)) {
                next = held->next_hop;
            }
            if (route == 0) {
                route_release(held);
            }
        }
    }
    enet_xmit(packet, next);
}

void XnStack::route_flush(void)
{
    LIST_ENTRY *entry = routes.Flink;
    if (entry == 0) {
        return;
    }
    while (entry != &routes) {
        LIST_ENTRY *next_entry = entry->Flink;
        route_delete(CONTAINING_RECORD(entry, XnRoute, link));
        entry = next_entry;
    }
}

#define RATE_FRAME_OVERHEAD 26 // a frame's bytes beyond its IP datagram

void XnStack::esp_xmit(XnPacket *packet, XnSecAssoc *assoc, XnRoute **route)
{
    XnIpHeader *ip = (XnIpHeader *)packet->data;
    XnEspHeader *esp = (XnEspHeader *)packet->ip_body();
    BYTE *trailer = packet->data + packet->size - ESP_TRAILER_SIZE;
    XnEnetHeader *enet = (XnEnetHeader *)packet->enet_header();
    DWORD seq;
    const BYTE *hmac;
    const BYTE *des;
    UINT des_size;
    const BYTE *iv_base;
    if (assoc == 0) {
        packet->flags |= PKTF_FRAME;
        memcpy(enet->src, enet_addr, sizeof(enet->src));
        ENET_ADDR_SET_BROADCAST(enet->dst);
        enet->type = ENET_TYPE_IP;
        ip->src = IPADDR_SYSTEM_LINK;
        esp->udp.src_port = XNET_PORT_SECURE_DEFAULT;
        esp->udp.dst_port = XNET_PORT_SECURE_DEFAULT;
        esp->spi = 0;
        // a broadcast's sequence is random. its receivers get the low half, and
        // take the high half to be the same
        random_bytes((BYTE *)&seq, sizeof(seq));
        seq = (seq << 16) | (seq & 0xffff);
        hmac = system_link_keys.hmac;
        des = system_link_keys.des;
        des_size = sizeof(system_link_keys.des);
        iv_base = system_link_keys.iv;
    } else {
        if (assoc->flags & SEC_ASSOC_ROUTED) {
            ip->src = addr;
            esp->udp.src_port = secure_port;
            if (rate_limit > 0 && assoc != logon_assoc &&
                (packet->is_udp() || packet->is_tcp())) {
                DWORD now = KeTickCount;
                DWORD end = rate_tick;
                if ((LONG)(end - now) < 0) {
                    end = now;
                }
                end += (packet->size + RATE_FRAME_OVERHEAD) * 8 *
                           MSEC_PER_SECOND / rate_limit +
                       1;
                // rate_tick must stay less than rate_window ahead
                if ((LONG)(end - rate_window - now) < 0) {
                    rate_tick = end;
                } else {
                    packet->flags |= PKTF_DROP;
                }
            }
        } else {
            ip->src = IPADDR_SYSTEM_LINK;
            esp->udp.src_port = XNET_PORT_SECURE_DEFAULT;
            packet->flags |= PKTF_FRAME;
            memcpy(enet->dst, assoc->peer_xnaddr.abEnet, sizeof(enet->dst));
            memcpy(enet->src, enet_addr, sizeof(enet->src));
            enet->type = ENET_TYPE_IP;
        }
        assoc->xmit_tick = ticks;
        assoc->xmit_seq++;
        seq = assoc->xmit_seq;
        ip->dst = assoc->peer_addr;
        esp->udp.dst_port = assoc->peer_port;
        esp->spi = assoc->peer_spi;
        hmac = assoc->keys[SEC_KEYS_XMIT].keys.hmac;
        des = assoc->keys[SEC_KEYS_XMIT].keys.des;
        des_size = assoc->keys[SEC_KEYS_XMIT].des_size;
        iv_base = assoc->keys[SEC_KEYS_XMIT].keys.iv;
    }
    *(WORD *)trailer = (WORD)seq;
    packet->esp_seq_high = (WORD)(seq >> 16);
    UINT data_size;
    UINT pad_size;
    UINT overlap;
    UINT carried;
    UINT vdp_size;
    packet->esp_layout(&data_size, &pad_size, &overlap, &carried, &vdp_size,
                       (BYTE *)&esp->spi, trailer - 1);
    ip->protocol = IPPROTO_UDP;
    BYTE *data = (BYTE *)(esp + 1);
    // the padding is zeroed up to the carried bytes that end it
    if (pad_size > overlap) {
        memset(data - pad_size + data_size, 0, pad_size - overlap);
    }
    if (data_size > 0) {
        BYTE iv[ESP_BLOCK_SIZE];
        esp_iv((const DWORD *)iv_base, seq, (DWORD *)iv);
        des_crypt(XC_SERVICE_ENCRYPT, des, des_size, iv, data, data_size);
    }
    *(WORD *)(trailer + ESP_TRAILER_DIGEST) = (WORD)(seq >> 16);
    *(DWORD *)(trailer + ESP_TRAILER_SPI) = esp->spi;
    *(DWORD *)(trailer + ESP_TRAILER_ZEROS) = 0;
    xnet_hmac_digest(hmac, SEC_HMAC_KEY_SIZE, data + data_size,
                     ESP_DIGEST_COVERED(carried - overlap + vdp_size), data,
                     data_size, trailer + ESP_TRAILER_DIGEST, ESP_DIGEST_SIZE);
    ip_xmit(packet, route);
}

void XnStack::keyex_send_ticket(XnSecAssoc *assoc)
{
    XoGatewayKeyExchange *info =
        xo ? xo->service_key_exchange_for_xnet(assoc->service_id) : 0;
    if (info == 0) {
        return;
    }
    UINT ticket_space = info->ap_request_size_max + sizeof(XnSecMsgHeader);
    DWORD user_flags = info->user_flags_word;
    UINT size = ticket_space + sizeof(XnKeyExTicketRequest);
    UINT pad = size + sizeof(XnSecMsgHeader) < KEYEX_SERVER_MSG_SIZE
                   ? KEYEX_SERVER_MSG_SIZE - size
                   : 0;
    XnPacket *packet = packet_alloc('qTEN', PKTF_POOL_ALLOC | PKTF_TYPE_UDP,
                                    pad + size + ESP_SPI_SIZE, 0, 0, 0);
    if (packet == 0) {
        return;
    }
    XnIpHeader *ip = (XnIpHeader *)packet->data;
    XnKeyExTicketRequest *msg =
        (XnKeyExTicketRequest *)((BYTE *)(ip + 1) + sizeof(XnEspHeader));
    ip_header_fill(packet, assoc->peer_addr, IPPROTO_UDP);
    XnEspHeader *esp = (XnEspHeader *)(ip + 1);
    ip->src = addr;
    esp->udp.src_port = secure_port;
    esp->udp.dst_port = XNET_PORT_SECURE_DEFAULT;
    esp->spi = 0;
    msg->header.type = KEYEX_TICKET_REQUEST;
    msg->header.length = sizeof(XnKeyExTicketRequest);
    msg->unk_4 = 0;
    msg->unk_6 = 0;
    msg->xnkid = *assoc->server_info.xnkid;
    msg->spi = assoc->spi;
    // @hack spelling: user_flags is assigned early rather than in field order
    msg->user_flags = user_flags;
    memcpy(msg->nonce_initiator, assoc->nonces[SEC_NONCE_INITIATOR],
           sizeof(msg->nonce_initiator));
    BYTE digest[XC_SERVICE_DIGEST_SIZE];
    BYTE *end = (BYTE *)(msg + 1);
    XcHMAC(info->session_key, sizeof(info->session_key), (BYTE *)msg,
           end - (BYTE *)msg, 0, 0, digest);
    XnSecMsgHeader *ticket_opt = (XnSecMsgHeader *)end;
    if (!keyex_write_ticket(assoc, ticket_opt, ticket_space, digest)) {
        // @bug memory: the packet leaks, unsent. each resend leaks another
        return;
    }
    // the space the ticket leaves unused goes to the padding, or where there is
    // none comes off the packet
    if (pad > 0) {
        ticket_space -= ticket_opt->length;
        end += ticket_opt->length;
        pad += ticket_space;
        XnSecMsgHeader *padding = (XnSecMsgHeader *)end;
        padding->length = (WORD)pad;
        padding->type = KEYEX_OPT_PADDING;
        random_bytes((BYTE *)(padding + 1), pad - sizeof(*padding));
    } else {
        packet->size += ticket_opt->length - ticket_space;
    }
    ip_xmit(packet, 0);
}

void XnStack::keyex_send_server(XnSecAssoc *assoc)
{
    XoGatewayKeyExchange *info =
        xo ? xo->service_key_exchange_for_xnet(assoc->service_id) : 0;
    if (info == 0) {
        return;
    }
    const BYTE *key = info->session_key;
    const BYTE *gx = info->public_key_bytes;
    UINT ticket_space = info->ap_request_size_max + sizeof(XnSecMsgHeader);
    DWORD user_flags = info->user_flags_word;
    UINT size = ticket_space + sizeof(XnKeyExServerRequest) +
                sizeof(XnSecMsgHeader) + sizeof(info->public_key_bytes);
    UINT pad = size + sizeof(XnSecMsgHeader) < KEYEX_SERVER_MSG_SIZE
                   ? KEYEX_SERVER_MSG_SIZE - size
                   : 0;
    XnPacket *packet = packet_alloc('qTEN', PKTF_POOL_ALLOC | PKTF_TYPE_UDP,
                                    pad + size + ESP_SPI_SIZE, 0, 0, 0);
    if (packet == 0) {
        return;
    }
    XnIpHeader *ip = (XnIpHeader *)packet->data;
    XnKeyExServerRequest *msg =
        (XnKeyExServerRequest *)((BYTE *)(ip + 1) + sizeof(XnEspHeader));
    ip_header_fill(packet, assoc->peer_addr, IPPROTO_UDP);
    XnEspHeader *esp = (XnEspHeader *)(ip + 1);
    ip->src = addr;
    esp->udp.src_port = secure_port;
    esp->udp.dst_port = XNET_PORT_SECURE_DEFAULT;
    esp->spi = 0;
    msg->header.type = KEYEX_SERVER_REQUEST;
    msg->header.length = sizeof(XnKeyExServerRequest);
    msg->unk_4 = 0;
    msg->flags = 0;
    if (logon_assoc == assoc) {
        msg->flags = KEYEX_SERVER_LOGON;
    }
    msg->spi = assoc->spi;
    // @hack spelling: msg->user_flags follows spi here, ahead of its turn in
    // field order
    msg->user_flags = user_flags;
    memcpy(msg->nonce_initiator, assoc->nonces[SEC_NONCE_INITIATOR],
           sizeof(msg->nonce_initiator));
    XnSecMsgHeader *dh_opt = (XnSecMsgHeader *)(msg + 1);
    dh_opt->type = KEYEX_OPT_DH_VALUE;
    dh_opt->length = sizeof(XnSecMsgHeader) + sizeof(info->public_key_bytes);
    memcpy(dh_opt + 1, gx, sizeof(info->public_key_bytes));
    BYTE digest[XC_SERVICE_DIGEST_SIZE];
    BYTE *end = (BYTE *)msg + sizeof(XnKeyExServerRequest) +
                sizeof(XnSecMsgHeader) + sizeof(info->public_key_bytes);
    XcHMAC(key, sizeof(info->session_key), (BYTE *)msg, end - (BYTE *)msg, 0, 0,
           digest);
    XnSecMsgHeader *ticket_opt = (XnSecMsgHeader *)end;
    if (!keyex_write_ticket(assoc, ticket_opt, ticket_space, digest)) {
        // @bug memory: the packet leaks, unsent. each resend leaks another
        return;
    }
    // the space the ticket leaves unused goes to the padding, or where there is
    // none comes off the packet
    if (pad > 0) {
        ticket_space -= ticket_opt->length;
        end += ticket_opt->length;
        pad += ticket_space;
        XnSecMsgHeader *padding = (XnSecMsgHeader *)end;
        padding->length = (WORD)pad;
        padding->type = KEYEX_OPT_PADDING;
        random_bytes((BYTE *)(padding + 1), pad - sizeof(*padding));
    } else {
        packet->size += ticket_opt->length - ticket_space;
    }
    ip_xmit(packet, 0);
}

void XnStack::sec_send_control(XnSecAssoc *assoc, WORD type, const void *data1,
                               UINT size1, const void *data2, UINT size2)
{
    XnPacket *packet =
        packet_alloc('vTEN', PKTF_POOL_ALLOC | PKTF_TYPE_ESP,
                     size1 + size2 + sizeof(XnSecMsgHeader), 0, 0, 0);
    if (packet == 0) {
        return;
    }
    ip_header_fill(packet, assoc->spi, 0);
    XnSecMsgHeader *msg = (XnSecMsgHeader *)packet->transport_body();
    msg->type = type;
    msg->length = (WORD)(size2 + size1 + sizeof(XnSecMsgHeader));
    if (size1 > 0) {
        memcpy(msg + 1, data1, size1);
    }
    if (size2 > 0) {
        memcpy((BYTE *)(msg + 1) + size1, data2, size2);
    }
    esp_xmit(packet, assoc, 0);
}

void XnStack::sec_send_delete(XnSecAssoc *assoc, DWORD reason)
{
    sec_send_control(assoc, SEC_MSG_DELETE, &reason, sizeof(reason), 0, 0);
}

// the most bytes a pulse carries of one user: the USER_CHANGED_ flags, the
// xuid, the state, the session, the data's size and the data
#define PULSE_USER_SIZE_MAX (1 + 8 + 4 + 8 + 1 + 32)

void XnStack::sec_send_pulse(XnSecAssoc *assoc)
{
    struct {
        XnSecMsgHeader header;
        DWORD seq_ack;
        BYTE users[XN_USERS * PULSE_USER_SIZE_MAX];
    } msg;
    DWORD seq = assoc->xmit_seq;
    BYTE *at = msg.users;
    if (assoc == logon_assoc) {
        msg.seq_ack = attrs_seq_to_ack;
        // @hack type: user_changes is read as one DWORD to test all users'
        // flags at once. testing each user's flags needs no cast
        if (*(DWORD *)user_changes != 0) {
            XnUser *user;
            BYTE *change_flags;
            for (user = users, change_flags = user_changes;
                 user < &users[XN_USERS]; user++, change_flags++) {
                BYTE changes = *change_flags;
                if (changes == 0) {
                    continue;
                }
                *at++ = changes;
                *(ULONGLONG *)at = user->xuid;
                at += sizeof(ULONGLONG);
                if (changes & USER_CHANGED_STATE) {
                    *(DWORD *)at = user->state;
                    at += sizeof(DWORD);
                }
                if (changes & USER_CHANGED_SESSION) {
                    memcpy(at, user->session, sizeof(user->session));
                    at += sizeof(user->session);
                }
                if (changes & USER_CHANGED_DATA) {
                    *at++ = (BYTE)user->data_size;
                    if (user->data_size > 0) {
                        memcpy(at, user->data, user->data_size);
                        at += user->data_size;
                    }
                }
            }
        }
    } else {
        msg.seq_ack = 0;
    }
    sec_send_control(assoc, SEC_MSG_PULSE, &msg.seq_ack,
                     at - (BYTE *)&msg - sizeof(msg.header), 0, 0);
    // the pulse went only if xmit_seq has moved on
    if (assoc->xmit_seq > seq) {
        assoc->pulse_tick = ticks;
        if (assoc == logon_assoc) {
            attrs_seq_to_ack = 0;
            // @hack type: one DWORD read of user_changes covers every user
            // flag, though each user could have a separate test
            if (*(DWORD *)user_changes != 0) {
                users_sent_seq = assoc->xmit_seq;
            }
        }
    }
}

#define AP_REQUEST_SIZE_MAX 0x514 // in a SEC_MSG_USERS

void XnStack::sec_send_users(XnSecAssoc *assoc)
{
    assoc->state = SEC_STATE_USERS_SENT;
    assoc->retries =
        assoc->server ? params.keyex_retries_server : params.keyex_retries;
    // @hack spelling: deadline starts as ticks and then gains the interval. the
    // timer_set argument can hold the whole sum
    DWORD deadline = ticks;
    deadline += (assoc->server ? params.keyex_interval_server_seconds
                               : params.keyex_interval_seconds) *
                TICKS_PER_SECOND;
    timer_set(&assoc->timer, deadline);
    XoGatewayKeyExchange *info =
        xo->service_key_exchange_for_xnet(assoc->service_id);
    if (info == 0) {
        return;
    }
    struct {
        XnSecMsgHeader header;
        DWORD user_flags;
        XnApRequestTime time;
    } msg;
    msg.user_flags = info->user_flags_word;
    // the AP request signs no message
    BYTE digest[XC_SERVICE_DIGEST_SIZE];
    memset(digest, 0, sizeof(digest));
    BYTE request[AP_REQUEST_SIZE_MAX];
    UINT size = sizeof(request);
    if (!xo->service_ap_request_for_xnet(assoc->service_id, &msg.time, digest,
                                         sizeof(digest), request, &size)) {
        return;
    }
    assoc->server_info.ap_request_times[assoc->server_info.ap_request_count %
                                        AP_REQUEST_TIMES] = msg.time;
    assoc->server_info.ap_request_count++;
    sec_send_control(assoc, SEC_MSG_USERS, &msg.user_flags,
                     sizeof(msg) - sizeof(msg.header), request, size);
}

void XnStack::sec_send_nat_probe(XnSecAssoc *assoc)
{
    sec_send_control(assoc, SEC_MSG_NAT_PROBE, 0, 0, 0, 0);
}

void XnStack::sec_assoc_reset(XnSecAssoc *assoc, DWORD reason)
{
    if (assoc->state == SEC_STATE_FREE || assoc->state == SEC_STATE_RESET) {
        return;
    }
    if (assoc->state >= SEC_STATE_READY &&
        !(assoc->flags & SEC_ASSOC_DELETE_SENT)) {
        assoc->flags |= SEC_ASSOC_DELETE_SENT;
        sec_send_delete(assoc, reason);
    }
    tcp_reset_from(XnIpAddr(assoc->spi));
    BOOL users_sent = assoc->state == SEC_STATE_USERS_SENT;
    assoc->state = SEC_STATE_RESET;
    assoc->flags &= SEC_ASSOC_LAN | SEC_ASSOC_ONLINE_PEER | SEC_ASSOC_SERVER |
                    SEC_ASSOC_TITLE_SERVER;
    assoc->retries = 0;
    assoc->xmit_seq = 0;
    assoc->recv_seq = 0;
    assoc->recv_window = 0;
    memset(assoc->nonces[SEC_NONCE_INITIATOR], 0,
           sizeof(assoc->nonces[SEC_NONCE_INITIATOR]));
    memset(assoc->nonces[SEC_NONCE_RESPONDER], 0,
           sizeof(assoc->nonces[SEC_NONCE_RESPONDER]));
    timer_set(&assoc->timer, TIMER_INFINITE);
    assoc->waiting.complete(this);
    if (users_sent) {
        logon_users_finish();
    }
    if (assoc->flags & SEC_ASSOC_ONLINE_PEER) {
        assoc->peer_addr = 0;
        assoc->peer_port = 0;
    }
    if (assoc->flags & SEC_ASSOC_SERVER) {
        assoc->server_info.ap_request_count = 0;
        if (assoc->server_info.qos_refs > 0) {
            qos_sec_assoc_changed(assoc);
        }
    }
    if (logon_assoc == assoc) {
        logon_state = LOGON_FAILED;
        KeSetEvent(logon_event, EVENT_INCREMENT, FALSE);
    }
}

void XnStack::sec_assoc_free(XnSecAssoc *assoc, DWORD reason)
{
    if (assoc->state != SEC_STATE_FREE) {
        sec_assoc_reset(assoc, reason);
        memset(assoc, 0, sizeof(XnSecAssoc));
    }
}

void XnStack::sec_send_delete_all(BOOL free_online)
{
    XnSecAssoc *assoc = sec_assocs;
    for (UINT left = params.startup.cfgSecRegMax; left > 0; assoc++, left--) {
        if (assoc->state == SEC_STATE_FREE) {
            continue;
        }
        if (free_online &&
            !(assoc->flags & (SEC_ASSOC_ONLINE_PEER | SEC_ASSOC_SERVER))) {
            continue;
        }
        if (assoc->state >= SEC_STATE_READY &&
            !(assoc->flags & SEC_ASSOC_DELETE_SENT)) {
            assoc->flags |= SEC_ASSOC_DELETE_SENT;
            sec_send_delete(assoc, SEC_DELETE_NO_REASON);
        }
        if (free_online) {
            sec_assoc_free(assoc, SEC_DELETE_NO_REASON);
        }
    }
}

void XnStack::sec_assoc_sweep(void)
{
    UINT count = params.startup.cfgSecRegMax;
    sweep_count += count;
    if (sweep_count < sweep_each) {
        return;
    }
    DWORD now = ticks;
    UINT visits = sweep_count / sweep_each;
    sweep_count -= visits * sweep_each;
    XnSecAssoc *assoc = sweep_next;
    if (assoc == 0) {
        assoc = sec_assocs;
    }
    XnSecAssoc *end = sec_assocs + count;
    for (; visits > 0; assoc++, visits--) {
        if (assoc == end) {
            assoc = sec_assocs;
        }
        // @hack redundant: the SEC_STATE_FREE test, which the second covers
        if (assoc->state == SEC_STATE_FREE || assoc->state < SEC_STATE_READY) {
            continue;
        }
        if (assoc->recv_tick <= now - assoc->timeout_ticks) {
            sec_assoc_reset(assoc, SEC_DELETE_NO_REASON);
            continue;
        }
        DWORD interval_ago = now - assoc->pulse_interval_ticks;
        if (assoc->pulse_tick > interval_ago) {
            continue;
        }
        if (assoc->flags & SEC_ASSOC_SERVER) {
            // @hack type: this condition reads all user flags as a DWORD. a
            // separate test per user needs no cast
            if (assoc->xmit_tick > interval_ago &&
                (assoc != logon_assoc ||
                 (attrs_seq_to_ack == 0 && *(DWORD *)user_changes == 0))) {
                continue;
            }
            sec_send_pulse(assoc);
        } else if (assoc->xmit_tick <= interval_ago) {
            sec_send_control(assoc, SEC_MSG_HELLO, 0, 0, 0, 0);
            assoc->pulse_tick = now;
        }
    }
    sweep_next = assoc;
}

DWORD XnStack::logon_poll(BYTE *online, BOOL *settings_changed,
                          DWORD *drop_reason)
{
    XnLogonChallenge *challenge = logon_challenge;
    if (logon_state == LOGON_CHALLENGED) {
        if (challenge->header.length > offsetof(XnLogonChallenge, code)) {
            // the signature covers the code's size, then the code
            DWORD code_size =
                challenge->header.length - offsetof(XnLogonChallenge, code);
            BYTE digest[XC_SERVICE_DIGEST_SIZE];
            xnet_sha_digest((BYTE *)&code_size, sizeof(code_size),
                            challenge->code, code_size, 0, 0, digest,
                            sizeof(digest));
            if (XcVerifyPKCS1Signature(challenge->signature, XePublicKeyData,
                                       digest)) {
                memset(challenge->signature, 0, sizeof(challenge->signature));
                xnet_call_code(challenge->code, &XboxKrnlVersion);
                // the code may have raised the processor's level
                KfLowerIrql(PASSIVE_LEVEL);
                memcpy(challenge->answer.code_output, challenge->signature,
                       sizeof(challenge->answer.code_output));
            } else {
                challenge->answer.code_output[0] = LOGON_ANSWER_BAD_SIGNATURE;
            }
        }
        logon_state = LOGON_READING;
        challenge->io_status.Status = STATUS_SUCCESS;
        memset(challenge->code, 0, sizeof(challenge->code));
        if (challenge->sector != 0) {
            DEVICE_OBJECT *device;
            NTSTATUS status = ObReferenceObjectByName(
                (STRING *)&xnet_cdrom_name, OBJ_CASE_INSENSITIVE, 0, 0,
                (void **)&device);
            if (NT_SUCCESS(status)) {
                challenge->device = device;
                LARGE_INTEGER offset;
                offset.QuadPart =
                    (ULONGLONG)challenge->sector * CDROM_SECTOR_SIZE;
                IRP *irp = IoBuildSynchronousFsdRequest(
                    IRP_MJ_READ, device, challenge->code,
                    sizeof(challenge->code), &offset, logon_event,
                    &challenge->io_status);
                challenge->io_status.Status = STATUS_PENDING;
                if (irp == 0) {
                    status = STATUS_INSUFFICIENT_RESOURCES;
                } else {
                    status = IofCallDriver(device, irp);
                }
            }
            if (status != STATUS_PENDING) {
                challenge->io_status.Status = status;
            }
        }
    }
    if (logon_state == LOGON_READING &&
        challenge->io_status.Status != STATUS_PENDING) {
        if (NT_SUCCESS(challenge->io_status.Status)) {
            if (challenge->hash_offset < sizeof(challenge->code)) {
                xnet_sha_digest(
                    challenge->code + challenge->hash_offset,
                    sizeof(challenge->code) - challenge->hash_offset, 0, 0, 0,
                    0, challenge->answer.hash, sizeof(challenge->answer.hash));
            }
            if (challenge->data_offset <=
                sizeof(challenge->code) -
                    sizeof(challenge->answer.sector_data)) {
                memcpy(challenge->answer.sector_data,
                       challenge->code + challenge->data_offset,
                       sizeof(challenge->answer.sector_data));
            }
        } else {
            challenge->answer.error = LOGON_ANSWER_READ_FAILED;
            challenge->answer.status = challenge->io_status.Status;
        }
        if (challenge->device) {
            ObfDereferenceObject(challenge->device);
            challenge->device = 0;
        }
        XnDpcScope dpc;
        logon_state = LOGON_ANSWERED;
        logon_assoc->retries = (logon_assoc->flags & SEC_ASSOC_SERVER)
                                   ? params.keyex_retries_server
                                   : params.keyex_retries;
        // @hack spelling: deadline is built in two statements, ticks first,
        // then the interval. a single sum inside timer_set gives the same value
        DWORD deadline = ticks;
        deadline += ((logon_assoc->flags & SEC_ASSOC_SERVER)
                         ? params.keyex_interval_server_seconds
                         : params.keyex_interval_seconds) *
                    TICKS_PER_SECOND;
        timer_set(&logon_assoc->timer, deadline);
        sec_send_control(logon_assoc, SEC_MSG_CHALLENGE_ANSWER,
                         &challenge->answer, sizeof(challenge->answer), 0, 0);
    }
    XnDpcScope dpc;
    if (online) {
        if (logon_assoc && logon_state >= LOGON_DONE) {
            memcpy(online, logon_assoc->server_info.online_id,
                   sizeof(logon_assoc->server_info.online_id));
        } else {
            memset(online, 0, sizeof(logon_assoc->server_info.online_id));
        }
    }
    if (settings_changed) {
        *settings_changed = (addressing_flags & ADDRESSING_UNSAVED) != 0;
    }
    if (drop_reason) {
        *drop_reason = logon_drop_reason;
    }
    return logon_state;
}

// logon_end waits this long at most for the challenge's read, in waits on
// logon_event of LOGON_END_WAIT_TIME
#define LOGON_END_READ_SECONDS 5
#define LOGON_END_WAIT_TIME (-100000) // 10 ms from now, in units of 100 ns

void XnStack::logon_end(void)
{
    if (logon_state == LOGON_READING) {
        DWORD end = ticks + LOGON_END_READ_SECONDS * TICKS_PER_SECOND;
        while (logon_challenge->io_status.Status == STATUS_PENDING &&
               ticks <= end) {
            LARGE_INTEGER wait;
            wait.QuadPart = LOGON_END_WAIT_TIME;
            KeWaitForSingleObject(logon_event, UserRequest, UserMode, FALSE,
                                  &wait);
        }
        // @bug memory: a read that outlasts the wait is not cancelled. it still
        // writes its sector and status into logon_challenge, over the next
        // logon's, or into freed memory once the stack is gone
        if (logon_challenge->device) {
            ObfDereferenceObject(logon_challenge->device);
            logon_challenge->device = 0;
        }
    }
    XnDpcScope dpc;
    logon_state = LOGON_NONE;
    logon_assoc = 0;
    if (nat_probe_state == NAT_PROBE_PENDING) {
        nat_probe_state = NAT_PROBE_NONE;
    }
    nat_probe_assoc = 0;
    if (logon_event) {
        ObfDereferenceObject(logon_event);
        logon_event = 0;
    }
    for (int user = 0; user < XN_USERS; user++) {
        for (int slot = 0; slot < USER_EVENTS; slot++) {
            if (users[user].events[slot]) {
                ObfDereferenceObject(users[user].events[slot]);
            }
        }
    }
    memset(users, 0, sizeof(users));
    *(DWORD *)user_changes = 0;
    users_sent_seq = 0;
    attrs_seq_to_ack = 0;
    logon_drop_reason = 0;
    if (logon_challenge) {
        memset(logon_challenge, 0, sizeof(XnLogonChallenge));
    }
    sec_send_delete_all(TRUE);
}

void XnStack::ip_stop(void)
{
    if ((flags & STACK_IP_INIT) && !(flags & STACK_IP_STOPPED)) {
        sec_send_delete_all(FALSE);
        pppoe_terminate(0, 0, 0);
        enet_xmit_pump();
        nic_flush();
        addressing_reset();
        flags_set(STACK_IP_STOPPED);
    }
    enet_stop();
}

void XnStack::keyex_send_peer(XnSecAssoc *assoc, BOOL no_relay)
{
    if (assoc->online_peer && logon_state < LOGON_DONE) {
        return;
    }
    UINT size = sizeof(XnKeyExPeerMsg) + sizeof(XnSecMsgHeader) +
                XC_SERVICE_DIGEST_SIZE;
    if (!assoc->online_peer) {
        size += sizeof(XnSecMsgHeader) + sizeof(assoc->key_reg->dh_public);
    }
    XnPacket *packet = packet_alloc('qTEN', PKTF_POOL_ALLOC | PKTF_TYPE_UDP,
                                    size + ESP_SPI_SIZE, 0, 0, 0);
    if (packet == 0) {
        return;
    }
    XnIpHeader *ip = (XnIpHeader *)packet->data;
    ip_header_fill(packet, 0, IPPROTO_UDP);
    XnEspHeader *esp = (XnEspHeader *)(ip + 1);
    if (assoc->flags & SEC_ASSOC_ONLINE_PEER) {
        ip->src = addr;
        esp->udp.src_port = secure_port;
        if (assoc->peer_addr != 0) {
            ip->dst = assoc->peer_addr;
            esp->udp.dst_port = assoc->peer_port;
        } else if (assoc->peer_xnaddr.inaOnline.s_addr ==
                   logon_assoc->server_info.online_addr.s_addr) {
            // the peer has this console's online address, so both are behind
            // one gateway. it is reached at its own address
            ip->dst = assoc->peer_xnaddr.ina.s_addr;
            esp->udp.dst_port = XNET_PORT_SECURE_DEFAULT;
        } else {
            ip->dst = assoc->peer_xnaddr.inaOnline.s_addr;
            esp->udp.dst_port = assoc->peer_xnaddr.wPortOnline;
        }
        if (assoc->state == SEC_STATE_SENT &&
            assoc->retries < params.keyex_retries &&
            assoc->peer_xnaddr.inaOnline.s_addr !=
                logon_assoc->server_info.online_addr.s_addr &&
            !no_relay) {
            // @hack spelling: reserved is assigned first, spi before nonce and
            // flags last, rather than in field order
            XnKeyExRelayMsg relay;
            relay.reserved = 0;
            relay.header.type = KEYEX_RELAY_REQUEST;
            relay.header.length = sizeof(XnKeyExRelayMsg);
            relay.xnkid = assoc->key_reg->xnkid;
            relay.spi = assoc->spi;
            memcpy(relay.nonce, assoc->nonces[SEC_NONCE_INITIATOR],
                   sizeof(relay.nonce));
            relay.online_addr = logon_assoc->server_info.online_addr.s_addr;
            // @hack spelling: the conditional picks the address of nat_port or
            // online_port, and * reads it. a conditional of the two port values
            // needs neither & nor *
            relay.online_port =
                *(nat_port != 0 && (addressing_flags & ADDRESSING_NAT_PORT_SET)
                      ? &nat_port
                      : &logon_assoc->server_info.online_port);
            relay.flags = KEYEX_RELAY_PEER;
            xnet_hmac_digest(assoc->key_reg->hmac, sizeof(assoc->key_reg->hmac),
                             (BYTE *)&relay, offsetof(XnKeyExRelayMsg, hmac),
                             (BYTE *)(&relay + 1), 0, relay.hmac,
                             sizeof(relay.hmac));
            sec_send_control(logon_assoc, SEC_MSG_KEYEX,
                             assoc->peer_xnaddr.abOnline,
                             sizeof(assoc->peer_xnaddr.abOnline), &relay,
                             relay.header.length);
        }
    } else {
        packet->flags |= PKTF_FRAME;
        XnEnetHeader *enet = (XnEnetHeader *)packet->enet_header();
        memcpy(enet->dst, assoc->peer_xnaddr.abEnet, sizeof(enet->dst));
        memcpy(enet->src, enet_addr, sizeof(enet->src));
        enet->type = ENET_TYPE_IP;
        ip->src = IPADDR_SYSTEM_LINK;
        ip->dst = IPADDR_SYSTEM_LINK;
        esp->udp.src_port = XNET_PORT_SECURE_DEFAULT;
        esp->udp.dst_port = XNET_PORT_SECURE_DEFAULT;
    }
    esp->spi = 0;
    XnKeyExPeerMsg *msg = (XnKeyExPeerMsg *)(esp + 1);
    XnKeyReg *key_reg = assoc->key_reg;
    memset(msg, 0, sizeof(XnKeyExPeerMsg));
    msg->header.length = sizeof(XnKeyExPeerMsg);
    // @hack redundant: memset already zeroes unk_4, so msg->unk_4 = 0
    // repeats it
    msg->unk_4 = 0;
    msg->xnkid = key_reg->xnkid;
    msg->time = keyex_clock.QuadPart;
    keyex_clock.QuadPart++;
    if (assoc->state == SEC_STATE_SENT) {
        msg->header.type = KEYEX_PEER_REQUEST;
        msg->spi_initiator = assoc->spi;
        memcpy(msg->nonce_initiator, assoc->nonces[SEC_NONCE_INITIATOR],
               sizeof(msg->nonce_initiator));
        title_xnaddr_get(&msg->xnaddr_initiator);
        memcpy(&msg->xnaddr_responder, &assoc->peer_xnaddr, sizeof(XNADDR));
    } else {
        msg->header.type = KEYEX_PEER_REPLY;
        msg->spi_initiator = assoc->peer_spi;
        msg->spi_responder = assoc->spi;
        memcpy(msg->nonce_initiator, assoc->nonces[SEC_NONCE_INITIATOR],
               sizeof(msg->nonce_initiator));
        memcpy(msg->nonce_responder, assoc->nonces[SEC_NONCE_RESPONDER],
               sizeof(msg->nonce_responder));
        memcpy(&msg->xnaddr_initiator, &assoc->peer_xnaddr, sizeof(XNADDR));
        title_xnaddr_get(&msg->xnaddr_responder);
    }
    random_bytes(msg->iv, sizeof(msg->iv));
    des_crypt(XC_SERVICE_ENCRYPT, key_reg->des, sizeof(key_reg->des), msg->iv,
              (BYTE *)&msg->xnaddr_initiator, 2 * sizeof(XNADDR));
    // an online peer's message has no Diffie-Hellman option. dh_opt is then the
    // message itself, so that hmac_opt follows it
    //
    // @hack spelling: each option is placed by the length stored before it.
    // fixed offsets reach the same places
    XnSecMsgHeader *dh_opt =
        (XnSecMsgHeader *)((BYTE *)msg + msg->header.length);
    if (assoc->flags & SEC_ASSOC_ONLINE_PEER) {
        dh_opt = &msg->header;
    } else {
        dh_opt->type = KEYEX_OPT_DH_VALUE;
        dh_opt->length = sizeof(XnSecMsgHeader) + sizeof(key_reg->dh_public);
        memcpy(dh_opt + 1, key_reg->dh_public, sizeof(key_reg->dh_public));
    }
    XnSecMsgHeader *hmac_opt =
        (XnSecMsgHeader *)((BYTE *)dh_opt + dh_opt->length);
    hmac_opt->type = KEYEX_OPT_HMAC;
    hmac_opt->length = sizeof(XnSecMsgHeader) + XC_SERVICE_DIGEST_SIZE;
    xnet_hmac_digest(key_reg->hmac, sizeof(key_reg->hmac), (BYTE *)msg,
                     (BYTE *)hmac_opt - (BYTE *)msg, 0, 0,
                     (BYTE *)(hmac_opt + 1), XC_SERVICE_DIGEST_SIZE);
    ip_xmit(packet, 0);
}

INT XnStack::key_unregister(const XNKID *xnkid)
{
    XnDpcScope dpc;
    XnKeyReg *key_reg = key_reg_lookup(xnkid);
    if (key_reg == 0) {
        return WSAEINVAL;
    }
    qos_listener_free(key_reg->qos_listener);
    key_reg->qos_listener = 0;
    // the last key takes the place of the one that goes
    UINT left = params.startup.cfgSecRegMax;
    XnKeyReg *last = &key_regs[--key_reg_count];
    XnSecAssoc *assoc = sec_assocs;
    *key_reg = *last;
    for (; left > 0; assoc++, left--) {
        if (assoc->state == SEC_STATE_FREE) {
            continue;
        }
        if (assoc->key_reg == key_reg) {
            sec_assoc_free(assoc, SEC_DELETE_KEY_UNREGISTERED);
        } else if (assoc->key_reg == last) {
            assoc->key_reg = key_reg;
        }
    }
    return 0;
}

void XnStack::xonline_set(CXo *xo)
{
    XnDpcScope dpc;
    if (xo == 0) {
        // @bug mismatched-call: logon_end is to be called below DPC level. in
        // LOGON_READING it waits for the read, and nothing may wait at DPC
        // level. ticks stands still meanwhile, so only the read's end ends the
        // wait
        logon_end();
    }
    this->xo = xo;
}

void XnStack::ip_term(void)
{
    ip_stop();
    if (flags & STACK_IP_INIT) {
        addressing_stop();
        route_flush();
        ip_reassembly_flush();
        if (key_regs) {
            // from the last, whose place key_unregister gives to no other
            XnKeyReg *key_reg = &key_regs[key_reg_count - 1];
            for (UINT left = key_reg_count; left > 0; key_reg--, left--) {
                key_unregister(&key_reg->xnkid);
            }
            // @hack redundant: key_regs tested again
            if (key_regs) {
                ExFreePool(key_regs);
            }
        }
        if (sec_assocs) {
            XnSecAssoc *assoc = sec_assocs;
            for (UINT left = params.startup.cfgSecRegMax; left > 0;
                 assoc++, left--) {
                sec_assoc_free(assoc, SEC_DELETE_NO_REASON);
            }
            // @hack redundant: sec_assocs tested again
            if (sec_assocs) {
                ExFreePool(sec_assocs);
            }
        }
    }
    flags_set(STACK_IP_TERM);
    enet_term();
}

void XnStack::keyex_recv_relay(XnPacket *packet, XnIpAddr src,
                               XnIpPort src_port, XnKeyExRelayMsg *msg,
                               UINT size)
{
    WORD length = msg->header.length;
    if (length < sizeof(XnKeyExRelayMsg)) {
        return;
    }
    if (msg->header.type == KEYEX_RELAY_REPLY &&
        (msg->flags & KEYEX_RELAY_QOS)) {
        qos_lookup_recv_connect_reply(packet, src, src_port, (BYTE *)msg, size);
        return;
    }
    XnKeyReg *key_reg = key_reg_lookup(&msg->xnkid);
    if (key_reg == 0) {
        return;
    }
    const BYTE *hmac = key_reg->hmac;
    if (!xnet_hmac_verify(hmac, sizeof(key_reg->hmac), (BYTE *)msg,
                          offsetof(XnKeyExRelayMsg, hmac), (BYTE *)(msg + 1),
                          length - sizeof(XnKeyExRelayMsg), msg->hmac,
                          sizeof(msg->hmac))) {
        return;
    }
    if (msg->header.type == KEYEX_RELAY_REQUEST) {
        XnPacket *reply_packet =
            packet_alloc('qTEN', PKTF_POOL_ALLOC | PKTF_TYPE_UDP,
                         msg->header.length + ESP_SPI_SIZE, 0, 0, 0);
        if (reply_packet == 0) {
            return;
        }
        // @hack redundant: enet_header called for nothing
        reply_packet->enet_header();
        XnIpHeader *ip = (XnIpHeader *)reply_packet->data;
        XnKeyExRelayMsg *reply =
            (XnKeyExRelayMsg *)((BYTE *)(ip + 1) + sizeof(XnEspHeader));
        ip_header_fill(reply_packet, msg->online_addr, IPPROTO_UDP);
        ip->src = addr;
        XnEspHeader *esp = (XnEspHeader *)(ip + 1);
        esp->spi = 0;
        XnIpPort port = secure_port;
        reply_packet->set_ports(port, msg->online_port);
        memcpy(reply, msg, msg->header.length);
        reply->reserved = 0;
        reply->header.type = KEYEX_RELAY_REPLY;
        xnet_hmac_digest(hmac, sizeof(key_reg->hmac), (BYTE *)reply,
                         offsetof(XnKeyExRelayMsg, hmac), (BYTE *)(reply + 1),
                         reply->header.length - sizeof(XnKeyExRelayMsg),
                         reply->hmac, sizeof(reply->hmac));
        ip_xmit(reply_packet, 0);
    } else if (msg->header.type == KEYEX_RELAY_REPLY &&
               (msg->flags & KEYEX_RELAY_PEER)) {
        XnSecAssoc *assoc = sec_assoc_lookup(msg->spi);
        if (assoc && assoc->state == SEC_STATE_SENT &&
            (assoc->flags & SEC_ASSOC_ONLINE_PEER) &&
            memcmp(assoc->nonces[SEC_NONCE_INITIATOR], msg->nonce,
                   sizeof(msg->nonce)) == 0) {
            assoc->peer_addr = src;
            assoc->peer_port = src_port;
            keyex_send_peer(assoc, TRUE);
        }
    }
}

void XnStack::sec_assoc_connect(XnSecAssoc *assoc)
{
    if (assoc->state == SEC_STATE_NEW) {
        assoc->state = SEC_STATE_SENT;
        assoc->retries = (assoc->flags & SEC_ASSOC_SERVER)
                             ? params.keyex_retries_server
                             : params.keyex_retries;
        sec_assoc_set_times(assoc);
        random_bytes(assoc->nonces[SEC_NONCE_INITIATOR],
                     sizeof(assoc->nonces[SEC_NONCE_INITIATOR]));
        // @hack spelling: ticks goes into deadline before += adds the interval.
        // one expression in the timer_set call covers both steps
        DWORD deadline = ticks;
        deadline += ((assoc->flags & SEC_ASSOC_SERVER)
                         ? params.keyex_interval_server_seconds
                         : params.keyex_interval_seconds) *
                    TICKS_PER_SECOND;
        timer_set(&assoc->timer, deadline);
    }
    if (assoc->flags & SEC_ASSOC_SERVER) {
        keyex_send_server(assoc);
    } else if (assoc->flags & SEC_ASSOC_TICKET) {
        keyex_send_ticket(assoc);
    } else {
        keyex_send_peer(assoc, FALSE);
    }
}

void XnStack::sec_assoc_queue(XnSecAssoc *assoc, XnPacket *packet)
{
    if (assoc->state == SEC_STATE_NEW) {
        sec_assoc_connect(assoc);
    }
    assoc->waiting.insert_tail(packet);
}

void XnStack::sec_assoc_timer(XnTimer *timer)
{
    XnSecAssoc *assoc = CONTAINING_RECORD(timer, XnSecAssoc, timer);
    if (assoc->retries == 0) {
        sec_assoc_reset(assoc, SEC_DELETE_NO_REASON);
        return;
    }
    assoc->retries--;
    // @hack spelling: deadline takes ticks before adding the interval. the
    // timer_set call could hold one sum
    DWORD deadline = ticks;
    deadline += ((assoc->flags & SEC_ASSOC_SERVER)
                     ? params.keyex_interval_server_seconds
                     : params.keyex_interval_seconds) *
                TICKS_PER_SECOND;
    timer_set(&assoc->timer, deadline);
    if (assoc->state == SEC_STATE_USERS_SENT) {
        // @bug logic: sec_send_users starts retries over, so the timer never
        // runs out of them. the logon stays LOGON_USERS until the server
        // answers or falls silent
        sec_send_users(assoc);
    } else if (assoc->state == SEC_STATE_CHALLENGED) {
        sec_send_control(assoc, SEC_MSG_CHALLENGE_ANSWER,
                         &logon_challenge->answer,
                         sizeof(logon_challenge->answer), 0, 0);
    } else {
        sec_assoc_connect(assoc);
    }
}

void XnStack::logon_start(XnIpAddr server, const ULONGLONG *xuids, HANDLE event)
{
    XnDpcScope dpc;
    rate_tick = KeTickCount;
    PKEVENT kevent = EVENT_FROM_HANDLE(event);
    logon_event = kevent;
    if (kevent == 0) {
        return;
    }
    if (server != 0) {
        logon_assoc = sec_assoc_lookup(server);
        if (logon_assoc && (logon_assoc->flags & SEC_ASSOC_SERVER)) {
            if (xuids) {
                XnUser *user = users;
                XnUser *end = user + XN_USERS;
                for (; user < end; user++, xuids++) {
                    user->xuid = *xuids;
                }
            }
            logon_state = LOGON_KEYEX;
            sec_assoc_connect(logon_assoc);
            return;
        }
        logon_assoc = 0;
        logon_state = LOGON_FAILED;
        KeSetEvent(kevent, EVENT_INCREMENT, FALSE);
    } else {
        logon_state = LOGON_DONE;
        KeSetEvent(kevent, EVENT_INCREMENT, FALSE);
    }
}

BOOL XnStack::logon_users_set(const ULONGLONG *xuids)
{
    XnDpcScope dpc;
    if (xuids == 0) {
        return FALSE;
    }
    if (logon_state != LOGON_DONE) {
        return FALSE;
    }
    logon_state = LOGON_USERS;
    XnUser new_users[XN_USERS];
    BYTE new_changes[XN_USERS];
    memset(new_users, 0, sizeof(new_users));
    memset(new_changes, 0, sizeof(new_changes));
    for (UINT i = 0; i < XN_USERS; i++) {
        UINT old = 0;
        XnUser *user = users;
        // @hack type: the flags are read as bytes from users, at the offset of
        // user_changes from users. user_changes[old] reads them directly
        const BYTE *bytes = (const BYTE *)users;
        while (user < users + XN_USERS) {
            if (user->xuid != 0 && user->xuid == xuids[i]) {
                new_changes[i] = bytes[offsetof(XnStack, user_changes) -
                                       offsetof(XnStack, users) + old];
                new_users[i] = *user;
                memset(user, 0, sizeof(XnUser));
                break;
            }
            user++;
            old++;
        }
        new_users[i].xuid = xuids[i];
    }
    // @bug memory: the events of a user who doesn't stay are never let go
    memcpy(users, new_users, sizeof(users));
    memcpy(user_changes, new_changes, sizeof(new_changes));
    XnSecAssoc *assoc = sec_assocs;
    for (UINT left = params.startup.cfgSecRegMax; left > 0; assoc++, left--) {
        if ((assoc->flags & SEC_ASSOC_SERVER) && assoc->state > SEC_STATE_NEW) {
            if (assoc->state == SEC_STATE_SENT) {
                sec_assoc_reset(assoc, SEC_DELETE_NO_REASON);
                assoc->state = SEC_STATE_NEW;
                sec_assoc_connect(assoc);
            } else {
                sec_send_users(assoc);
            }
        }
    }
    logon_users_finish();
    return TRUE;
}

DWORD XnStack::nat_probe(XnIpAddr server, BOOL reset)
{
    XnDpcScope dpc;
    XnSecAssoc *assoc;
    if (nat_probe_state > NAT_PROBE_NONE) {
        if (nat_probe_state == NAT_PROBE_PENDING) {
            assoc = nat_probe_assoc;
            if (assoc->state >= SEC_STATE_READY) {
                // @hack spelling: interval is computed before ticks is copied
                // to now, though the copy could come first
                DWORD interval = ((assoc->flags & SEC_ASSOC_SERVER)
                                      ? params.keyex_interval_server_seconds
                                      : params.keyex_interval_seconds) *
                                 TICKS_PER_SECOND;
                DWORD now = ticks;
                if (now - nat_probe_tick > interval) {
                    if (nat_probe_retries == 0) {
                        nat_probe_state = NAT_PROBE_NO_ANSWER;
                        if (reset) {
                            sec_assoc_reset(assoc, SEC_DELETE_NO_REASON);
                        }
                        nat_probe_assoc = 0;
                    } else {
                        nat_probe_retries--;
                        nat_probe_tick = now;
                        sec_send_nat_probe(assoc);
                    }
                }
            } else {
                nat_probe_state = NAT_PROBE_MAPPED;
                if (reset) {
                    sec_assoc_reset(assoc, SEC_DELETE_NO_REASON);
                }
                nat_probe_assoc = 0;
            }
        } else {
            if (nat_probe_assoc && reset) {
                sec_assoc_reset(nat_probe_assoc, SEC_DELETE_NO_REASON);
            }
            nat_probe_assoc = 0;
        }
        return nat_probe_state;
    }
    XnSecAssoc *first = logon_assoc;
    if (first == 0) {
        XnSecAssoc *pending = 0;
        XnSecAssoc *unstarted = 0;
        XnSecAssoc *candidate = sec_assocs;
        for (UINT left = params.startup.cfgSecRegMax; left > 0;
             candidate++, left--) {
            // an association for the probe's own service can't be first. one
            // for another service may still be server's, where one ticket
            // serves both. nothing shows what service 0x11 is
            if (candidate->state == SEC_STATE_FREE ||
                !(candidate->flags & SEC_ASSOC_SERVER) ||
                candidate->service_id == 0x11 ||
                candidate->service_id == XO_SERVICE_NAT_PROBE) {
                continue;
            }
            if (candidate->state >= SEC_STATE_READY) {
                first = candidate;
                break;
            }
            if (pending == 0 && candidate->state >= SEC_STATE_SENT &&
                candidate->state <= SEC_STATE_CHALLENGED) {
                pending = candidate;
            } else if (unstarted == 0 && candidate->state == SEC_STATE_NEW) {
                unstarted = candidate;
            }
        }
        if (first == 0) {
            if (pending) {
                return NAT_PROBE_PENDING;
            }
            if (unstarted) {
                sec_assoc_connect(unstarted);
                return NAT_PROBE_PENDING;
            }
            return NAT_PROBE_OTHER_PORT;
        }
    }
    if (first->server_info.online_addr.s_addr == addr) {
        return NAT_PROBE_NONE;
    }
    if (nat_port != 0 && (addressing_flags & ADDRESSING_NAT_PORT_SET)) {
        nat_probe_state = NAT_PROBE_MAPPED;
        return NAT_PROBE_MAPPED;
    }
    assoc = nat_probe_assoc;
    if (assoc == 0) {
        assoc = sec_assoc_lookup(server);
        if (assoc == 0 || !(assoc->flags & SEC_ASSOC_SERVER) ||
            assoc->peer_addr == first->peer_addr) {
            return NAT_PROBE_MAPPED;
        }
    }
    if (assoc->state >= SEC_STATE_READY) {
        if (assoc->server_info.online_port != first->server_info.online_port) {
            nat_probe_state = NAT_PROBE_OTHER_PORT;
            if (nat_probe_assoc && reset) {
                sec_assoc_reset(nat_probe_assoc, SEC_DELETE_NO_REASON);
            }
            nat_probe_assoc = 0;
        } else {
            nat_probe_state = NAT_PROBE_PENDING;
            nat_probe_retries =
                ((assoc->flags & SEC_ASSOC_SERVER) ? params.keyex_retries_server
                                                   : params.keyex_retries) -
                1;
            nat_probe_tick = ticks;
            nat_probe_assoc = assoc;
            sec_send_nat_probe(assoc);
        }
        return nat_probe_state;
    }
    if (assoc->state >= SEC_STATE_SENT &&
        assoc->state <= SEC_STATE_CHALLENGED) {
        return NAT_PROBE_PENDING;
    }
    if (assoc->state == SEC_STATE_NEW) {
        sec_assoc_connect(assoc);
        nat_probe_assoc = assoc;
        return NAT_PROBE_PENDING;
    }
    if (nat_probe_assoc && reset) {
        sec_assoc_reset(nat_probe_assoc, SEC_DELETE_NO_REASON);
    }
    nat_probe_assoc = 0;
    return NAT_PROBE_MAPPED;
}

void XnStack::ip_output(XnPacket *packet, XnRoute **route)
{
    XnIpHeader *ip = (XnIpHeader *)packet->data;
    XnIpAddr dst = ip->dst;
    if (dst.is_loopback() || dst == addr) {
        ip->src = dst;
    } else if (packet->is_esp()) {
        if (dst == IPADDR_BROADCAST) {
            esp_xmit(packet, 0, 0);
            return;
        }
        XnSecAssoc *assoc = sec_assoc_lookup(dst);
        if (assoc && assoc->state != SEC_STATE_RESET) {
            if (assoc->state >= SEC_STATE_READY) {
                esp_xmit(packet, assoc, route);
                return;
            }
            if (!(assoc->flags & SEC_ASSOC_SERVER) ||
                logon_state >= LOGON_DONE) {
                sec_assoc_queue(assoc, packet);
                return;
            }
        }
        enet_xmit(packet, 0);
        return;
    } else if (packet->flags & PKTF_INSECURE) {
        ip->src = addr;
    } else {
        enet_xmit(packet, 0);
        return;
    }
    ip_xmit(packet, route);
}

void XnStack::ip_send(XnPacket *packet, XnIpAddr dst, BYTE protocol,
                      XnRoute **route)
{
    ip_header_fill(packet, dst, protocol);
    XnDpcScope dpc;
    ip_output(packet, route);
}

XnSecAssoc *XnStack::sec_assoc_alloc(void)
{
    XnSecAssoc *assoc = sec_assocs;
    UINT left;
    for (left = params.startup.cfgSecRegMax; left > 0; assoc++, left--) {
        if (assoc->state == SEC_STATE_FREE) {
            break;
        }
    }
    if (left == 0) {
        XnSecAssoc *oldest = 0;
        XnSecAssoc *candidate = sec_assocs;
        for (left = params.startup.cfgSecRegMax; left > 0;
             candidate++, left--) {
            if (candidate->state == SEC_STATE_RESET &&
                (candidate->flags & (SEC_ASSOC_LAN | SEC_ASSOC_ONLINE_PEER)) &&
                (oldest == 0 || candidate->recv_tick < oldest->recv_tick)) {
                oldest = candidate;
            }
        }
        assoc = oldest;
        if (assoc == 0) {
            return 0;
        }
        sec_assoc_free(assoc, SEC_DELETE_NO_REASON);
    }
    assoc->timer.init(&XnStack::sec_assoc_timer);
    if (++sec_assoc_seq == 0) {
        sec_assoc_seq = 1;
    }
    BYTE index = (BYTE)(assoc - sec_assocs);
    WORD seq = sec_assoc_seq;
    assoc->state = SEC_STATE_NEW;
    assoc->spi = HTONL(index | ((DWORD)seq << 8));
    sec_assoc_set_times(assoc);
    return assoc;
}
