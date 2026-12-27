// DNS: XNetDnsLookup's lookups, their queries and the answers that end them

#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winnt.h>
#include <winsockx.h>
#include <xboxkrnl.h>
#include "xnet/section.h"
#include "xnet/addr.h"
#include "xnet/base.h"
#include "xnet/stack.h"
#include "xnet/timer.h"
#include "xnet/wire.h"
#include "xnet/xnet.h"

#define DNS_NAME_MAX 255 // as DNS carries it, its 0 included
#define DNS_LABEL_MAX 63

// XnDnsHeader's flags, in host order
#define DNS_FLAG_QR 0x8000 // a response
#define DNS_FLAG_OPCODE_MASK 0x7800 // 0 for a standard query
#define DNS_FLAG_RD 0x0100 // recursion desired
#define DNS_FLAG_RCODE_MASK 0x000f
#define DNS_RCODE_NAME_ERROR 3 // the name does not exist

// host order
#define DNS_TYPE_A 1
#define DNS_CLASS_IN 1

// a name as DNS carries it: labels, each a byte of its length and then its
// bytes, and a 0 to end them
class XnDnsName
{
  public:
    XnDnsName()
    {
        labels[0] = 0;
    }
    // split host into labels at dots. a final dot is optional. an empty name,
    // an empty or overlong label, or an overlong name clears the result and
    // returns FALSE
    BOOL from_host(const char *host);
    // take the name at start, in the message from message to end. it returns
    // where the message goes on after the name. it returns null, with the name
    // empty, for a name that is malformed, too long or points forward
    const BYTE *parse(const BYTE *message, const BYTE *end, const BYTE *start);
    UINT size(); // the name's bytes, its 0 included
    // whether the names agree, case aside, as far as the shorter goes
    BOOL equals(const XnDnsName *other);

    // the last byte lies beyond DNS_NAME_MAX and stays unused
    BYTE labels[DNS_NAME_MAX + 1];
};

// a lookup, in a block of the pool with its name after it
struct XnDnsLookup {
    XnDnsLookup *next; // on the stack's dns_lookups
    XnTimer timer;
    XnDnsName *name;
    BYTE retries; // the times the timer has run out
    BYTE pending; // TRUE until the lookup is final
    WORD id; // its queries', in network order
    PKEVENT event; // to set once the lookup is final, or null
    XNDNS result; // the title's, until XNetDnsRelease
};

// a message's header, by RFC 1035's names. its words are in network order
struct XnDnsHeader {
    WORD id;
    WORD flags;
    WORD qdcount;
    WORD ancount;
    WORD nscount;
    WORD arcount;
};

// what follows a question's name
struct XnDnsQuestionTail {
    WORD qtype;
    WORD qclass;
};

BOOL XnDnsName::from_host(const char *host)
{
    BYTE *dot = labels;
    UINT host_length = strlen(host);
    // 2 more for the dot that goes before the host, and its 0
    if (host_length + 2 > DNS_NAME_MAX) {
        goto fail;
    }
    // each dot then becomes the length of the label after it
    labels[0] = '.';
    memcpy(labels + 1, host, host_length + 1);
    while (*dot) {
        BYTE *at = dot + 1;
        while (*at && *at != '.') {
            at++;
        }
        UINT label_length = at - dot - 1;
        if (label_length > DNS_LABEL_MAX) {
            // @hack redundant: the label's end cleared, which nothing reads
            *at = 0;
            goto fail;
        }
        if (label_length == 0 && *at) {
            goto fail;
        }
        *dot = label_length;
        dot = at;
    }
    if (labels[0] == 0) {
        goto fail;
    }
    return TRUE;
fail:
    labels[0] = 0;
    return FALSE;
}

// a length byte with both bits set begins a pointer. its other bits and the
// next byte are the offset in the message where the name goes on
#define DNS_POINTER 0xc0

const BYTE *XnDnsName::parse(const BYTE *message, const BYTE *end,
                             const BYTE *start)
{
    const BYTE *run = start;
    const BYTE *after = 0; // the byte past the first pointer
    BYTE *to = labels;
    const BYTE *last = labels + sizeof(labels) - 1;
    while (run >= message && run < end) {
        const BYTE *from = run;
        BYTE length = *from++;
        while ((length & DNS_POINTER) != DNS_POINTER) {
            if (length & DNS_POINTER) {
                goto fail;
            }
            // every byte goes before last, so that the name, its 0 included,
            // takes at most DNS_NAME_MAX bytes
            if (last - to <= length) {
                goto fail;
            }
            *to++ = length;
            if (length > 0) {
                // @bug memory: a label's bytes and the length byte after
                // them are not tested against end, nor a pointer's second byte
                // for lying past it. a message cut short is read past its end,
                // as far as DNS_NAME_MAX allows. dns_recv reads an answer's
                // fixed bytes past it too, but takes nothing from them
                memcpy(to, from, length);
                to += length;
                from += length;
                length = *from++;
            } else {
                return after ? after : from;
            }
        }
        if (end - from == 0) {
            break;
        }
        WORD offset = ((length & ~DNS_POINTER) << 8) | *from;
        if (after == 0) {
            after = from + 1;
        }
        // a pointer must lead back before this run, so that no name loops
        end = run;
        run = message + offset;
    }
fail:
    labels[0] = 0;
    return 0;
}

