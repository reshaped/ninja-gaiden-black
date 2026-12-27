// probes from a QoS lookup measure round trips and rates to its targets, and a
// listener sends replies. the program creates no lookup or listener, so calls
// from other files find none

#include <stddef.h>
#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winnt.h>
#include <winsockx.h>
#include <xboxkrnl.h>
#include "xnet/section.h"
#include "xnet/addr.h"
#include "xnet/addressing/addressing.h"
#include "xnet/base.h"
#include "xnet/ip/keyex.h"
#include "xnet/ip/sec.h"
#include "xnet/stack.h"
#include "xnet/time.h"
#include "xnet/timer.h"
#include "xnet/xnet.h"

// a target's states
#define QOS_TARGET_IDLE 0 // it takes no reply
// as QOS_TARGET_PROBE, but with no reply QOS_TARGET_CONNECT is next
#define QOS_TARGET_PROBE_BEFORE_CONNECT 1
// the logon server is asked to connect this console with the target
#define QOS_TARGET_CONNECT 2
#define QOS_TARGET_WAIT_ASSOC 3 // until qos_sec_assoc_changed
#define QOS_TARGET_PROBE 4 // pairs of probes are sent
#define QOS_TARGET_DATA 5 // the listener's data is asked for
#define QOS_TARGET_DONE 6

// XnQosLookup's flag. each odd-numbered probe to a secure target then takes
// QOS_PROBE_PADDING bytes more, and the target's results are also filled in
// once half of probes_wanted is answered
#define QOS_LOOKUP_PADDED 0x80000000
#define QOS_PROBE_PADDING 0x400

// a message's flags
#define QOS_MSG_SECOND 0x01 // a pair's second probe, or the reply to it
#define QOS_MSG_ALONE 0x02 // a probe of no pair, which asks for the data
#define QOS_MSG_DATA 0x04 // a reply that carries the listener's data
#define QOS_MSG_NO_DATA 0x08 // the listener has no data
#define QOS_MSG_DISABLED 0x10 // the listener is not enabled

// the states of a listener's request
#define QOS_REQUEST_FREE 0
#define QOS_REQUEST_FIRST 1 // the first of a pair came
#define QOS_REQUEST_PAIR 2 // both of a pair came
#define QOS_REQUEST_DATA 3 // a QOS_MSG_ALONE came

// a group of rates within QOS_RATE_SPAN of its least
struct XnQosRateGroup {
    DWORD rate; // the sum of its rates, then their mean
    UINT count;
    // the distance to every group's mean, each weighted by its count
    unsigned __int64 distance;
};

// a target's pair of probes. the times are the performance counter's, 0 for
// none, and the round trips and spacings are in microseconds
struct XnQosProbe {
    LARGE_INTEGER sent;
    LARGE_INTEGER first; // when the first's reply came
    LARGE_INTEGER second; // when the second's reply came
    // the round trips leave out the time the listener held each probe
    DWORD rtt_first;
    DWORD rtt_second; // less spacing_up, and spacing_down where it is set
    DWORD spacing_up; // between the two at the listener
    DWORD spacing_down; // reply spacing if replies arrived in order
};

// one of a lookup's targets: a console, or a server with an association
struct XnQosTarget {
    LIST_ENTRY link; // on the lookup's wait or pending, or Flink null
    DWORD tick; // when its time on pending ends
    BYTE state; // QOS_TARGET_
    BYTE repeats; // the times it has entered its state again
    // where its replies come from, and an online target's probes go. network
    // order
    WORD reply_port;
    DWORD reply_addr;
    DWORD secure; // TRUE for a target reached through its association
    XNKID xnkid;
    BYTE hmac_key[SEC_HMAC_KEY_SIZE];
    BYTE des_key[XC_SERVICE_DES3_KEYSIZE];
    XNADDR xnaddr;
    // XnQosProbeMsg's xnaddr and status, already encrypted
    XNADDR xnaddr_encrypted;
    DWORD status_encrypted;
    XnSecAssoc *assoc; // a secure target's, or null once it is reset
    DWORD unk_98; // nothing reads or writes it
    BYTE *data; // where the listener's data goes
    UINT probes_sent;
    UINT probes_answered; // pairs both of whose replies came
    XnQosProbe *probes;
};

// a packet that a lookup or a listener keeps, and sends again and again
struct XnQosPacket : XnPacket {
    BOOL sending; // from its send until its completion
    DWORD unk_18; // qos_packet_free sets it to 0. nothing reads it
};

struct XnQosLookup {
    XnQosLookup *next; // on the stack's qos_lookups
    BYTE id[8]; // every probe and reply carries it
    PKEVENT event; // to set as results come, or null
    DWORD flags; // QOS_LOOKUP_PADDED
    LIST_ENTRY wait; // the targets that wait to send
    LIST_ENTRY pending; // the targets that wait for a reply, by tick
    XnTimer timer;
    DWORD bits_per_sec; // the most the lookup sends
    DWORD next_send; // the KeTickCount from which it may send again
    XnQosPacket *connect; // or null
    XnQosPacket *first; // a pair's
    XnQosPacket *second;
    UINT target_count;
    XnQosTarget *targets;
    UINT probes_wanted; // the answered pairs that end a target's probes
    UINT probes_max; // the length of each target's probes, in pairs
    DWORD *samples; // room for a target's samples
    XnQosRateGroup *groups; // room for a target's groups of rates
    XNQOS result; // what the title reads
};

// a probe a listener holds, from its first arrival to its reply
struct XnQosRequest {
    LIST_ENTRY link; // on the listener's wait while its reply waits
    DWORD tick; // when it came
    DWORD pad_c;
    LARGE_INTEGER first; // when a pair's first came
    LARGE_INTEGER second; // when a pair's second came
    BYTE id[8]; // the lookup's id
    WORD target;
    BYTE probe;
    BYTE state; // a QOS_REQUEST_
    XnIpAddr addr; // where the reply goes
    WORD port;
    BYTE enet_addr[ENET_ADDR_SIZE];
};

// what answers a registered key's probes. request_count requests follow it
struct XnQosListener {
    XnKeyReg *key;
    BOOL enabled; // disabled replies include listener data
    XnQosPacket *first; // a pair's replies
    XnQosPacket *second;
    LIST_ENTRY wait; // the requests that wait for their replies
    XnTimer timer;
    DWORD bits_per_sec; // the most the listener sends
    DWORD next_send; // as XnQosLookup's
    DWORD data_size;
    BYTE *data; // what a reply with QOS_MSG_DATA carries
    UINT request_count;
    DWORD pad_3c;
};

// the messages' dwords lie at offsets that are not multiples of 4
#pragma pack(push, 1)

// what QoS's messages outside the security begin with
struct XnQosMsgHeader {
    WORD type; // KEYEX_QOS_PROBE or KEYEX_QOS_REPLY
    WORD length;
    WORD reserved;
    BYTE id[8]; // the lookup's, and the IV of what the message encrypts
    WORD target; // an index in the lookup's targets
    BYTE probe; // an index in the target's probes
    BYTE flags; // QOS_MSG_
};

