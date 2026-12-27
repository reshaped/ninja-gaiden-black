// code for receiving datagrams, their fragments and, at a secure port, security
// packets. it also creates associations and finds them by SPI

#include <stddef.h>
#include <string.h>
#include <windef.h>
#include <winnt.h>
#include <winsockx.h>
#include <xboxkrnl.h>
#include "xnet/section.h"
#include "xapi/image.h"
#include "xboxkrnl/crypto.h"
#include "xnet/addr.h"
#include "xnet/addressing/addressing.h"
#include "xnet/base.h"
#include "xnet/ip/dh.h"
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

// IP's fragment word, in host order
#define IP_FRAGMENT_MORE 0x2000 // more fragments follow
#define IP_FRAGMENT_OFFSET_MASK 0x1fff // in units of IP_FRAGMENT_UNIT
#define IP_FRAGMENT_UNIT 8

// the first byte of a packet's SPI has the padding's length from
// ESP_NEXT_PAD_SHIFT up, and below it an ESP_NEXT_ code for what the packet
// carries. to every code but ESP_NEXT_CONTROL, the packet's PKT_PORTS_ mode is
// added
#define ESP_NEXT_MASK 0xff
#define ESP_NEXT_PAD_SHIFT 5
#define ESP_NEXT_CODE_MASK 0x1f
#define ESP_NEXT_CONTROL 0
#define ESP_NEXT_TCP 1
#define ESP_NEXT_UDP 4
#define ESP_NEXT_VDP 7 // data and voice data, with PKTF_VDP_LENGTH's byte
#define ESP_NEXT_VDP_VOICE 10 // voice data alone
#define ESP_NEXT_VDP_DATA 13 // data alone
#define ESP_NEXT_PORT_MODES (PKT_PORTS_WORD + 1)
#define ESP_NEXT_LAST (ESP_NEXT_VDP_DATA + ESP_NEXT_PORT_MODES - 1)

// the cipher a server's reply chooses
#define KEYEX_REPLY_DES 0x1
#define KEYEX_REPLY_DES3 0x2

// the record that opens KEYEX_SERVER_REPLY
struct XnKeyExServerReply {
    XnSecMsgHeader header;
    WORD unk_4; // from the server. nothing reads it
    WORD flags; // KEYEX_REPLY_DES or KEYEX_REPLY_DES3
    XnIpAddr spi_initiator;
    XnIpAddr spi_responder;
    BYTE nonce_initiator[8];
    BYTE nonce_responder[8];
    // this console as the server sees it, and the association's times. it is
    // encrypted under the new receive keys, with nonce_responder as the IV. the
    // cipher is triple DES, whatever flags chooses
    struct {
        BYTE online_id[20];
        DWORD online_addr;
        WORD online_port; // network order
        WORD timeout_seconds;
        WORD pulse_seconds;
        WORD unk_1e; // the reply is dropped unless it is 0
    } report;
};

// the record that opens KEYEX_TICKET_REPLY
struct XnKeyExTicketReply {
    XnSecMsgHeader header;
    WORD unk_4; // from the server. nothing reads it
    WORD flags; // KEYEX_REPLY_DES or KEYEX_REPLY_DES3
    XnIpAddr spi_initiator;
    XnIpAddr spi_responder;
    BYTE nonce_initiator[8];
    BYTE nonce_responder[8];
    WORD timeout_seconds;
    WORD pulse_seconds;
};

// what SEC_MSG_KEYEX carries ahead of its key exchange message
struct XnSecKeyExMsg {
    XnSecMsgHeader header;
    BYTE online_id[20];
};

// what SEC_MSG_ATTRS carries ahead of its users' records
struct XnSecAttrsMsg {
    XnSecMsgHeader header;
    DWORD seq_taken; // of the last packet the logon server took from here
};

// @hack link: sec_assoc_lookup sits here rather than after
// sec_assoc_lookup_server in route.cpp. this placement holds the code of
// esp_recv in place
XnSecAssoc *XnStack::sec_assoc_lookup(XnIpAddr spi)
{
    XnSecAssoc *found = 0;
    if (sec_assocs && spi.is_secure()) {
        UINT index = spi >> 24;
        if (index < params.startup.cfgSecRegMax) {
            found = &sec_assocs[index];
            if (found->spi != spi) {
                found = 0;
            }
        }
    }
    return found;
}

XnSecAssoc *XnStack::sec_assoc_create_peer(const XNADDR *xnaddr,
                                           const XNKID *xnkid)
{
    XnSecAssoc *assoc = sec_assoc_alloc();
    if (assoc) {
        assoc->flags = SEC_ASSOC_LAN;
        assoc->peer_xnaddr = *xnaddr;
        assoc->key_reg = CONTAINING_RECORD(xnkid, XnKeyReg, xnkid);
        assoc->keys[SEC_KEYS_RECV].des_size = XC_SERVICE_DES_KEYSIZE;
        assoc->keys[SEC_KEYS_XMIT].des_size = XC_SERVICE_DES_KEYSIZE;
        assoc->peer_addr = IPADDR_SYSTEM_LINK;
        assoc->peer_port = XNET_PORT_SECURE_DEFAULT;
        if (XNetXnKidIsOnlinePeer(xnkid)) {
            assoc->peer_addr = 0;
            assoc->peer_port = 0;
            assoc->flags = SEC_ASSOC_ONLINE_PEER;
        }
    }
    return assoc;
}

XnSecAssoc *XnStack::sec_assoc_create_server(XnIpAddr server, DWORD service_id)
{
    XnSecAssoc *assoc = sec_assoc_alloc();
    if (assoc) {
        assoc->service_id = service_id;
        assoc->flags = SEC_ASSOC_SERVER;
        assoc->keys[SEC_KEYS_RECV].des_size = XC_SERVICE_DES3_KEYSIZE;
        assoc->keys[SEC_KEYS_XMIT].des_size = XC_SERVICE_DES3_KEYSIZE;
        assoc->peer_addr = server;
        assoc->peer_port = XNET_PORT_SECURE_DEFAULT;
    }
    return assoc;
}

void XnStack::sec_assoc_send_waiting(XnSecAssoc *assoc)
{
    while (!assoc->waiting.is_empty()) {
        XnPacket *packet = assoc->waiting.remove_head();
        ip_output(packet, 0);
    }
}

void XnStack::sec_assoc_ready(XnSecAssoc *assoc, BOOL notify)
{
    assoc->state = SEC_STATE_READY;
    if (assoc->flags & SEC_ASSOC_SERVER) {
        logon_users_finish();
        if (assoc->server_info.qos_refs > 0) {
            qos_sec_assoc_changed(assoc);
        }
    }
    if (!assoc->waiting.is_empty()) {
        sec_assoc_send_waiting(assoc);
    } else if (notify) {
        sec_send_control(assoc, SEC_MSG_HELLO, 0, 0, 0, 0);
    }
}

// the bits of an XNKID's first byte that say which kind of key it names
#define XNKID_KIND_MASK 0xe0