UINT XnDnsName::size()
{
    const BYTE *at = labels;
    UINT size = 1;
    while (*at) {
        size += *at + 1;
        at += *at + 1;
    }
    return size;
}

BOOL XnDnsName::equals(const XnDnsName *other)
{
    const BYTE *mine = labels;
    const BYTE *theirs = other->labels;
    while (*mine && *theirs) {
        if (*mine != *theirs) {
            return FALSE;
        }
        if (_strnicmp((const char *)mine + 1, (const char *)theirs + 1,
                      *mine) != 0) {
            return FALSE;
        }
        mine += *mine + 1;
        theirs += *theirs + 1;
    }
    // @bug logic: two names match when one begins the other. so an answer whose
    // question is a.b ends a lookup of a.b.c if it carries that lookup's id
    return TRUE;
}

void XnStack::dns_complete(XnDnsLookup *lookup, INT status)
{
    lookup->result.iStatus = status;
    lookup->pending = FALSE;
    timer_set(&lookup->timer, TIMER_INFINITE);
    if (lookup->event) {
        KeSetEvent(lookup->event, EVENT_INCREMENT, FALSE);
    }
}

INT XnStack::dns_release(XNDNS *result)
{
    XnDpcScope dpc;
    XnDnsLookup **link = &dns_lookups;
    XnDnsLookup *lookup;
    while ((lookup = *link) != 0) {
        if (result == &lookup->result) {
            break;
        }
        link = &lookup->next;
    }
    if (lookup == 0) {
        return WSAEINVAL;
    }
    timer_set(&lookup->timer, TIMER_INFINITE);
    if (lookup->event) {
        ObfDereferenceObject(lookup->event);
    }
    *link = lookup->next;
    pool_free(lookup);
    return 0;
}

#define DNS_SERVER_PORT 0x3500 // 53, in network order

void XnStack::dns_send(XnDnsLookup *lookup)
{
    UINT server_count = 0;
    while (server_count < sizeof(dns) / sizeof(dns[0]) &&
           dns[server_count] != 0) {
        server_count++;
    }
    if (server_count == 0) {
        dns_complete(lookup, WSAHOST_NOT_FOUND);
        return;
    }
    XnIpAddr server = dns[lookup->retries % server_count];
    UINT name_size = lookup->name->size();
    XnPacket *packet = packet_alloc(
        'uTEN', PKTF_INSECURE | PKTF_POOL_ALLOC | PKTF_TYPE_UDP,
        sizeof(XnDnsHeader) + name_size + sizeof(XnDnsQuestionTail), 0, 0, 0);
    if (packet == 0) {
        // @bug logic: the lookup's timer is not set again, so the query is
        // never sent again. a lookup whose first query finds no room stays
        // WSAEINPROGRESS for good, and its event is never set
        return;
    }
    XnUdpHeader *udp = (XnUdpHeader *)packet->ip_body();
    XnDnsHeader *header = (XnDnsHeader *)(udp + 1);
    BYTE *name = (BYTE *)(header + 1);
    udp->src_port = DNS_CLIENT_PORT;
    udp->dst_port = DNS_SERVER_PORT;
    memset(header, 0, sizeof(*header));
    header->id = lookup->id;
    header->flags = HTONS(DNS_FLAG_RD);
    header->qdcount = HTONS(1);
    memcpy(name, lookup->name->labels, name_size);
    XnDnsQuestionTail *tail = (XnDnsQuestionTail *)(name + name_size);
    tail->qtype = HTONS(DNS_TYPE_A);
    tail->qclass = HTONS(DNS_CLASS_IN);
    timer_set_within(&lookup->timer,
                     params.dns_timeout_seconds * TICKS_PER_SECOND);
    ip_send(packet, server, IPPROTO_UDP, 0);
}

// after an answer's name come its type, class, time to live and data's size
#define DNS_ANSWER_FIXED_SIZE                                                  \
    (sizeof(WORD) + sizeof(WORD) + sizeof(DWORD) + sizeof(WORD))