// a probe, whose cipher and digest take the keys registered for xnkid
struct XnQosProbeMsg : XnQosMsgHeader {
    XNKID xnkid;
    // encrypted. the listener takes only its own address and a status of 0
    XNADDR xnaddr;
    DWORD status;
    BYTE digest[12]; // the HMAC of the bytes before it and after it
};

// a reply. the listener's data, encrypted, may follow it
struct XnQosReplyMsg : XnQosMsgHeader {
    // delay and spacing are in microseconds. ignore both on data replies
    DWORD delay; // how long the listener held the probe
    DWORD spacing; // between the pair's two there. it is 0 for the first
    BYTE padding; // the bytes of padding after the data
    BYTE digest[12]; // the HMAC of the bytes before it and after it
};

// a probe inside the security. its fields are XnQosMsgHeader's
struct XnQosSecureProbe {
    WORD type; // SEC_MSG_QOS_PROBE, or a reply's SEC_MSG_QOS_REPLY
    WORD length;
    BYTE id[8];
    WORD target;
    BYTE probe;
    BYTE flags;
};

// a reply inside the security. the listener's data may follow it
struct XnQosSecureReply : XnQosSecureProbe {
    DWORD delay; // delay and spacing are XnQosReplyMsg's
    DWORD spacing;
};

#pragma pack(pop)

// a connect: a SEC_MSG_KEYEX, whose relay goes to the target
struct XnQosConnect {
    XnSecMsgHeader header;
    BYTE online_id[20]; // the target's
    XnKeyExRelayMsg relay;
};

// the packets' sizes, from the IP header on
#define QOS_HEADERS_SIZE (sizeof(XnIpHeader) + sizeof(XnEspHeader))
#define QOS_PROBE_SIZE (QOS_HEADERS_SIZE + sizeof(XnQosProbeMsg))
#define QOS_REPLY_SIZE (QOS_HEADERS_SIZE + sizeof(XnQosReplyMsg))
#define QOS_SECURE_PROBE_SIZE                                                  \
    (QOS_HEADERS_SIZE + sizeof(XnQosSecureProbe) + ESP_TRAILER_SIZE)
#define QOS_SECURE_REPLY_SIZE                                                  \
    (QOS_HEADERS_SIZE + sizeof(XnQosSecureReply) + ESP_TRAILER_SIZE)
#define QOS_CONNECT_DATA_SIZE sizeof(XnQosConnect)
#define QOS_CONNECT_PADDED_SIZE ESP_PADDED_SIZE(QOS_CONNECT_DATA_SIZE)
#define QOS_CONNECT_SIZE                                                       \
    (QOS_HEADERS_SIZE + QOS_CONNECT_PADDED_SIZE + ESP_TRAILER_SIZE)
#define ENET_FCS_SIZE 4 // the frame check sequence
#define ENET_PREAMBLE_SIZE 8 // with the start of frame delimiter
// the bits on the wire of a packet of size bytes
#define QOS_WIRE_BITS(size)                                                    \
    (((size) + ENET_HEADER_SIZE + ENET_FCS_SIZE + ENET_PREAMBLE_SIZE) * 8)

// the flags that each send of a lookup's packet sets anew
#define QOS_PACKET_LAYOUT                                                      \
    (PKTF_TYPE_MASK | PKTF_PAD_MASK | PKTF_VDP_LENGTH | PKTF_DATA_MASK |       \
     PKTF_PORTS_MASK | PKTF_PPPOE | PKTF_FRAME)

void XnStack::qos_lookup_signal(XnQosLookup *lookup)
{
    if (lookup->event) {
        KeSetEvent(lookup->event, EVENT_INCREMENT, FALSE);
    }
}

void XnStack::qos_time_now(LARGE_INTEGER *time)
{
    xnet_time_now(time);
    if (time->QuadPart == 0) {
        time->QuadPart = 1;
    }
}

DWORD XnStack::qos_time_usec_between(const LARGE_INTEGER *end,
                                     const LARGE_INTEGER *start)
{
    LARGE_INTEGER between;
    between.QuadPart = end->QuadPart - start->QuadPart;
    return (DWORD)xnet_time_to_usec(&between);
}

DWORD XnStack::qos_median(const DWORD *values, UINT count)
{
    const DWORD *middle = values + count / 2;
    if (count & 1) {
        return *middle;
    }
    return (middle[-1] + middle[0]) / 2;
}

void XnStack::qos_sort(DWORD *values, int count)
{
    // a shell sort of gaps 1, 4, 13, 40, ..., from the least above count / 9.
    // a gap above 1 sorts only the values at its multiples. the last pass, of
    // gap 1, sorts them all
    int gap = 1;
    while (gap <= count / 9) {
        gap = 3 * gap + 1;
    }
    for (; gap > 0; gap /= 3) {
        for (int i = gap; i < count; i += gap) {
            DWORD value = values[i];
            int j;
            for (j = i; j >= gap && values[j - gap] > value; j -= gap) {
                values[j] = values[j - gap];
            }
            values[j] = value;
        }
    }
}

// bits per second
#define QOS_RATE_MAX 10000000 // the most a pair's rate is taken as
#define QOS_RATE_SPAN 5000

DWORD XnStack::qos_target_bits_per_sec(XnQosLookup *lookup, XnQosTarget *target,
                                       BOOL down)
{
    DWORD *sample = lookup->samples;
    XnQosProbe *probe = target->probes;
    UINT probes_max = lookup->probes_max;
    DWORD bits;
    if (target->secure) {
        bits = down ? QOS_WIRE_BITS(QOS_SECURE_REPLY_SIZE)
                    : QOS_WIRE_BITS(QOS_SECURE_PROBE_SIZE);
    } else {
        bits = down ? QOS_WIRE_BITS(QOS_REPLY_SIZE)
                    : QOS_WIRE_BITS(QOS_PROBE_SIZE);
    }
    // a pair's rate is its second's bits over the spacing between the two
    for (UINT i = 0; i < probes_max; i++, probe++) {
        DWORD spacing = down ? probe->spacing_down : probe->spacing_up;
        if (spacing > 0) {
            DWORD probe_bits = bits;
            if (!down && (lookup->flags & QOS_LOOKUP_PADDED) &&
                target->secure && (i & 1)) {
                probe_bits += QOS_PROBE_PADDING * 8;
            }
            DWORD rate = MulDiv(probe_bits, USEC_PER_SECOND, spacing);
            if (rate >= QOS_RATE_MAX) {
                rate = QOS_RATE_MAX;
            }
            *sample++ = rate;
        }
    }
    UINT count = sample - lookup->samples;
    sample = lookup->samples;
    qos_sort(sample, count);
    // @bug memory: with no spacing measured, count is 0 and qos_median returns
    // the mean of sample[-1], outside the samples, and a stale sample[0]
    if (count <= 2) {
        return qos_median(sample, count);
    }

    XnQosRateGroup *group = lookup->groups - 1;
    UINT groups = 0;
    DWORD limit = 0;
    for (UINT i = 0; i < count; i++, sample++) {
        DWORD rate = *sample;
        if (rate >= limit) {
            if (groups > 0) {
                group->rate /= group->count;
            }
            group++;
            groups++;
            group->distance = 0;
            group->rate = rate;
            group->count = 1;
            limit = rate + QOS_RATE_SPAN;
        } else {
            group->rate += rate;
            group->count++;
        }
    }
    group->rate /= group->count;
    group = lookup->groups;
    if (groups == 1) {
        return group->rate;
    }

    // the answer is the median mean of the groups of least distance
    unsigned __int64 least = ~0UI64;
    for (UINT i = 0; i < groups; i++) {
        for (UINT j = 0; j < groups; j++) {
            DWORD distance = group[i].rate > group[j].rate
                                 ? group[i].rate - group[j].rate
                                 : group[j].rate - group[i].rate;
            group[i].distance += (unsigned __int64)distance * group[j].count;
        }
        if (least > group[i].distance) {
            least = group[i].distance;
        }
    }
    sample = lookup->samples;
    XnQosRateGroup *at = group;
    for (UINT i = 0; i < groups; i++, at++) {
        if (at->distance == least) {
            *sample++ = at->rate;
        }
    }
    return qos_median(lookup->samples, sample - lookup->samples);
}