void XnStack::keyex_recv_peer(XnPacket *packet, XnIpAddr src, XnIpPort src_port,
                              BYTE *data, UINT size)
{
    XnKeyExPeerMsg *msg = (XnKeyExPeerMsg *)data;
    if (msg->header.length < sizeof(XnKeyExPeerMsg)) {
        return;
    }
    const XNKID *xnkid = &msg->xnkid;
    BYTE key_kind = xnkid->ab[0] & XNKID_KIND_MASK;
    if (XNetXnKidIsOnlinePeer(xnkid) && logon_assoc == 0) {
        return;
    }
    XnSecAssoc *assoc = 0;
    XnKeyReg *key_reg;
    if (msg->header.type == KEYEX_PEER_REQUEST) {
        key_reg = key_reg_lookup(xnkid);
        if (key_reg == 0) {
            return;
        }
        if (!KEYEX_SPI_IS_SET(msg->spi_initiator)) {
            return;
        }
    } else {
        assoc = sec_assoc_lookup(msg->spi_initiator);
        if (assoc == 0 || src == 0 || src_port == 0 ||
            !(assoc->flags & (SEC_ASSOC_LAN | SEC_ASSOC_ONLINE_PEER))) {
            return;
        }
        if (msg->time <= assoc->peer_keyex_time) {
            return;
        }
        if (assoc->state != SEC_STATE_SENT && assoc->state != SEC_STATE_READY) {
            return;
        }
        if (memcmp(assoc->nonces[SEC_NONCE_INITIATOR], msg->nonce_initiator,
                   sizeof(msg->nonce_initiator)) != 0) {
            return;
        }
        key_reg = assoc->key_reg;
        if (memcmp(&key_reg->xnkid, xnkid, sizeof(*xnkid)) != 0) {
            return;
        }
        if ((msg->spi_responder & 0xffffff00) == 0 ||
            (msg->spi_responder & 0xff) != 0) {
            return;
        }
    }
    const XnSecMsgHeader *dh_opt = 0;
    if (key_kind != XNET_XNKID_ONLINE_PEER) {
        dh_opt = xnet_options_find(data, size, KEYEX_OPT_DH_VALUE);
        if (dh_opt == 0 ||
            dh_opt->length != sizeof(XnSecMsgHeader) + DH_VALUE_SIZE) {
            return;
        }
        if (xnet_dh_value_is_bad((const BYTE *)(dh_opt + 1))) {
            return;
        }
    }
    // the HMAC's option must end the message
    const XnSecMsgHeader *hmac_opt =
        xnet_options_find(data, size, KEYEX_OPT_HMAC);
    if (hmac_opt == 0 ||
        hmac_opt->length != sizeof(XnSecMsgHeader) + XC_SERVICE_DIGEST_SIZE ||
        (const BYTE *)hmac_opt + hmac_opt->length - data != size) {
        return;
    }
    if (!xnet_hmac_verify(key_reg->hmac, sizeof(key_reg->hmac), data,
                          (const BYTE *)hmac_opt - data, 0, 0,
                          (const BYTE *)(hmac_opt + 1),
                          XC_SERVICE_DIGEST_SIZE)) {
        return;
    }
    des_crypt(XC_SERVICE_DECRYPT, key_reg->des, sizeof(key_reg->des), msg->iv,
              (BYTE *)&msg->xnaddr_initiator, 2 * sizeof(XNADDR));
    // the message must be for this console's XNADDR. under a system link key,
    // its Ethernet address will do
    XNADDR own;
    title_xnaddr_get(&own);
    const XNADDR *to = msg->header.type == KEYEX_PEER_REQUEST
                           ? &msg->xnaddr_responder
                           : &msg->xnaddr_initiator;
    if (memcmp(&own, to, sizeof(own)) != 0) {
        if (!XNetXnKidIsSystemLink(xnkid) ||
            memcmp(own.abEnet, to->abEnet, sizeof(own.abEnet)) != 0) {
            return;
        }
    }
    const XNADDR *from = msg->header.type == KEYEX_PEER_REQUEST
                             ? &msg->xnaddr_initiator
                             : &msg->xnaddr_responder;
    if (XNetXnKidIsSystemLink(xnkid)) {
        XnEnetHeader *enet = (XnEnetHeader *)packet->enet_header();
        if (memcmp(enet->src, from->abEnet, sizeof(from->abEnet)) != 0) {
            return;
        }
    }
    if (XNetXnKidIsOnlinePeer(xnkid)) {
        if (!XnIpAddr(from->ina.s_addr).is_valid_unicast() ||
            !XnIpAddr(from->inaOnline.s_addr).is_valid_unicast() ||
            from->wPortOnline == 0) {
            return;
        }
    }
    if (msg->header.type == KEYEX_PEER_REQUEST) {
        assoc = sec_assoc_lookup_peer(&msg->xnaddr_initiator, xnkid);
        if (assoc) {
            if (msg->time <= assoc->peer_keyex_time) {
                return;
            }
            // when both consoles have sent a request, the one from the greater
            // Ethernet address goes on
            if (assoc->state == SEC_STATE_SENT &&
                memcmp(enet_addr, msg->xnaddr_initiator.abEnet,
                       sizeof(enet_addr)) > 0) {
                return;
            }
            // past SEC_STATE_SENT, any request but a repeat of the one answered
            // means that the peer has begun again. its association is made
            // anew, and the peer is not told that the old one goes
            if (assoc->state != SEC_STATE_NEW &&
                assoc->state != SEC_STATE_SENT &&
                (assoc->state != SEC_STATE_ANSWERED ||
                 memcmp(assoc->nonces[SEC_NONCE_INITIATOR],
                        msg->nonce_initiator,
                        sizeof(msg->nonce_initiator)) != 0)) {
                assoc->flags |= SEC_ASSOC_DELETE_SENT;
                sec_assoc_reset(assoc, SEC_DELETE_NO_REASON);
            }
            if (assoc->state == SEC_STATE_RESET) {
                sec_assoc_free(assoc, SEC_DELETE_NO_REASON);
                assoc = 0;
            }
        }
        if (assoc == 0) {
            assoc =
                sec_assoc_create_peer(&msg->xnaddr_initiator, &key_reg->xnkid);
            if (assoc == 0) {
                return;
            }
        }
        // a repeated request is answered with the keys already made
        if (assoc->state != SEC_STATE_ANSWERED) {
            assoc->state = SEC_STATE_ANSWERED;
            assoc->retries = (assoc->flags & SEC_ASSOC_SERVER)
                                 ? params.keyex_retries_server
                                 : params.keyex_retries;
            assoc->peer_spi = msg->spi_initiator;
            sec_assoc_set_times(assoc);
            memcpy(assoc->nonces[SEC_NONCE_INITIATOR], msg->nonce_initiator,
                   sizeof(msg->nonce_initiator));
            random_bytes(assoc->nonces[SEC_NONCE_RESPONDER],
                         sizeof(assoc->nonces[SEC_NONCE_RESPONDER]));
            sec_keys_derive_exchange(
                assoc, &own, key_reg->hmac, sizeof(key_reg->hmac),
                key_reg->dh_private, key_reg->dh_public,
                dh_opt ? (const BYTE *)(dh_opt + 1) : 0, FALSE);
            // @hack spelling: now copies ticks before the call. timer_set could
            // take ticks plus the interval directly
            DWORD now = ticks;
            timer_set(&assoc->timer,
                      now + ((assoc->flags & SEC_ASSOC_SERVER)
                                 ? params.keyex_interval_server_seconds
                                 : params.keyex_interval_seconds) *
                                TICKS_PER_SECOND);
        }
        assoc->peer_keyex_time = msg->time;
        // a request that came straight shows where an online peer is
        if ((assoc->flags & SEC_ASSOC_ONLINE_PEER) && src != 0 &&
            src_port != 0) {
            assoc->peer_addr = src;
            assoc->peer_port = src_port;
        }
        keyex_send_peer(assoc, FALSE);
    } else {
        assoc->peer_keyex_time = msg->time;
        if (assoc->flags & SEC_ASSOC_ONLINE_PEER) {
            assoc->peer_addr = src;
            assoc->peer_port = src_port;
        }
        // a reply repeated once the association is ready makes no keys
        if (assoc->state != SEC_STATE_READY ||
            memcmp(assoc->nonces[SEC_NONCE_RESPONDER], msg->nonce_responder,
                   sizeof(msg->nonce_responder)) != 0) {
            memcpy(assoc->nonces[SEC_NONCE_RESPONDER], msg->nonce_responder,
                   sizeof(msg->nonce_responder));
            assoc->peer_spi = msg->spi_responder;
            sec_keys_derive_exchange(
                assoc, &own, key_reg->hmac, sizeof(key_reg->hmac),
                key_reg->dh_private, key_reg->dh_public,
                dh_opt ? (const BYTE *)(dh_opt + 1) : 0, TRUE);
            timer_set(&assoc->timer, TIMER_INFINITE);
        }
        sec_assoc_ready(assoc, TRUE);
    }
}