void XnStack::dns_recv(XnPacket *packet, BYTE *udp, UINT size)
{
    if (packet->flags & PKTF_BROADCAST) {
        return;
    }
    if (((XnIpHeader *)packet->data)->dst == IPADDR_BROADCAST) {
        return;
    }
    XnDnsHeader *header = (XnDnsHeader *)(udp + sizeof(XnUdpHeader));
    if (size < sizeof(XnDnsHeader)) {
        return;
    }
    WORD dns_flags = NTOHS(header->flags);
    if (!(dns_flags & DNS_FLAG_QR) || (dns_flags & DNS_FLAG_OPCODE_MASK)) {
        return;
    }
    if (header->qdcount != HTONS(1)) {
        return;
    }
    XnDnsLookup *lookup = dns_lookups;
    while (lookup && lookup->id != header->id) {
        lookup = lookup->next;
    }
    if (lookup == 0 || !lookup->pending) {
        return;
    }
    if ((dns_flags & DNS_FLAG_RCODE_MASK) == DNS_RCODE_NAME_ERROR) {
        dns_complete(lookup, WSAHOST_NOT_FOUND);
        return;
    }
    if ((dns_flags & DNS_FLAG_RCODE_MASK) != 0) {
        return;
    }
    const BYTE *end = (const BYTE *)header + size;
    const BYTE *at = (const BYTE *)(header + 1);
    XnDnsName name;
    // @hack redundant: at - end == 0, a test that parse makes itself
    if (at - end == 0) {
        return;
    }
    at = name.parse((const BYTE *)header, end, at);
    if (at == 0 || (UINT)(end - at) < sizeof(XnDnsQuestionTail)) {
        return;
    }
    at += sizeof(XnDnsQuestionTail);
    if (!name.equals(lookup->name)) {
        return;
    }
    UINT address_count = 0;
    WORD answers = NTOHS(header->ancount);
    // @hack spelling: test the unsigned answers count with <= 0. == 0 checks
    // the same case
    if (answers <= 0) {
        return;
    }
    DWORD *address = lookup->result.aina;
    do {
        at = name.parse((const BYTE *)header, end, at);
        if (at == 0 || (UINT)(end - at) < DNS_ANSWER_FIXED_SIZE) {
            return;
        }
        WORD type = *(const WORD *)at;
        at += sizeof(WORD);
        WORD record_class = *(const WORD *)at;
        at += sizeof(WORD) + sizeof(DWORD);
        WORD data_size = NTOHS(*(const WORD *)at);
        at += sizeof(WORD);
        if (end - at < data_size) {
            return;
        }
        if (NTOHS(type) == DNS_TYPE_A && NTOHS(record_class) == DNS_CLASS_IN &&
            data_size == sizeof(DWORD)) {
            address_count++;
            *address++ = *(const DWORD *)at;
            if (address_count ==
                sizeof(lookup->result.aina) / sizeof(lookup->result.aina[0])) {
                break;
            }
        }
        at += data_size;
    } while (--answers > 0);
    if (address_count == 0) {
        return;
    }
    lookup->result.cina = address_count;
    dns_complete(lookup, 0);
}

void XnStack::dns_timer(XnTimer *timer)
{
    XnDnsLookup *lookup = CONTAINING_RECORD(timer, XnDnsLookup, timer);
    if (++lookup->retries >= params.dns_retries) {
        dns_complete(lookup, WSAETIMEDOUT);
    } else {
        dns_send(lookup);
    }
}

INT XnStack::dns_lookup(const char *host, HANDLE event, XNDNS **result)
{
    XnDnsName name;
    if (!name.from_host(host)) {
        return WSAEFAULT;
    }
    UINT name_size = name.size();
    XnDnsLookup *lookup = (XnDnsLookup *)pool_alloc_zeroed(
        sizeof(XnDnsLookup) + name_size, 'tTEN');
    if (lookup == 0) {
        return WSAENOBUFS;
    }
    if (event) {
        // @hack spelling: EVENT_FROM_HANDLE written out, with a local
        void *object;
        lookup->event = ObReferenceObjectByHandle(event, ExEventObjectType,
                                                  &object) == STATUS_SUCCESS
                            ? (PKEVENT)object
                            : 0;
        if (lookup->event == 0) {
            pool_free(lookup);
            return WSASYSCALLFAILURE;
        }
    }
    XnDnsName *copy = (XnDnsName *)(lookup + 1);
    memcpy(copy->labels, name.labels, name_size);
    lookup->id = HTONS((WORD)InterlockedIncrement(&ip_id));
    lookup->name = copy;
    lookup->timer.init(&XnStack::dns_timer);
    lookup->pending = TRUE;
    lookup->result.iStatus = WSAEINPROGRESS;
    *result = &lookup->result;
    XnDpcScope dpc;
    lookup->next = dns_lookups;
    dns_lookups = lookup;
    dns_send(lookup);
    return 0;
}