void XnStack::qos_listener_send_reply(XnQosListener *listener,
                                      LIST_ENTRY *entry)
{
    XnQosRequest *request = CONTAINING_RECORD(entry, XnQosRequest, link);
    XnQosPacket *first = listener->first;
    XnQosPacket *second = listener->second;
    first->flags &= ~(PKTF_FRAME | PKTF_PPPOE);
    XnKeyReg *key = listener->key;
    XnIpHeader *ip = (XnIpHeader *)first->data;
    XnEspHeader *esp = (XnEspHeader *)(ip + 1);
    BOOL data = !listener->enabled || request->state == QOS_REQUEST_DATA;
    UINT data_size = data ? listener->data_size : 0;
    UINT padded_size = ESP_PADDED_SIZE(data_size);
    UINT msg_size = sizeof(XnQosReplyMsg) + padded_size;
    UINT packet_size = QOS_HEADERS_SIZE + msg_size;
    first->size = (WORD)packet_size;
    if (XNetXnKidIsSystemLink(&key->xnkid)) {
        first->flags |= PKTF_FRAME;
        XnEnetHeader *enet = (XnEnetHeader *)first->enet_header();
        memcpy(enet->dst, request->enet_addr, ENET_ADDR_SIZE);
        memcpy(enet->src, enet_addr, ENET_ADDR_SIZE);
        enet->type = ENET_TYPE_IP;
        esp->udp.src_port = XNET_PORT_SECURE_DEFAULT;
    } else {
        esp->udp.src_port = secure_port;
    }
    ip_header_fill(first, request->addr, IPPROTO_UDP);
    ip->src =
        request->addr == IPADDR_SYSTEM_LINK ? IPADDR_SYSTEM_LINK : addr.value;
    esp->udp.dst_port = request->port;
    esp->spi = 0;
    XnQosReplyMsg *msg = (XnQosReplyMsg *)(esp + 1);
    msg->reserved = 0;
    msg->length = (WORD)msg_size;
    msg->type = KEYEX_QOS_REPLY;
    memcpy(msg->id, request->id, sizeof(msg->id));
    msg->target = request->target;
    msg->probe = request->probe;
    msg->flags =
        (listener->enabled ? 0 : QOS_MSG_DISABLED) | (data ? QOS_MSG_DATA : 0);
    msg->padding = (BYTE)(padded_size - data_size);
    if (padded_size > 0) {
        memcpy(msg + 1, listener->data, data_size);
        des_crypt(XC_SERVICE_ENCRYPT, key->des, sizeof(key->des), msg->id,
                  (BYTE *)(msg + 1), padded_size);
    }
    LARGE_INTEGER now;
    qos_time_now(&now);
    msg->delay = qos_time_usec_between(&now, &request->first);
    msg->spacing = 0;
    xnet_hmac_digest(key->hmac, sizeof(key->hmac), (BYTE *)msg,
                     offsetof(XnQosReplyMsg, digest), (BYTE *)(msg + 1),
                     padded_size, msg->digest, sizeof(msg->digest));
    if (!data) {
        second->flags &= ~(PKTF_FRAME | PKTF_PPPOE);
        second->size = (WORD)packet_size;
        if (first->flags & PKTF_FRAME) {
            second->flags |= PKTF_FRAME;
            memcpy(second->enet_header(), first->enet_header(),
                   ENET_HEADER_SIZE);
        }
        memcpy(second->data, ip, packet_size);
        XnQosReplyMsg *copy =
            (XnQosReplyMsg *)(second->data + QOS_HEADERS_SIZE);
        copy->flags |=
            QOS_MSG_SECOND | (listener->data_size ? 0 : QOS_MSG_NO_DATA);
        copy->delay = qos_time_usec_between(&now, &request->second);
        copy->spacing =
            qos_time_usec_between(&request->second, &request->first);
        xnet_hmac_digest(key->hmac, sizeof(key->hmac), (BYTE *)copy,
                         offsetof(XnQosReplyMsg, digest), 0, 0, copy->digest,
                         sizeof(copy->digest));
    }
    first->sending = TRUE;
    ip_xmit(first, 0);
    if (!data) {
        second->sending = TRUE;
        ip_xmit(second, 0);
    }
}

void XnStack::qos_listener_pace(XnQosListener *listener)
{
    DWORD tick = TIMER_INFINITE;
    LIST_ENTRY *entry = listener->wait.Flink;
    if (entry != &listener->wait && !listener->first->sending &&
        !listener->second->sending) {
        XnQosRequest *request = CONTAINING_RECORD(entry, XnQosRequest, link);
        BOOL data = !listener->enabled || request->state == QOS_REQUEST_DATA;
        UINT bits = data ? ESP_PADDED_SIZE(listener->data_size) * 8 +
                               QOS_WIRE_BITS(QOS_REPLY_SIZE)
                         : 2 * QOS_WIRE_BITS(QOS_REPLY_SIZE);
        DWORD kernel_now = KeTickCount;
        DWORD next = listener->next_send;
        DWORD latest = kernel_ticks + MSEC_PER_TICK;
        if ((LONG)(next - kernel_now) < 0) {
            next = kernel_now;
        }
        // a reply due after the clock's next tick is looked at again then
        if ((LONG)(latest - next) < 0) {
            tick = ticks + 1;
        } else {
            listener->next_send =
                bits * MSEC_PER_SECOND / listener->bits_per_sec + next;
            RemoveEntryList(entry);
            entry->Flink = 0;
            qos_listener_send_reply(listener, entry);
            request->state = QOS_REQUEST_FREE;
        }
    }
    timer_set(&listener->timer, tick);
}