void XnStack::keyex_recv_server_reply(XnPacket *packet, XnIpAddr src,
                                      WORD src_port, BYTE *data, UINT size)
{
    XnKeyExServerReply *reply = (XnKeyExServerReply *)data;
    if (reply->header.length < sizeof(XnKeyExServerReply)) {
        return;
    }
    XnSecAssoc *assoc = sec_assoc_lookup(reply->spi_initiator);
    if (assoc == 0 || !(assoc->flags & SEC_ASSOC_SERVER) ||
        assoc->state != SEC_STATE_SENT) {
        return;
    }
    if (memcmp(assoc->nonces[SEC_NONCE_INITIATOR], reply->nonce_initiator,
               sizeof(reply->nonce_initiator)) != 0) {
        return;
    }
    if (!KEYEX_SPI_IS_SET(reply->spi_responder)) {
        return;
    }
    const XnSecMsgHeader *dh_opt =
        xnet_options_find(data, size, KEYEX_OPT_DH_VALUE);
    if (dh_opt == 0 ||
        dh_opt->length != sizeof(XnSecMsgHeader) + DH_VALUE_SIZE) {
        return;
    }
    const BYTE *gy = (const BYTE *)(dh_opt + 1);
    if (xnet_dh_value_is_bad(gy)) {
        return;
    }
    // the signature's option must end the reply
    const XnSecMsgHeader *signature =
        xnet_options_find(data, size, KEYEX_OPT_SIGNATURE);
    if (signature == 0 ||
        (const BYTE *)signature + signature->length - data != size) {
        return;
    }
    XoGatewayKeyExchange *info =
        xo ? xo->service_key_exchange_for_xnet(assoc->service_id) : 0;
    if (info == 0) {
        return;
    }
    const BYTE *gx = info->public_key_bytes;
    BYTE digest[XC_SERVICE_DIGEST_SIZE];
    UINT time_count =
        __min(assoc->server_info.ap_request_count, AP_REQUEST_TIMES);
    if (!xo->service_ap_reply_for_xnet(
            assoc->service_id,
            (const BYTE *)assoc->server_info.ap_request_times, time_count,
            digest, sizeof(digest), (const BYTE *)(signature + 1),
            signature->length - sizeof(XnSecMsgHeader))) {
        return;
    }
    if (!xnet_hmac_verify(info->session_key, sizeof(info->session_key), data,
                          (const BYTE *)signature - data, 0, 0, digest,
                          sizeof(digest))) {
        return;
    }
    if (reply->flags & KEYEX_REPLY_DES) {
        assoc->keys[SEC_KEYS_XMIT].des_size = XC_SERVICE_DES_KEYSIZE;
        assoc->keys[SEC_KEYS_RECV].des_size = XC_SERVICE_DES_KEYSIZE;
    } else if (reply->flags & KEYEX_REPLY_DES3) {
        assoc->keys[SEC_KEYS_XMIT].des_size = XC_SERVICE_DES3_KEYSIZE;
        assoc->keys[SEC_KEYS_RECV].des_size = XC_SERVICE_DES3_KEYSIZE;
    } else {
        return;
    }
    memcpy(assoc->nonces[SEC_NONCE_RESPONDER], reply->nonce_responder,
           sizeof(reply->nonce_responder));
    sec_keys_derive_exchange(assoc, 0, info->session_key,
                             sizeof(info->session_key), info->private_key_bytes,
                             gx, gy, TRUE);
    des_crypt(XC_SERVICE_DECRYPT, assoc->keys[SEC_KEYS_RECV].keys.des,
              sizeof(assoc->keys[SEC_KEYS_RECV].keys.des),
              assoc->nonces[SEC_NONCE_RESPONDER], (BYTE *)&reply->report,
              sizeof(reply->report));
    if (reply->report.unk_1e != 0) {
        return;
    }
    assoc->peer_spi = reply->spi_responder;
    assoc->pulse_interval_ticks =
        reply->report.pulse_seconds * TICKS_PER_SECOND;
    // @hack spelling: store the timeout through the timeout_ticks reference
    // rather than assoc->timeout_ticks itself
    DWORD &timeout_ticks = assoc->timeout_ticks;
    timeout_ticks = reply->report.timeout_seconds * TICKS_PER_SECOND;
    memcpy(assoc->server_info.online_id, reply->report.online_id,
           sizeof(assoc->server_info.online_id));
    assoc->server_info.online_addr.s_addr = reply->report.online_addr;
    assoc->server_info.online_port = reply->report.online_port;
    timer_set(&assoc->timer, TIMER_INFINITE);
    if (assoc == logon_assoc) {
        XnSecMsgHeader *challenge = (XnSecMsgHeader *)xnet_options_find(
            data, size, KEYEX_OPT_CHALLENGE);
        if (challenge &&
            challenge->length >= offsetof(XnLogonChallenge, code) &&
            challenge->length <= offsetof(XnLogonChallenge, unk_91c) &&
            (challenge->length - sizeof(XnSecMsgHeader)) % ESP_BLOCK_SIZE ==
                0) {
            des_crypt(XC_SERVICE_DECRYPT, assoc->keys[SEC_KEYS_RECV].keys.des,
                      sizeof(assoc->keys[SEC_KEYS_RECV].keys.des),
                      assoc->nonces[SEC_NONCE_RESPONDER],
                      (BYTE *)(challenge + 1),
                      challenge->length - sizeof(XnSecMsgHeader));
            memcpy(logon_challenge, challenge, challenge->length);
            memset(logon_challenge->unk_91c, 0,
                   sizeof(logon_challenge->unk_91c) +
                       sizeof(logon_challenge->answer));
            logon_state = LOGON_CHALLENGED;
            assoc->state = SEC_STATE_CHALLENGED;
        } else {
            logon_state = LOGON_DONE;
        }
        KeSetEvent(logon_event, EVENT_INCREMENT, FALSE);
    }
    if (assoc->state != SEC_STATE_CHALLENGED) {
        sec_assoc_ready(assoc, TRUE);
    }
}