void XnStack::qos_target_send_probe(XnQosLookup *lookup, XnQosTarget *target)
{
    XnQosPacket *first = lookup->first;
    XnQosPacket *second = lookup->second;
    XnIpHeader *ip = (XnIpHeader *)first->data;
    XnEspHeader *esp = (XnEspHeader *)(ip + 1);
    first->flags = (first->flags & ~QOS_PACKET_LAYOUT) | PKTF_TYPE_UDP;
    BOOL pair = lookup->probes_max > 0 && target->state != QOS_TARGET_DATA;
    first->size = QOS_PROBE_SIZE;
    ip_header_fill(first, 0, IPPROTO_UDP);
    if (XNetXnKidIsOnlinePeer(&target->xnkid)) {
        ip->src = addr;
        ip->dst = target->reply_addr;
        esp->udp.src_port = secure_port;
        esp->udp.dst_port = target->reply_port;
    } else {
        first->flags |= PKTF_FRAME;
        XnEnetHeader *enet = (XnEnetHeader *)first->enet_header();
        memcpy(enet->dst, target->xnaddr.abEnet, ENET_ADDR_SIZE);
        memcpy(enet->src, enet_addr, ENET_ADDR_SIZE);
        enet->type = ENET_TYPE_IP;
        ip->src = IPADDR_SYSTEM_LINK;
        ip->dst = IPADDR_SYSTEM_LINK;
        esp->udp.src_port = XNET_PORT_SECURE_DEFAULT;
        esp->udp.dst_port = XNET_PORT_SECURE_DEFAULT;
    }
    esp->spi = 0;
    XnQosProbeMsg *msg = (XnQosProbeMsg *)(esp + 1);
    msg->reserved = 0;
    msg->length = sizeof(*msg);
    msg->type = KEYEX_QOS_PROBE;
    memcpy(msg->id, lookup->id, sizeof(msg->id));
    msg->target = (WORD)(target - lookup->targets);
    msg->probe = (BYTE)target->probes_sent++;
    msg->flags = pair ? 0 : QOS_MSG_ALONE;
    memcpy(&msg->xnkid, &target->xnkid, sizeof(msg->xnkid));
    msg->xnaddr = target->xnaddr_encrypted;
    msg->status = target->status_encrypted;
    lookup->result.axnqosinfo[msg->target].cProbesXmit =
        (WORD)target->probes_sent;
    xnet_hmac_digest(target->hmac_key, sizeof(target->hmac_key), (BYTE *)msg,
                     offsetof(XnQosProbeMsg, digest), (BYTE *)(msg + 1),
                     msg->length - sizeof(*msg), msg->digest,
                     sizeof(msg->digest));
    if (pair) {
        second->flags = (second->flags & ~QOS_PACKET_LAYOUT) | PKTF_TYPE_UDP;
        second->size = QOS_PROBE_SIZE;
        if (first->flags & PKTF_FRAME) {
            second->flags |= PKTF_FRAME;
            memcpy(second->enet_header(), first->enet_header(),
                   ENET_HEADER_SIZE);
        }
        memcpy(second->data, ip, QOS_PROBE_SIZE);
        XnQosProbeMsg *copy =
            (XnQosProbeMsg *)(second->data + QOS_HEADERS_SIZE);
        copy->flags = QOS_MSG_SECOND;
        xnet_hmac_digest(target->hmac_key, sizeof(target->hmac_key),
                         (BYTE *)copy, offsetof(XnQosProbeMsg, digest),
                         (BYTE *)(copy + 1), copy->length - sizeof(*copy),
                         copy->digest, sizeof(copy->digest));
        qos_time_now(&target->probes[msg->probe].sent);
    }
    first->sending = TRUE;
    ip_xmit(first, 0);
    if (pair) {
        second->sending = TRUE;
        ip_xmit(second, 0);
    }
}

void XnStack::qos_target_send_connect(XnQosLookup *lookup, XnQosTarget *target)
{
    XnQosPacket *packet = lookup->connect;
    XnIpHeader *ip = (XnIpHeader *)packet->data;
    packet->flags =
        (packet->flags & ~QOS_PACKET_LAYOUT) | PKTF_TYPE_ESP |
        ((QOS_CONNECT_PADDED_SIZE - QOS_CONNECT_DATA_SIZE) << PKTF_PAD_SHIFT) |
        ((QOS_CONNECT_PADDED_SIZE / ESP_BLOCK_SIZE) << PKTF_DATA_SHIFT);
    // esp_xmit fills in the destination and the protocol
    ip_header_fill(packet, logon_assoc->spi, 0);
    XnQosConnect *connect = (XnQosConnect *)((BYTE *)ip + QOS_HEADERS_SIZE);
    connect->header.type = SEC_MSG_KEYEX;
    connect->header.length = sizeof(*connect);
    memcpy(connect->online_id, target->xnaddr.abOnline,
           sizeof(connect->online_id));
    XnKeyExRelayMsg *msg = &connect->relay;
    msg->reserved = 0;
    msg->header.type = KEYEX_RELAY_REQUEST;
    msg->header.length = sizeof(*msg);
    memcpy(&msg->xnkid, &target->xnkid, sizeof(msg->xnkid));
    memcpy(msg->nonce, lookup->id, sizeof(msg->nonce));
    msg->spi.value = target - lookup->targets;
    msg->online_addr = logon_assoc->server_info.online_addr.s_addr;
    // the target reaches this console at the port the gateway maps, or else at
    // the one the logon server sees
    const WORD *port = &nat_port;
    if (*port == 0 || !(addressing_flags & ADDRESSING_NAT_PORT_SET)) {
        port = &logon_assoc->server_info.online_port;
    }
    msg->online_port = *port;
    msg->flags = KEYEX_RELAY_QOS;
    xnet_hmac_digest(target->hmac_key, sizeof(target->hmac_key), (BYTE *)msg,
                     offsetof(XnKeyExRelayMsg, hmac), (BYTE *)(msg + 1), 0,
                     msg->hmac, sizeof(msg->hmac));
    packet->sending = TRUE;
    esp_xmit(packet, logon_assoc, 0);
    qos_target_send_probe(lookup, target);
}