void XnStack::keyex_recv_ticket_reply(XnPacket *packet, XnIpAddr src,
                                      WORD src_port, const BYTE *data,
                                      UINT size)
{
    const XnKeyExTicketReply *reply = (const XnKeyExTicketReply *)data;
    if (reply->header.length < sizeof(XnKeyExTicketReply)) {
        return;
    }
    XnSecAssoc *assoc = sec_assoc_lookup(reply->spi_initiator);
    if (assoc == 0 || !(assoc->flags & SEC_ASSOC_TICKET) ||
        assoc->state != SEC_STATE_SENT) {
        return;
    }
    if (memcmp(assoc->nonces[SEC_NONCE_INITIATOR], reply->nonce_initiator,
               sizeof(reply->nonce_initiator)) != 0) {
        return;
    }
    if (!KEYEX_SPI_IS_SET(reply->spi_responder)) {
        return;
    }
    // the signature's option must end the reply
    const XnSecMsgHeader *signature =
        xnet_options_find(data, size, KEYEX_OPT_SIGNATURE);
    if (signature == 0 ||
        (const BYTE *)signature + signature->length - data != size) {
        return;
    }
    XoGatewayKeyExchange *info =
        xo ? xo->service_key_exchange_for_xnet(assoc->service_id) : 0;
    // @hack redundant: the option's type tested, which the search has done
    if (signature->type != KEYEX_OPT_SIGNATURE || info == 0) {
        return;
    }
    BYTE digest[XC_SERVICE_DIGEST_SIZE];
    UINT time_count =
        __min(assoc->server_info.ap_request_count, AP_REQUEST_TIMES);
    if (!xo->service_ap_reply_for_xnet(
            assoc->service_id,
            (const BYTE *)assoc->server_info.ap_request_times, time_count,
            digest, sizeof(digest), (const BYTE *)(signature + 1),
            signature->length - sizeof(XnSecMsgHeader))) {
        return;
    }
    if (!xnet_hmac_verify(info->session_key, sizeof(info->session_key), data,
                          (const BYTE *)signature - data, 0, 0, digest,
                          sizeof(digest))) {
        return;
    }
    if (reply->flags & KEYEX_REPLY_DES) {
        assoc->keys[SEC_KEYS_XMIT].des_size = XC_SERVICE_DES_KEYSIZE;
        assoc->keys[SEC_KEYS_RECV].des_size = XC_SERVICE_DES_KEYSIZE;
    } else if (reply->flags & KEYEX_REPLY_DES3) {
        assoc->keys[SEC_KEYS_XMIT].des_size = XC_SERVICE_DES3_KEYSIZE;
        assoc->keys[SEC_KEYS_RECV].des_size = XC_SERVICE_DES3_KEYSIZE;
    } else {
        return;
    }
    memcpy(assoc->nonces[SEC_NONCE_RESPONDER], reply->nonce_responder,
           sizeof(reply->nonce_responder));
    // the key follows its id
    sec_keys_derive_secret(assoc, (const BYTE *)(assoc->server_info.xnkid + 1),
                           sizeof(XNKEY), info->session_key,
                           sizeof(info->session_key), TRUE);
    assoc->peer_spi = reply->spi_responder;
    assoc->pulse_interval_ticks = reply->pulse_seconds * TICKS_PER_SECOND;
    assoc->timeout_ticks = reply->timeout_seconds * TICKS_PER_SECOND;
    memset(assoc->server_info.online_id, 0,
           sizeof(assoc->server_info.online_id));
    assoc->server_info.online_addr.s_addr = 0;
    assoc->server_info.online_port = 0;
    timer_set(&assoc->timer, TIMER_INFINITE);
    sec_assoc_ready(assoc, TRUE);
}

INT XnStack::server_to_in_addr(XnIpAddr server, DWORD service_id,
                               IN_ADDR *result)
{
    if (!server.is_valid_unicast() || server == addr) {
        return WSAEINVAL;
    }
    XnDpcScope dpc;
    XoGatewayKeyExchange *info =
        xo ? xo->service_key_exchange_for_xnet(service_id) : 0;
    if (info) {
        XnSecAssoc *assoc = sec_assoc_lookup_server(server, service_id, info);
        if (assoc == 0) {
            assoc = sec_assoc_create_server(server, service_id);
        }
        if (assoc == 0) {
            return WSAENOMORE;
        }
        assoc->flags |= SEC_ASSOC_TITLE_SERVER;
        result->s_addr = assoc->spi;
    } else {
        return WSAEINVAL;
    }
    return 0;
}

void XnStack::keyex_recv(XnPacket *packet, XnIpAddr src, XnIpPort src_port,
                         BYTE *data, UINT size)
{
    if (size < sizeof(XnSecMsgHeader) || !xnet_options_valid(data, size)) {
        return;
    }
    const XnSecMsgHeader *msg = (const XnSecMsgHeader *)data;
    if (msg->type == KEYEX_PEER_REQUEST || msg->type == KEYEX_PEER_REPLY) {
        keyex_recv_peer(packet, src, src_port, data, size);
        return;
    }
    if (msg->type == KEYEX_SERVER_REPLY && src != 0 && src_port != 0) {
        keyex_recv_server_reply(packet, src, src_port, data, size);
        return;
    }
    if ((msg->type == KEYEX_RELAY_REQUEST && src == 0 && src_port == 0) ||
        (msg->type == KEYEX_RELAY_REPLY && src != 0 && src_port != 0)) {
        keyex_recv_relay(packet, src, src_port, (XnKeyExRelayMsg *)data, size);
        return;
    }
    if (msg->type == KEYEX_TICKET_REPLY && src != 0 && src_port != 0) {
        keyex_recv_ticket_reply(packet, src, src_port, data, size);
        return;
    }
    if (src == 0 || src_port == 0) {
        return;
    }
    if (msg->type == KEYEX_QOS_PROBE) {
        qos_listener_recv_probe(packet, src, src_port, data, size);
    } else if (msg->type == KEYEX_QOS_REPLY) {
        qos_lookup_recv_reply(packet, src, src_port, data, size);
    }
}

void XnStack::sec_control_recv(XnPacket *packet, XnSecAssoc *assoc, DWORD seq,
                               BYTE *data, UINT size)
{
    if (size < sizeof(XnSecMsgHeader)) {
        return;
    }
    const XnSecMsgHeader *msg = (const XnSecMsgHeader *)data;
    if (size != msg->length) {
        return;
    }
    if (msg->type == SEC_MSG_DELETE) {
        if (size != sizeof(XnSecMsgHeader) + sizeof(DWORD)) {
            return;
        }
        // the peer is gone, so it is not told
        assoc->flags |= SEC_ASSOC_DELETE_SENT;
        sec_assoc_reset(assoc, SEC_DELETE_NO_REASON);
        if (assoc == logon_assoc) {
            logon_drop_reason = *(const DWORD *)(msg + 1);
        }
    }
    // @hack redundant: an empty branch for SEC_MSG_HELLO
    else if (msg->type == SEC_MSG_HELLO) {
    } else if (msg->type == SEC_MSG_ATTRS) {
        if (size < sizeof(XnSecAttrsMsg) || size % sizeof(DWORD) != 0 ||
            assoc != logon_assoc) {
            return;
        }
        // the logon server has the pulse that carried user_changes
        if (users_sent_seq > 0 &&
            ((const XnSecAttrsMsg *)msg)->seq_taken >= users_sent_seq) {
            users_sent_seq = 0;
            // @hack type: clear user_changes through a DWORD cast. memset can
            // zero it without the cast
            *(DWORD *)user_changes = 0;
        }
        size -= sizeof(XnSecAttrsMsg);
        const DWORD *at = (const DWORD *)(data + sizeof(XnSecAttrsMsg));
        if (size > 0) {
            attrs_seq_to_ack = seq;
        }
        // a user's record is the xuid, then attributes up to a word of 0 or the
        // message's end
        const DWORD *end = (const DWORD *)((const BYTE *)at + size);
        while (size > 0) {
            if (size < sizeof(ULONGLONG)) {
                return;
            }
            ULONGLONG xuid = *(const ULONGLONG *)at;
            UINT words = 0;
            const DWORD *attrs = (const DWORD *)((const ULONGLONG *)at + 1);
            size -= sizeof(ULONGLONG);
            at = attrs;
            while (at < end) {
                if (*at == 0) {
                    at++;
                    break;
                }
                UINT attr_words = (*at & USER_ATTR_WORDS_MASK) + 1;
                if (attr_words > (UINT)(end - at)) {
                    at = end;
                    break;
                }
                words += attr_words;
                at += attr_words;
            }
            size -= (const BYTE *)at - (const BYTE *)attrs;
            if (words > 0) {
                for (XnUser *user = users; user < &users[XN_USERS]; user++) {
                    if (user->xuid == xuid) {
                        user_attrs_update(user - users, attrs, words);
                        break;
                    }
                }
            }
        }
    } else if (msg->type == SEC_MSG_KEYEX) {
        if (size < sizeof(XnSecKeyExMsg) || assoc != logon_assoc) {
            return;
        }
        keyex_recv(packet, 0, 0, data + sizeof(XnSecKeyExMsg),
                   size - sizeof(XnSecKeyExMsg));
    } else if (msg->type == SEC_MSG_QOS_REPLY) {
        qos_lookup_recv_secure_reply(packet, assoc, data, size);
    } else if (msg->type == SEC_MSG_USERS_ACK) {
        if (size != sizeof(XnSecMsgHeader) + sizeof(XnApRequestTime) ||
            assoc->state != SEC_STATE_USERS_SENT) {
            return;
        }
        const XnApRequestTime *time = (const XnApRequestTime *)(msg + 1);
        // @hack spelling: the loop condition computes the count of times. a
        // local before the loop can hold it
        for (UINT i = 0;
             i < __min(assoc->server_info.ap_request_count, AP_REQUEST_TIMES);
             i++) {
            const XnApRequestTime *sent =
                &assoc->server_info.ap_request_times[i];
            if (time->parts[0] == sent->parts[0] &&
                time->parts[1] == sent->parts[1]) {
                assoc->state = SEC_STATE_HEARD;
                timer_set(&assoc->timer, TIMER_INFINITE);
                logon_users_finish();
                return;
            }
        }
    } else if (msg->type == SEC_MSG_NAT_PROBE_ANSWER) {
        if (nat_probe_state == NAT_PROBE_PENDING) {
            nat_probe_state = NAT_PROBE_MAPPED;
        }
    }
}

#define RECV_WINDOW_BITS 32 // of recv_window, one to a sequence
#define RECV_WINDOW_LAST 0x80000000 // the bit of recv_seq + 31
#define RECV_AHEAD_MAX 0x1000 // one further past recv_seq is dropped
// a broadcast carries its title's id and version in place of voice data
#define BROADCAST_TITLE_SIZE (2 * sizeof(DWORD))