void XnStack::qos_target_send_secure_probe(XnQosLookup *lookup,
                                           XnQosTarget *target)
{
    XnQosPacket *first = lookup->first;
    XnQosPacket *second = lookup->second;
    XnSecAssoc *assoc = target->assoc;
    UINT padding =
        (lookup->flags & QOS_LOOKUP_PADDED) && (target->probes_sent & 1)
            ? QOS_PROBE_PADDING
            : 0;
    DWORD layout =
        ((sizeof(XnQosSecureProbe) + padding) << (PKTF_DATA_SHIFT - 3)) &
        ~(0xff & ~PKTF_TYPE_ESP);
    first->flags = (first->flags & ~QOS_PACKET_LAYOUT) | layout | PKTF_TYPE_ESP;
    first->size = (WORD)(QOS_SECURE_PROBE_SIZE + padding);
    XnIpHeader *ip = (XnIpHeader *)first->data;
    BOOL pair = lookup->probes_max > 0 && target->state != QOS_TARGET_DATA;
    // esp_xmit fills in the destination and the protocol
    ip_header_fill(first, assoc->spi, 0);
    XnQosSecureProbe *msg = (XnQosSecureProbe *)((BYTE *)ip + QOS_HEADERS_SIZE);
    msg->length = (WORD)(sizeof(XnQosSecureProbe) + padding);
    msg->type = SEC_MSG_QOS_PROBE;
    memcpy(msg->id, lookup->id, sizeof(msg->id));
    msg->target = (WORD)(target - lookup->targets);
    msg->probe = (BYTE)target->probes_sent++;
    msg->flags = pair ? 0 : QOS_MSG_ALONE;
    if (padding) {
        memset(msg + 1, 0, padding);
    }
    lookup->result.axnqosinfo[msg->target].cProbesXmit =
        (WORD)target->probes_sent;
    if (pair) {
        second->flags =
            (second->flags & ~QOS_PACKET_LAYOUT) | layout | PKTF_TYPE_ESP;
        second->size = (WORD)(QOS_SECURE_PROBE_SIZE + padding);
        memcpy(second->enet_header(), first->enet_header(), ENET_HEADER_SIZE);
        memcpy(second->data, first->data, QOS_SECURE_PROBE_SIZE + padding);
        ((XnQosSecureProbe *)(second->ip_body() + sizeof(XnEspHeader)))->flags =
            QOS_MSG_SECOND;
        qos_time_now(&target->probes[msg->probe].sent);
    }
    first->sending = TRUE;
    esp_xmit(first, assoc, 0);
    if (pair) {
        second->sending = TRUE;
        esp_xmit(second, assoc, 0);
    }
}

#define USEC_PER_MSEC 1000
// maximum round-trip time in milliseconds, also used if no reply arrived
#define QOS_RTT_MAX 0xffff

void XnStack::qos_target_fill_info(XnQosLookup *lookup, XnQosTarget *target)
{
    XNQOSINFO *info = &lookup->result.axnqosinfo[target - lookup->targets];
    info->wRttMinInMsecs = QOS_RTT_MAX;
    info->wRttMedInMsecs = QOS_RTT_MAX;
    if (target->probes_answered > 0) {
        DWORD *sample = lookup->samples;
        XnQosProbe *probe = target->probes;
        UINT probes_max = lookup->probes_max;
        for (UINT i = 0; i < probes_max; i++, probe++) {
            if (probe->rtt_first > 0) {
                *sample++ = probe->rtt_first;
            }
            if (probe->rtt_second > 0) {
                *sample++ = probe->rtt_second;
            }
        }
        UINT count = sample - lookup->samples;
        if (count != 0) {
            if (count > 1) {
                qos_sort(lookup->samples, count);
            }
            // rounded to the nearest millisecond
            DWORD median =
                (qos_median(lookup->samples, count) + USEC_PER_MSEC / 2) /
                USEC_PER_MSEC;
            if (median >= QOS_RTT_MAX) {
                median = QOS_RTT_MAX;
            }
            info->wRttMedInMsecs = (WORD)median;
            DWORD least =
                (lookup->samples[0] + USEC_PER_MSEC / 2) / USEC_PER_MSEC;
            if (least >= QOS_RTT_MAX) {
                least = QOS_RTT_MAX;
            }
            info->wRttMinInMsecs = (WORD)least;
        }
        info->dwUpBitsPerSec = qos_target_bits_per_sec(lookup, target, FALSE);
        info->dwDnBitsPerSec = qos_target_bits_per_sec(lookup, target, TRUE);
        if (info->dwUpBitsPerSec > rate_limit && rate_limit > 0) {
            info->dwUpBitsPerSec = rate_limit;
        }
    }
}

void XnStack::qos_target_complete(XnQosLookup *lookup, XnQosTarget *target)
{
    XNQOSINFO *info = &lookup->result.axnqosinfo[target - lookup->targets];
    if (!(info->bFlags & XNET_XNQOSINFO_COMPLETE)) {
        qos_target_fill_info(lookup, target);
        info->bFlags |= XNET_XNQOSINFO_COMPLETE;
    }
    lookup->result.cxnqosPending--;
    qos_lookup_signal(lookup);
}

void XnStack::qos_packet_free(XnPacket *packet)
{
    if (packet == 0) {
        return;
    }
    XnQosPacket *qos_packet = (XnQosPacket *)packet;
    if (qos_packet->sending) {
        qos_packet->unk_18 = 0;
        packet->complete = &XnStack::packet_free;
    } else {
        packet_free(packet);
    }
}