void XnStack::esp_recv(XnPacket *packet, XnIpHeader *ip, XnUdpHeader *udp,
                       UINT size)
{
    if (ip->src == 0 || size < sizeof(XnEspHeader)) {
        return;
    }
    size -= sizeof(XnEspHeader);
    XnEspHeader *esp = (XnEspHeader *)udp;
    if (esp->spi == 0) {
        if (!(packet->flags & (PKTF_BROADCAST | PKTF_LOOPBACK))) {
            keyex_recv(packet, ip->src, udp->src_port, (BYTE *)(esp + 1), size);
        }
        return;
    }
    packet->flags = (packet->flags & ~PKTF_TYPE_MASK) | PKTF_TYPE_ESP;
    XnIpAddr spi(esp->spi & ~ESP_NEXT_MASK);
    if (size < ESP_TRAILER_SIZE) {
        return;
    }
    XnSecAssoc *assoc = 0;
    BOOL broadcast = ip->dst == IPADDR_BROADCAST;
    BYTE *trailer = packet->data + packet->size - ESP_TRAILER_SIZE;
    DWORD seq = *(WORD *)trailer;
    DWORD ahead = 0;
    BYTE *data = (BYTE *)(esp + 1);
    const BYTE *hmac;
    const BYTE *des;
    const DWORD *iv_base;
    UINT des_size;
    if (broadcast) {
        if (spi != 0) {
            return;
        }
        hmac = system_link_keys.hmac;
        des = system_link_keys.des;
        iv_base = (const DWORD *)system_link_keys.iv;
        des_size = sizeof(system_link_keys.des);
        // esp_xmit gives a broadcast's sequence two equal halves
        seq |= seq << 16;
    } else {
        assoc = sec_assoc_lookup(spi);
        if (assoc == 0 || assoc->state < SEC_STATE_ANSWERED) {
            return;
        }
        // the packet has the low half of its sequence, which is taken for the
        // first from recv_seq on that ends so
        if (seq < (WORD)assoc->recv_seq) {
            seq += 0x10000;
        }
        seq += assoc->recv_seq & 0xffff0000;
        ahead = seq - assoc->recv_seq;
        if (ahead > RECV_AHEAD_MAX ||
            (ahead < RECV_WINDOW_BITS && (assoc->recv_window & (1 << ahead)))) {
            return;
        }
        hmac = assoc->keys[SEC_KEYS_RECV].keys.hmac;
        des = assoc->keys[SEC_KEYS_RECV].keys.des;
        des_size = assoc->keys[SEC_KEYS_RECV].des_size;
        iv_base = (const DWORD *)assoc->keys[SEC_KEYS_RECV].keys.iv;
    }
    packet->esp_seq_high = (WORD)(seq >> 16);
    BYTE code = (BYTE)esp->spi & ESP_NEXT_CODE_MASK;
    if (code > ESP_NEXT_LAST) {
        return;
    }
    UINT pad = (BYTE)esp->spi >> ESP_NEXT_PAD_SHIFT;
    UINT crypt_size = size;
    UINT overlap = 0;
    int port_mode = PKT_PORTS_NONE;
    UINT carried = 0;
    UINT vdp_size = 0;
    DWORD esp_flags = pad << PKTF_PAD_SHIFT;
    if (code == ESP_NEXT_CONTROL) {
        esp_flags |= PKTF_TYPE_ESP;
        crypt_size -= ESP_TRAILER_SIZE;
    } else {
        port_mode = (code - ESP_NEXT_TCP) % ESP_NEXT_PORT_MODES;
        code -= (BYTE)port_mode;
        esp_flags |= port_mode << PKTF_PORTS_SHIFT;
        carried = port_mode * 2;
        if (code == ESP_NEXT_TCP) {
            esp_flags |= PKTF_TYPE_ESP_TCP;
            carried += ESP_TCP_CARRIED_SIZE;
        }
        overlap = __min(pad, carried);
        if (crypt_size < pad + (carried - overlap) + ESP_TRAILER_SIZE) {
            return;
        }
        crypt_size -= (carried - overlap) + ESP_TRAILER_SIZE;
        if (code == ESP_NEXT_UDP) {
            esp_flags |= PKTF_TYPE_ESP_UDP;
        } else if (code >= ESP_NEXT_VDP) {
            esp_flags |= PKTF_TYPE_ESP_VDP;
            if (code == ESP_NEXT_VDP) {
                // PKTF_VDP_LENGTH's byte, just ahead of the trailer, is the
                // data's length in blocks
                UINT blocks = trailer[-1];
                esp_flags |= (blocks << PKTF_DATA_SHIFT) | PKTF_VDP_LENGTH;
                crypt_size = blocks * ESP_BLOCK_SIZE;
                if (size <
                    (carried - overlap) + crypt_size + ESP_TRAILER_SIZE + 1) {
                    return;
                }
                vdp_size = size - ((carried - overlap) + crypt_size +
                                   ESP_TRAILER_SIZE);
            } else if (code == ESP_NEXT_VDP_VOICE) {
                vdp_size = crypt_size;
                crypt_size = 0;
            }
        }
    }
    if (crypt_size % ESP_BLOCK_SIZE != 0 || crypt_size < pad) {
        return;
    }
    if (size !=
        (carried + vdp_size - overlap) + crypt_size + ESP_TRAILER_SIZE) {
        return;
    }
    packet->flags |= esp_flags;
    if (broadcast && vdp_size - ((esp_flags & PKTF_VDP_LENGTH) != 0) !=
                         BROADCAST_TITLE_SIZE) {
        return;
    }
    BYTE digest[ESP_DIGEST_SIZE];
    memcpy(digest, trailer + ESP_TRAILER_DIGEST, sizeof(digest));
    *(WORD *)(trailer + ESP_TRAILER_DIGEST) = (WORD)(seq >> 16);
    *(DWORD *)(trailer + ESP_TRAILER_SPI) = esp->spi;
    *(DWORD *)(trailer + ESP_TRAILER_ZEROS) = 0;
    if (!xnet_hmac_verify(hmac, SEC_HMAC_KEY_SIZE, data + crypt_size,
                          ESP_DIGEST_COVERED(carried + vdp_size - overlap),
                          data, crypt_size, digest, sizeof(digest))) {
        if (broadcast) {
            const DWORD *title =
                (const DWORD *)(data + carried + crypt_size - overlap);
            if (*title++ == XeImageHeader()->certificate->title_id) {
                DWORD version = XeImageHeader()->certificate->version;
                if (*title < version) {
                    broadcast_version |= XNET_BROADCAST_VERSION_OLDER;
                } else if (*title > version) {
                    broadcast_version |= XNET_BROADCAST_VERSION_NEWER;
                }
            }
        }
        return;
    }
    if (crypt_size > 0) {
        DWORD iv[2];
        esp_iv(iv_base, seq, iv);
        des_crypt(XC_SERVICE_DECRYPT, des, des_size, (BYTE *)iv, data,
                  crypt_size);
        // the padding's last overlap bytes are carried. the rest must be 0
        if (pad > overlap) {
            BYTE *at = data + crypt_size - overlap;
            UINT zeros = pad - overlap;
            while (zeros > 0 && *--at == 0) {
                zeros--;
            }
            if (zeros > 0) {
                return;
            }
        }
    }
    if (!broadcast) {
        if (ahead < RECV_WINDOW_BITS) {
            assoc->recv_window |= 1 << ahead;
        } else {
            // the window moves on to end at seq
            if (ahead >= 2 * RECV_WINDOW_BITS - 1) {
                assoc->recv_window = RECV_WINDOW_LAST;
            } else {
                assoc->recv_window =
                    (assoc->recv_window >> (ahead - (RECV_WINDOW_BITS - 1))) |
                    RECV_WINDOW_LAST;
            }
            assoc->recv_seq += ahead - (RECV_WINDOW_BITS - 1);
        }
        if (assoc->state < SEC_STATE_HEARD) {
            if (assoc->state == SEC_STATE_CHALLENGED) {
                sec_assoc_ready(assoc, FALSE);
                logon_state = LOGON_DONE;
                KeSetEvent(logon_event, EVENT_INCREMENT, FALSE);
            }
            if (assoc->flags & SEC_ASSOC_ONLINE_PEER) {
                assoc->peer_addr = ip->src;
                assoc->peer_port = udp->src_port;
            }
            assoc->state = SEC_STATE_HEARD;
            timer_set(&assoc->timer, TIMER_INFINITE);
            sec_assoc_send_waiting(assoc);
        }
        // the sockets know the peer by its secure address
        ip->src = assoc->spi;
        assoc->recv_tick = ticks;
    }
    if (code == ESP_NEXT_CONTROL) {
        sec_control_recv(packet, assoc, seq, data, crypt_size - pad);
        return;
    }
    XnIpPort src_port;
    XnIpPort dst_port;
    if (port_mode == PKT_PORTS_NONE) {
        src_port = dst_port = HTONS(PKT_PORTS_BASE);
    } else {
        BYTE *ports = data + crypt_size - overlap;
        if (port_mode == PKT_PORTS_BYTE) {
            src_port = HTONS(ports[0] + PKT_PORTS_BASE);
            dst_port = HTONS(ports[1] + PKT_PORTS_BASE);
        } else {
            src_port = *(WORD *)ports;
            dst_port = *(WORD *)(ports + sizeof(WORD));
        }
    }
    if (src_port == 0 || dst_port == 0) {
        return;
    }
    if (packet->is_tcp()) {
        // the header's tail precedes the trailer. its options begin the data
        XnTcpHeaderTail *tcp_header =
            (XnTcpHeaderTail *)(trailer - ESP_TCP_CARRIED_SIZE);
        UINT header_size = TCP_HEADER_LENGTH_SIZE(tcp_header->header_length);
        if (header_size < TCP_HEADER_SIZE ||
            header_size > crypt_size - pad + TCP_HEADER_SIZE) {
            return;
        }
        header_size -= TCP_HEADER_SIZE;
        tcp_recv_segment(packet, ip, src_port, dst_port, tcp_header,
                         data + header_size, crypt_size - header_size - pad);
    } else {
        udp_recv_datagram(packet, ip, src_port, dst_port, data,
                          crypt_size - pad,
                          data + carried + crypt_size - overlap,
                          vdp_size - ((esp_flags & PKTF_VDP_LENGTH) != 0));
    }
}

void XnStack::ip_recv_udp(XnPacket *packet, XnIpHeader *ip, XnUdpHeader *udp,
                          UINT size)
{
    if (size < sizeof(XnUdpHeader)) {
        return;
    }
    if (NTOHS(udp->length) != size || udp->dst_port == 0 ||
        udp->src_port == 0) {
        return;
    }
    if (is_secure_port(udp->dst_port)) {
        esp_recv(packet, ip, udp, size);
        return;
    }
    if (ip->dst == IPADDR_SYSTEM_LINK) {
        return;
    }
    if (!(packet->flags & PKTF_LOOPBACK)) {
        if (udp->checksum != 0) {
            XnPseudoHeader pseudo;
            pseudo.src = ip->src;
            pseudo.dst = ip->dst;
            pseudo.zero = 0;
            pseudo.protocol = IPPROTO_UDP;
            pseudo.length = udp->length;
            if (xnet_checksum(xnet_checksum(0, &pseudo, sizeof(pseudo)), udp,
                              size) != XNET_CHECKSUM_VALID) {
                return;
            }
        }
        if (udp->dst_port == DHCP_CLIENT_PORT) {
            dhcp_recv(packet, udp, size - sizeof(XnUdpHeader));
            return;
        }
        if (udp->dst_port == DNS_CLIENT_PORT) {
            dns_recv(packet, (BYTE *)udp, size - sizeof(XnUdpHeader));
            return;
        }
    }
    if (ip->src == 0) {
        return;
    }
    XnIpPort dst_port;
    XnIpPort src_port;
    dst_port = udp->dst_port;
    src_port = udp->src_port;
    udp_recv_datagram(packet, ip, src_port, dst_port, (BYTE *)(udp + 1),
                      size - sizeof(XnUdpHeader), 0, 0);
}

void XnStack::ip_recv(XnPacket *packet)
{
    if (packet->size < sizeof(XnIpHeader)) {
        return;
    }
    XnIpHeader *ip = (XnIpHeader *)packet->data;
    // @hack spelling: header_size holds version_length until after the version
    // test. the test can read the field itself
    UINT header_size = ip->version_length;
    UINT total_size = NTOHS(ip->length);
    XnIpAddr src = ip->src;
    XnIpAddr dst = ip->dst;
    if ((header_size & IP_VERSION_MASK) != IP_VERSION_4) {
        return;
    }
    header_size = (header_size & IP_HEADER_LENGTH_MASK) * IP_HEADER_LENGTH_UNIT;
    if (header_size < sizeof(XnIpHeader) || header_size > total_size ||
        total_size > packet->size) {
        return;
    }
    if ((packet->flags & PKTF_PPPOE) && dst != addr) {
        return;
    }
    // the frame may go on past the datagram's end
    packet->size = (WORD)total_size;
    if (header_size > sizeof(XnIpHeader)) {
        packet->flags =
            (packet->flags & ~PKTF_IPOPT_MASK) |
            (header_size - sizeof(XnIpHeader)) / IP_HEADER_LENGTH_UNIT
                << PKTF_IPOPT_SHIFT;
    }
    if (xnet_checksum(0, ip, header_size) != XNET_CHECKSUM_VALID) {
        return;
    }
    if (dst == 0) {
        return;
    }
    if (((packet->flags >> PKTF_BROADCAST_SHIFT) & 1) &&
        dst != IPADDR_BROADCAST) {
        return;
    }
    if (src == IPADDR_BROADCAST) {
        return;
    }
    if (!(packet->flags & PKTF_LOOPBACK)) {
        if (dst.is_loopback() || src.is_loopback()) {
            return;
        }
        if (src == addr && src != 0) {
            return;
        }
        // @hack spelling: addr != dst puts addr first. dst != addr
        // means the same
        if (!((packet->flags >> PKTF_BROADCAST_SHIFT) & 1) &&
            dst != IPADDR_BROADCAST && addr != dst &&
            !(ip->protocol == IPPROTO_UDP &&
              total_size >= header_size + sizeof(XnUdpHeader) &&
              ((const XnUdpHeader *)ip->payload(header_size))->dst_port ==
                  DHCP_CLIENT_PORT) &&
            (dst != IPADDR_SYSTEM_LINK || ip->protocol != IPPROTO_UDP)) {
            return;
        }
    }
    if (ip->fragment & HTONS(IP_FRAGMENT_MORE | IP_FRAGMENT_OFFSET_MASK)) {
        if (!(packet->flags & (PKTF_BROADCAST | PKTF_LOOPBACK))) {
            ip_recv_fragment(packet, ip, header_size, total_size);
        }
        return;
    }
    BYTE *body = (BYTE *)ip + header_size;
    total_size -= header_size;
    if (ip->protocol == IPPROTO_UDP) {
        packet->flags = (packet->flags & ~PKTF_TYPE_MASK) | PKTF_TYPE_UDP;
        ip_recv_udp(packet, ip, (XnUdpHeader *)body, total_size);
    } else if (ip->protocol == IPPROTO_TCP) {
        packet->flags = (packet->flags & ~PKTF_TYPE_MASK) | PKTF_TYPE_TCP;
        ip_recv_tcp(packet, ip, (XnTcpHeader *)body, total_size);
    } else if (ip->protocol == IPPROTO_ICMP) {
        icmp_recv(packet, ip, body, total_size);
    }
}