void XnStack::qos_listener_recv_probe(XnPacket *packet, XnIpAddr src,
                                      WORD src_port, BYTE *data, UINT size)
{
    LARGE_INTEGER now;
    qos_time_now(&now);
    XnQosProbeMsg *msg = (XnQosProbeMsg *)data;
    if (msg->length < sizeof(*msg) || size < sizeof(*msg)) {
        return;
    }
    XnKeyReg *key = key_reg_lookup(&msg->xnkid);
    if (key == 0) {
        return;
    }
    XnQosListener *listener = key->qos_listener;
    if (listener == 0) {
        return;
    }
    if (!xnet_hmac_verify(key->hmac, sizeof(key->hmac), data,
                          offsetof(XnQosProbeMsg, digest), data + sizeof(*msg),
                          msg->length - sizeof(*msg), msg->digest,
                          sizeof(msg->digest))) {
        return;
    }
    des_crypt(XC_SERVICE_DECRYPT, key->des, sizeof(key->des), msg->id,
              (BYTE *)&msg->xnaddr, sizeof(msg->xnaddr) + sizeof(msg->status));
    if (msg->status != 0) {
        return;
    }
    // on the system link the Ethernet address alone will do
    XNADDR xnaddr;
    title_xnaddr_get(&xnaddr);
    if (memcmp(&xnaddr, &msg->xnaddr, sizeof(xnaddr)) != 0) {
        if (!XNetXnKidIsSystemLink(&msg->xnkid)) {
            return;
        }
        if (memcmp(xnaddr.abEnet, msg->xnaddr.abEnet, ENET_ADDR_SIZE) != 0) {
            return;
        }
    }
    UINT count = listener->request_count;
    XnQosRequest *request = (XnQosRequest *)(listener + 1);
    XnQosRequest *available = 0;
    XnQosRequest *matching = 0;
    DWORD pair_since = ticks - params.qos_pair_wait_seconds * TICKS_PER_SECOND;
    if (msg->flags & QOS_MSG_SECOND) {
        for (; count > 0; count--, request++) {
            if (request->probe >= msg->probe &&
                request->target == msg->target &&
                memcmp(request->id, msg->id, sizeof(request->id)) == 0) {
                if (request->probe != msg->probe ||
                    request->state != QOS_REQUEST_FIRST ||
                    request->tick < pair_since) {
                    return;
                }
                // @hack spelling: the pair is taken here before goto reply. a
                // break and a test of count after the loop avoid the jump
                request->second = now;
                request->state = QOS_REQUEST_PAIR;
                goto reply;
            }
        }
        return;
    } else {
        // a request that waited too long is freed, and so is an unpaired first
        // of the probe's target. the probe takes its target's request for data,
        // or else its target's first free request, or else the oldest of the
        // free requests and its target's pairs. a pair never displaces a free
        // request met before it
        DWORD reply_since = ticks - params.qos_probe_timeout_seconds *
                                        params.qos_probe_retries *
                                        TICKS_PER_SECOND;
        for (; count > 0; count--, request++) {
            if (request->state == QOS_REQUEST_FIRST &&
                request->tick < pair_since) {
                request->state = QOS_REQUEST_FREE;
            }
            if (request->state > QOS_REQUEST_FIRST &&
                request->tick < reply_since) {
                RemoveEntryList(&request->link);
                request->link.Flink = 0;
                request->state = QOS_REQUEST_FREE;
            }
            if (request->state == QOS_REQUEST_FREE &&
                (available == 0 || available->tick > request->tick)) {
                available = request;
            }
            if (request->target == msg->target &&
                memcmp(request->id, msg->id, sizeof(request->id)) == 0) {
                if (request->probe >= msg->probe) {
                    return;
                }
                if (request->state == QOS_REQUEST_FIRST) {
                    request->state = QOS_REQUEST_FREE;
                }
                if (request->state == QOS_REQUEST_FREE) {
                    if (matching == 0) {
                        matching = request;
                    }
                } else if (request->state == QOS_REQUEST_DATA) {
                    matching = request;
                } else if (available == 0 ||
                           (available->state == QOS_REQUEST_PAIR &&
                            available->tick > request->tick)) {
                    available = request;
                }
            }
        }
        request = matching ? matching : available;
        if (request == 0) {
            return;
        }
        memcpy(request->id, msg->id, sizeof(request->id));
        request->tick = ticks;
        request->target = msg->target;
        request->probe = msg->probe;
        if (msg->flags & QOS_MSG_ALONE) {
            if (request->state == QOS_REQUEST_DATA) {
                return;
            }
            if (request->state == QOS_REQUEST_PAIR) {
                RemoveEntryList(&request->link);
                request->link.Flink = 0;
            }
            request->state = QOS_REQUEST_DATA;
        } else {
            if (request->state > QOS_REQUEST_FIRST) {
                RemoveEntryList(&request->link);
                request->link.Flink = 0;
            }
            request->state = QOS_REQUEST_FIRST;
            request->first = now;
            return;
        }
    }
reply:
    request->addr = src;
    request->port = src_port;
    memcpy(request->enet_addr, ((XnEnetHeader *)packet->enet_header())->src,
           ENET_ADDR_SIZE);
    InsertTailList(&listener->wait, &request->link);
    qos_listener_pace(listener);
}

void XnStack::qos_listener_free(XnQosListener *listener)
{
    if (listener == 0) {
        return;
    }
    qos_packet_free(listener->first);
    qos_packet_free(listener->second);
    timer_set(&listener->timer, TIMER_INFINITE);
    ExFreePool(listener);
}

void XnStack::qos_target_set_state(XnQosLookup *lookup, XnQosTarget *target,
                                   BYTE state)
{
    BYTE old = target->state;
    BYTE repeat = target->repeats + 1;
    UINT repeats = old == state ? repeat : 0U;
    target->state = state;
    target->repeats = (BYTE)repeats;
    if (target->link.Flink) {
        RemoveEntryList(&target->link);
        target->link.Flink = 0;
    }
    switch (state) {
    case QOS_TARGET_PROBE_BEFORE_CONNECT:
    case QOS_TARGET_CONNECT:
    case QOS_TARGET_PROBE:
    case QOS_TARGET_DATA:
        InsertTailList(&lookup->wait, &target->link);
        break;
    case QOS_TARGET_DONE:
        if (old != state) {
            qos_target_complete(lookup, target);
        }
        break;
    }
}

void XnStack::qos_lookup_step(XnQosLookup *lookup)
{
    DWORD tick = TIMER_INFINITE;
    DWORD now = ticks;
    while (!IsListEmpty(&lookup->pending)) {
        XnQosTarget *target =
            CONTAINING_RECORD(lookup->pending.Flink, XnQosTarget, link);
        if (now < target->tick) {
            break;
        }
        RemoveEntryList(&target->link);
        target->link.Flink = 0;
        switch (target->state) {
        case QOS_TARGET_PROBE_BEFORE_CONNECT:
            qos_target_set_state(lookup, target, QOS_TARGET_CONNECT);
            break;
        case QOS_TARGET_CONNECT:
            if (target->repeats < params.qos_connect_retries) {
                qos_target_set_state(lookup, target, QOS_TARGET_CONNECT);
            } else {
                qos_target_set_state(lookup, target, QOS_TARGET_DONE);
            }
            break;
        case QOS_TARGET_PROBE:
            if (target->probes_sent < lookup->probes_max &&
                (target->probes_answered > 0 ||
                 target->repeats < params.qos_probe_retries)) {
                qos_target_set_state(lookup, target, QOS_TARGET_PROBE);
            } else {
                qos_target_set_state(lookup, target, QOS_TARGET_DONE);
            }
            break;
        case QOS_TARGET_DATA:
            if (target->repeats < params.qos_data_retries) {
                qos_target_set_state(lookup, target, QOS_TARGET_DATA);
            } else {
                qos_target_set_state(lookup, target, QOS_TARGET_DONE);
            }
            break;
        }
    }
    while (!IsListEmpty(&lookup->wait)) {
        XnQosTarget *target =
            CONTAINING_RECORD(lookup->wait.Flink, XnQosTarget, link);
        if (XNetXnKidIsOnlinePeer(&target->xnkid) &&
            logon_state != LOGON_DONE) {
            qos_target_set_state(lookup, target, QOS_TARGET_DONE);
            continue;
        }
        if ((lookup->connect && lookup->connect->sending) ||
            lookup->first->sending || lookup->second->sending) {
            break;
        }
        BOOL pair = lookup->probes_max > 0 && target->state != QOS_TARGET_DATA;
        DWORD bits;
        DWORD timeout;
        if (target->state == QOS_TARGET_CONNECT) {
            bits = QOS_WIRE_BITS(QOS_CONNECT_SIZE) +
                   QOS_WIRE_BITS(QOS_PROBE_SIZE) +
                   (pair ? QOS_WIRE_BITS(QOS_PROBE_SIZE) : 0);
            timeout = params.qos_connect_timeout_seconds;
        } else if (target->secure) {
            bits = QOS_WIRE_BITS(QOS_SECURE_PROBE_SIZE) +
                   (pair ? QOS_WIRE_BITS(QOS_SECURE_PROBE_SIZE) : 0);
            timeout = params.qos_probe_timeout_seconds;
        } else {
            bits = QOS_WIRE_BITS(QOS_PROBE_SIZE) +
                   (pair ? QOS_WIRE_BITS(QOS_PROBE_SIZE) : 0);
            timeout = params.qos_probe_timeout_seconds;
        }
        DWORD next = lookup->next_send;
        DWORD latest = kernel_ticks + MSEC_PER_TICK;
        DWORD kernel_now = KeTickCount;
        if ((LONG)(next - kernel_now) < 0) {
            next = kernel_now;
        }
        if ((LONG)(latest - next) < 0) {
            tick = now + 1;
            break;
        }
        lookup->next_send =
            bits * MSEC_PER_SECOND / lookup->bits_per_sec + next;
        if (target->state == QOS_TARGET_CONNECT) {
            qos_target_send_connect(lookup, target);
        } else if (target->secure) {
            qos_target_send_secure_probe(lookup, target);
        } else {
            qos_target_send_probe(lookup, target);
        }
        RemoveEntryList(&target->link);
        target->link.Flink = 0;
        target->tick = now + timeout * TICKS_PER_SECOND;
        // pending is kept in the order of its ticks
        LIST_ENTRY *at = &lookup->pending;
        LIST_ENTRY *first = at->Flink;
        if (first != at &&
            target->tick > CONTAINING_RECORD(first, XnQosTarget, link)->tick) {
            at = lookup->pending.Blink;
            while (target->tick <
                   CONTAINING_RECORD(at, XnQosTarget, link)->tick) {
                at = at->Blink;
            }
            // @hack spelling: this arm links target by hand. one
            // InsertHeadList(at, ...) after the if could serve both arms
            target->link.Flink = at->Flink;
            target->link.Blink = at;
            at->Flink->Blink = &target->link;
            at->Flink = &target->link;
        } else {
            InsertHeadList(&lookup->pending, &target->link);
        }
        break;
    }
    if (!IsListEmpty(&lookup->pending)) {
        DWORD due =
            CONTAINING_RECORD(lookup->pending.Flink, XnQosTarget, link)->tick;
        if (tick > due) {
            tick = due;
        }
    }
    timer_set(&lookup->timer, tick);
}