void XnStack::ip_recv_fragment(XnPacket *packet, XnIpHeader *ip,
                               UINT header_size, UINT total_size)
{
    // @hack spelling: offset first holds the whole fragment word, then only the
    // masked offset. two locals can keep those values apart
    UINT offset = NTOHS(ip->fragment);
    XnIpReassembly *reassembly = (XnIpReassembly *)reassemblies.first();
    BOOL more = (offset & IP_FRAGMENT_MORE) != 0;
    DWORD id_protocol = ((DWORD)NTOHS(ip->id) << 16) | ip->protocol;
    offset &= IP_FRAGMENT_OFFSET_MASK;
    for (; reassembly; reassembly = (XnIpReassembly *)reassembly->next) {
        if (reassembly->id_protocol == id_protocol &&
            reassembly->src == ip->src && reassembly->dst == ip->dst) {
            break;
        }
    }
    if (reassembly == 0) {
        if (reassembly_count >= params.startup.cfgIpFragMaxSimultaneous) {
            return;
        }
        // @hack type: buffer_size and record_size use INT in place of UINT
        INT buffer_size = params.startup.cfgIpFragMaxPacketDiv256 * 256;
        // the record ends in a bit for each unit of the buffer
        INT record_size = ((buffer_size / IP_FRAGMENT_UNIT + 7) / 8 +
                           offsetof(XnIpReassembly, received) + 3) &
                          ~3;
        reassembly = (XnIpReassembly *)packet_alloc(
            'lTEN', PKTF_POOL_ALLOC | PKTF_TYPE_IP, buffer_size, 0, record_size,
            &XnStack::ip_reassembly_free);
        if (reassembly == 0) {
            return;
        }
        reassembly->timer.init(&XnStack::ip_reassembly_timeout);
        reassembly->src = ip->src;
        reassembly->dst = ip->dst;
        reassembly->id_protocol = id_protocol;
        reassembly->header_size = 0;
        reassembly->data_size = 0;
        reassembly->units_received = 0;
        reassembly->units_total = 0;
        reassembly->units_end = 0;
        memset(reassembly->received, 0,
               record_size - offsetof(XnIpReassembly, received));
        timer_set(&reassembly->timer,
                  ticks +
                      params.ip_reassembly_timeout_seconds * TICKS_PER_SECOND);
        reassemblies.insert_tail(reassembly);
        reassembly_count++;
    }
    if (offset == 0) {
        // the first fragment gives the header. a repeat of it is dropped
        if (reassembly->header_size > 0) {
            if (reassembly->header_size != header_size) {
                goto drop;
            }
            return;
        }
        memcpy(reassembly->data - header_size + REASSEMBLY_DATA_OFFSET, ip,
               header_size);
        reassembly->header_size = header_size;
    }
    total_size -= header_size;
    if (total_size > 0) {
        BYTE *buffer = reassembly->data;
        UINT unit = offset;
        UINT start = offset * IP_FRAGMENT_UNIT;
        UINT end = start + total_size;
        UINT units_end =
            (total_size + IP_FRAGMENT_UNIT - 1) / IP_FRAGMENT_UNIT + offset;
        if (end + REASSEMBLY_DATA_OFFSET > reassembly->size) {
            goto drop;
        }
        if (more) {
            if (total_size % IP_FRAGMENT_UNIT != 0) {
                goto drop;
            }
        } else if (reassembly->data_size == 0) {
            // the last fragment must end past all that have come
            if (reassembly->units_end >= units_end) {
                goto drop;
            }
            reassembly->data_size = end;
            reassembly->units_total = units_end;
        } else if (reassembly->data_size != end) {
            goto drop;
        }
        memcpy(buffer + start + REASSEMBLY_DATA_OFFSET,
               ip->payload(header_size), total_size);
        if (reassembly->units_total && units_end > reassembly->units_total) {
            goto drop;
        }
        if (reassembly->units_end < units_end) {
            reassembly->units_end = units_end;
        }
        for (; unit < units_end; unit++) {
            BYTE *bits = &reassembly->received[unit >> 3];
            UINT bit = 1 << (unit & 7);
            reassembly->units_received += (*bits & bit) == 0;
            *bits |= bit;
        }
    }
    if (reassembly->header_size == 0 || reassembly->data_size == 0 ||
        reassembly->units_received != reassembly->units_total) {
        return;
    }
    // the datagram is whole. reassembly->data moves up to its IP header
    reassembly->data += REASSEMBLY_DATA_OFFSET - reassembly->header_size;
    {
        XnIpHeader *whole = (XnIpHeader *)reassembly->data;
        UINT size = reassembly->header_size + reassembly->data_size;
        reassembly->flags =
            (reassembly->flags & ~PKTF_TYPE_MASK) | PKTF_TYPE_IP;
        reassembly->size = (WORD)size;
        whole->fragment = 0;
        whole->checksum = 0;
        whole->length = HTONS((WORD)size);
        whole->checksum =
            (WORD)~xnet_checksum(0, whole, reassembly->header_size);
        ip_recv(reassembly);
    }
drop:
    ip_reassembly_free(reassembly);
}

void XnPacket::esp_layout(UINT *data_size, UINT *pad_size, UINT *overlap,
                          UINT *carried, UINT *vdp_size, BYTE *next_header,
                          BYTE *vdp_length)
{
    UINT data_bytes = data_length();
    UINT pad_bytes = pad_length();
    UINT carried_bytes = 0;
    UINT vdp_bytes = 0;
    UINT overlap_bytes = 0;
    BYTE kind = (BYTE)type();
    BYTE next = (BYTE)(pad_bytes << ESP_NEXT_PAD_SHIFT);
    if (kind > PKTF_TYPE_ESP) {
        // @hack spelling: carried_bytes temporarily stores port_mode() before
        // <<= 1 doubles it. a separate local can hold the mode
        carried_bytes = port_mode();
        next += (BYTE)carried_bytes;
        carried_bytes <<= 1;
        if (kind == PKTF_TYPE_ESP_UDP) {
            next += ESP_NEXT_UDP;
        } else if (kind == PKTF_TYPE_ESP_TCP) {
            next += ESP_NEXT_TCP;
            carried_bytes += ESP_TCP_CARRIED_SIZE;
        }
        overlap_bytes = __min(pad_bytes, carried_bytes);
        if (kind == PKTF_TYPE_ESP_VDP) {
            vdp_bytes =
                size - carried_bytes - data_bytes + overlap_bytes -
                (sizeof(XnIpHeader) + sizeof(XnEspHeader) + ESP_TRAILER_SIZE);
            if (flags & PKTF_VDP_LENGTH) {
                next += ESP_NEXT_VDP;
            } else if (data_bytes > 0) {
                next += ESP_NEXT_VDP_DATA;
            } else {
                next += ESP_NEXT_VDP_VOICE;
            }
        }
    }
    *data_size = data_bytes;
    *pad_size = pad_bytes;
    *overlap = overlap_bytes;
    *carried = carried_bytes;
    *vdp_size = vdp_bytes;
    if (next_header) {
        *next_header = next;
    }
    if (vdp_length && (flags & PKTF_VDP_LENGTH)) {
        *vdp_length = (BYTE)(data_bytes / ESP_BLOCK_SIZE);
    }
}