void XnStack::qos_lookup_recv_reply(XnPacket *packet, XnIpAddr src,
                                    WORD src_port, BYTE *data, UINT size)
{
    LARGE_INTEGER now;
    qos_time_now(&now);
    XnQosReplyMsg *msg = (XnQosReplyMsg *)data;
    if (msg->length < sizeof(*msg)) {
        return;
    }
    XnQosLookup *lookup = qos_lookups;
    while (lookup && memcmp(lookup->id, msg->id, sizeof(lookup->id)) != 0) {
        lookup = lookup->next;
    }
    if (lookup == 0 || msg->target >= lookup->target_count) {
        return;
    }
    XnQosTarget *target = &lookup->targets[msg->target];
    if (target->state == QOS_TARGET_IDLE || target->state == QOS_TARGET_DONE ||
        target->secure) {
        return;
    }
    BOOL carries_data = msg->flags & QOS_MSG_DATA;
    if (lookup->probes_max == 0 && !carries_data) {
        return;
    }
    if (msg->padding > (carries_data ? ESP_BLOCK_SIZE - 1 : 0)) {
        return;
    }
    UINT padded_size = msg->length - sizeof(*msg);
    UINT data_size = padded_size - msg->padding;
    if (!carries_data) {
        if (padded_size > 0) {
            return;
        }
    } else if (msg->padding > padded_size ||
               padded_size % ESP_BLOCK_SIZE != 0 ||
               data_size > params.startup.cfgQosDataLimitDiv4 * 4U) {
        return;
    }
    BYTE *reply_data = (BYTE *)(msg + 1);
    if (!xnet_hmac_verify(target->hmac_key, sizeof(target->hmac_key), data,
                          offsetof(XnQosReplyMsg, digest), reply_data,
                          padded_size, msg->digest, sizeof(msg->digest))) {
        return;
    }
    if (padded_size > 0) {
        des_crypt(XC_SERVICE_DECRYPT, target->des_key, sizeof(target->des_key),
                  msg->id, reply_data, padded_size);
    }
    XNQOSINFO *info = &lookup->result.axnqosinfo[msg->target];
    if (carries_data) {
        info->bFlags |= XNET_XNQOSINFO_TARGET_CONTACTED;
        if (msg->flags & QOS_MSG_DISABLED) {
            info->bFlags |= XNET_XNQOSINFO_TARGET_DISABLED;
        }
        if (data_size > 0) {
            memcpy(target->data, reply_data, data_size);
            info->bFlags |= XNET_XNQOSINFO_DATA_RECEIVED;
        }
        qos_lookup_signal(lookup);
        info->pbData = target->data;
        info->cbData = (WORD)data_size;
        qos_target_set_state(lookup, target, QOS_TARGET_DONE);
        return;
    }
    UINT sent = lookup->probes_max < target->probes_sent ? lookup->probes_max
                                                         : target->probes_sent;
    if (msg->probe >= sent) {
        return;
    }
    XnQosProbe *probe = &target->probes[msg->probe];
    if (msg->flags & QOS_MSG_SECOND) {
        if (probe->second.QuadPart) {
            return;
        }
        probe->second = now;
        probe->rtt_second = qos_time_usec_between(&now, &probe->sent);
        probe->rtt_second -=
            probe->rtt_second < msg->delay ? probe->rtt_second : msg->delay;
        probe->spacing_up = msg->spacing;
        probe->rtt_second -= probe->rtt_second < probe->spacing_up
                                 ? probe->rtt_second
                                 : probe->spacing_up;
        if (!probe->first.QuadPart) {
            return;
        }
        probe->spacing_down = qos_time_usec_between(&now, &probe->first);
        probe->rtt_second -= probe->rtt_second < probe->spacing_down
                                 ? probe->rtt_second
                                 : probe->spacing_down;
        target->reply_addr = src.value;
        target->reply_port = src_port;
        target->probes_answered++;
        info->bFlags |= XNET_XNQOSINFO_TARGET_CONTACTED;
        qos_lookup_signal(lookup);
        // @bug arithmetic: cProbesRecv is a WORD but receives only the low byte
        // of the count. 256 answered pairs report zero
        info->cProbesRecv = (BYTE)target->probes_answered;
        if (target->probes_answered < lookup->probes_wanted &&
            target->probes_sent < lookup->probes_max) {
            qos_target_set_state(lookup, target, QOS_TARGET_PROBE);
        } else {
            qos_target_set_state(lookup, target,
                                 msg->flags & QOS_MSG_NO_DATA
                                     ? QOS_TARGET_DONE
                                     : QOS_TARGET_DATA);
        }
        qos_lookup_step(lookup);
    } else {
        if (probe->first.QuadPart || probe->second.QuadPart) {
            return;
        }
        probe->first = now;
        probe->rtt_first = qos_time_usec_between(&now, &probe->sent);
        probe->rtt_first -=
            probe->rtt_first < msg->delay ? probe->rtt_first : msg->delay;
    }
}

void XnStack::qos_lookup_recv_connect_reply(XnPacket *packet, XnIpAddr src,
                                            XnIpPort src_port, BYTE *data,
                                            UINT size)
{
    XnKeyExRelayMsg *msg = (XnKeyExRelayMsg *)data;
    XnQosLookup *lookup = qos_lookups;
    while (lookup && memcmp(lookup->id, msg->nonce, sizeof(lookup->id)) != 0) {
        lookup = lookup->next;
    }
    if (lookup == 0) {
        return;
    }
    DWORD index = msg->spi.value;
    if (index >= lookup->target_count) {
        return;
    }
    XnQosTarget *target = &lookup->targets[index];
    if (target->state != QOS_TARGET_CONNECT || target->secure) {
        return;
    }
    if (memcmp(&target->xnkid, &msg->xnkid, sizeof(target->xnkid)) != 0) {
        return;
    }
    if (!xnet_hmac_verify(target->hmac_key, sizeof(target->hmac_key), data,
                          offsetof(XnKeyExRelayMsg, hmac), (BYTE *)(msg + 1),
                          msg->header.length - sizeof(*msg), msg->hmac,
                          sizeof(msg->hmac))) {
        return;
    }
    target->reply_addr = src.value;
    target->reply_port = src_port.value;
    if (target->probes_sent < lookup->probes_max) {
        qos_target_set_state(lookup, target, QOS_TARGET_PROBE);
    } else {
        qos_target_set_state(lookup, target, QOS_TARGET_DATA);
    }
    qos_lookup_step(lookup);
}

void XnStack::qos_lookup_recv_secure_reply(XnPacket *packet, XnSecAssoc *assoc,
                                           BYTE *data, UINT size)
{
    LARGE_INTEGER now;
    qos_time_now(&now);
    XnQosSecureReply *msg = (XnQosSecureReply *)data;
    if (msg->length != size || size < sizeof(*msg)) {
        return;
    }
    XnQosLookup *lookup = qos_lookups;
    while (lookup && memcmp(lookup->id, msg->id, sizeof(lookup->id)) != 0) {
        lookup = lookup->next;
    }
    if (lookup == 0 || msg->target >= lookup->target_count) {
        return;
    }
    XnQosTarget *target = &lookup->targets[msg->target];
    if (!target->secure || target->assoc != assoc ||
        (target->state != QOS_TARGET_PROBE &&
         target->state != QOS_TARGET_DATA)) {
        return;
    }
    BOOL carries_data = msg->flags & QOS_MSG_DATA;
    if (lookup->probes_max == 0 && !carries_data) {
        return;
    }
    UINT data_size = size - sizeof(*msg);
    if (!carries_data) {
        if (data_size > 0) {
            return;
        }
    } else if (data_size > params.startup.cfgQosDataLimitDiv4 * 4U) {
        return;
    }
    XNQOSINFO *info = &lookup->result.axnqosinfo[msg->target];
    if (carries_data) {
        if (!(info->bFlags & XNET_XNQOSINFO_TARGET_CONTACTED)) {
            info->bFlags |= XNET_XNQOSINFO_TARGET_CONTACTED;
            qos_lookup_signal(lookup);
        }
        if (data_size > 0) {
            memcpy(target->data, msg + 1, data_size);
            info->bFlags |= XNET_XNQOSINFO_DATA_RECEIVED;
        }
        if (msg->flags & QOS_MSG_DISABLED) {
            info->bFlags |= XNET_XNQOSINFO_TARGET_DISABLED;
        }
        info->pbData = target->data;
        info->cbData = (WORD)data_size;
        qos_target_set_state(lookup, target, QOS_TARGET_DONE);
        return;
    }
    UINT sent = lookup->probes_max < target->probes_sent ? lookup->probes_max
                                                         : target->probes_sent;
    if (msg->probe >= sent) {
        return;
    }
    XnQosProbe *probe = &target->probes[msg->probe];
    if (msg->flags & QOS_MSG_SECOND) {
        if (probe->second.QuadPart) {
            return;
        }
        probe->second = now;
        probe->rtt_second = qos_time_usec_between(&now, &probe->sent);
        probe->rtt_second -=
            probe->rtt_second < msg->delay ? probe->rtt_second : msg->delay;
        probe->spacing_up = msg->spacing;
        probe->rtt_second -= probe->rtt_second < probe->spacing_up
                                 ? probe->rtt_second
                                 : probe->spacing_up;
        if (!probe->first.QuadPart) {
            return;
        }
        probe->spacing_down = qos_time_usec_between(&now, &probe->first);
        probe->rtt_second -= probe->rtt_second < probe->spacing_down
                                 ? probe->rtt_second
                                 : probe->spacing_down;
        target->probes_answered++;
        if (!(info->bFlags & XNET_XNQOSINFO_TARGET_CONTACTED)) {
            info->bFlags |= XNET_XNQOSINFO_TARGET_CONTACTED;
            qos_lookup_signal(lookup);
        }
        // @bug arithmetic: cProbesRecv is a WORD but receives only the low byte
        // of the count. 256 answered pairs report zero
        info->cProbesRecv = (BYTE)target->probes_answered;
        if ((lookup->flags & QOS_LOOKUP_PADDED) &&
            target->probes_answered == lookup->probes_wanted / 2) {
            qos_target_fill_info(lookup, target);
            info->bFlags |= XNET_XNQOSINFO_PARTIAL_COMPLETE;
            qos_lookup_signal(lookup);
        }
        if (target->probes_answered < lookup->probes_wanted &&
            target->probes_sent < lookup->probes_max) {
            qos_target_set_state(lookup, target, QOS_TARGET_PROBE);
        } else {
            qos_target_set_state(lookup, target,
                                 msg->flags & QOS_MSG_NO_DATA
                                     ? QOS_TARGET_DONE
                                     : QOS_TARGET_DATA);
        }
        qos_lookup_step(lookup);
    } else {
        if (probe->first.QuadPart || probe->second.QuadPart) {
            return;
        }
        probe->first = now;
        probe->rtt_first = qos_time_usec_between(&now, &probe->sent);
        probe->rtt_first -=
            probe->rtt_first < msg->delay ? probe->rtt_first : msg->delay;
    }
}

void XnStack::qos_sec_assoc_changed(XnSecAssoc *assoc)
{
    for (XnQosLookup *lookup = qos_lookups; lookup; lookup = lookup->next) {
        BOOL changed = FALSE;
        XnQosTarget *target = lookup->targets;
        UINT target_count = lookup->target_count;
        for (UINT i = 0; i < target_count; i++, target++) {
            if (target->assoc != assoc) {
                continue;
            }
            if (assoc->state == SEC_STATE_RESET) {
                if (target->state != QOS_TARGET_DONE) {
                    qos_target_set_state(lookup, target, QOS_TARGET_DONE);
                    changed = TRUE;
                }
                assoc->server_info.qos_refs--;
                target->assoc = 0;
            } else if (target->state == QOS_TARGET_WAIT_ASSOC) {
                qos_target_set_state(lookup, target,
                                     lookup->probes_max > 0 ? QOS_TARGET_PROBE
                                                            : QOS_TARGET_DATA);
                changed = TRUE;
            }
        }
        if (changed) {
            qos_lookup_step(lookup);
        }
    }
}
