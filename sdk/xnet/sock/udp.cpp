// datagram sockets for UDP and VDP. a VDP datagram carries voice data after its
// data, and the security leaves the voice data unencrypted

#include <stdlib.h>
#include <string.h>
#include <windef.h>
#include <winnt.h>
#include <winsockx.h>
#include <xboxkrnl.h>
#include "xnet/section.h"
#include "xapi/image.h"
#include "xnet/addr.h"
#include "xnet/base.h"
// @hack link: this include has no user here and could go, except that it holds
// udp_send code in place
#include "xnet/ip/ip.h"
#include "xnet/sock/socket.h"
#include "xnet/stack.h"
#include "xnet/wire.h"

// a VDP datagram begins with the length of its data, both as a title sends one
// and as it receives one
#define VDP_LENGTH_SIZE 2

NTSTATUS XnStack::udp_shutdown(XnSocket *sock, DWORD flags)
{
    XnDpcScope dpc;
    if (flags & SOCKF_NOMORE_RECV) {
        sock_request_complete(sock, sock->recv_request, XN_E_SHUTDOWN);
        sock_recv_flush(sock);
    }
    if (flags & SOCKF_NOMORE_SEND) {
        sock_request_complete(sock, sock->send_request, XN_E_SHUTDOWN);
    }
    sock->flags_change(~0U, flags);
    return 0;
}

NTSTATUS XnStack::udp_recv(XnSocket *sock, XnSocketRecvRequest *request)
{
    XnUdpRecvBuffer *buffer;
    {
        XnDpcScope dpc;
        if (IsListEmpty(&sock->received)) {
            return sock_queue_recv(sock, request);
        }
        buffer = CONTAINING_RECORD(sock->received.Flink, XnUdpRecvBuffer, link);
        RemoveEntryList(&buffer->link);
        sock->recv_size -= buffer->size;
    }
    request->set_from(buffer->from_addr, buffer->from_port);
    UINT size = buffer->size;
    NTSTATUS status;
    if (size <= request->size) {
        request->flags = 0;
        status = 0;
    } else {
        size = request->size;
        request->flags = MSG_PARTIAL;
        status = XN_E_MSGSIZE;
    }
    *request->received = size;
    memcpy(request->buffer, buffer + 1, size);
    pool_free(buffer);
    return status;
}

// the most bytes of data and voice data in a datagram
#define UDP_SECURE_SIZE_MAX 1304 // to a secure address
#define UDP_SIZE_MAX 1364 // to any other

NTSTATUS XnStack::udp_send(XnSocket *sock, XnSocketSendRequest *request,
                           DWORD flags)
{
    XnIpAddr dst;
    WORD dst_port;
    XnRoute **route;
    if (request->to != 0) {
        dst = request->to->sin_addr.s_addr;
        dst_port = request->to->sin_port;
        route = 0;
    } else {
        dst = sock->dst;
        dst_port = sock->dst_port;
        route = &sock->route;
    }
    if (sec_addr_is_reset(dst)) {
        return XN_E_HOSTUNREACH;
    }
    BOOL is_vdp = (sock->flags & SOCKF_VDP) != 0;
    UINT data_offset = 0;
    UINT data_size = request->size;
    UINT vdp_size = 0;
    if (is_vdp) {
        if (data_size < VDP_LENGTH_SIZE) {
            return XN_E_MSGSIZE;
        }
        WORD length;
        xnet_buffers_copy(request->buffers, request->buffer_count, 0,
                          (BYTE *)&length, VDP_LENGTH_SIZE);
        if (length + VDP_LENGTH_SIZE > data_size) {
            return XN_E_MSGSIZE;
        }
        data_offset = VDP_LENGTH_SIZE;
        vdp_size = data_size - length - data_offset;
        data_size = length;
    }
    // a broadcast of the security carries the title's id and version in place
    // of voice data. a receiver that can't open it learns from them whether it
    // came from another version of its title
    DWORD title[2];
    if (dst.is_secure()) {
        flags |= is_vdp ? PKTF_TYPE_ESP_VDP : PKTF_TYPE_ESP_UDP;
    } else if (dst == IPADDR_BROADCAST) {
        if (sock->flags & SOCKF_INSECURE) {
            flags |= PKTF_INSECURE | PKTF_TYPE_UDP;
        } else {
            title[0] = XeImageHeader()->certificate->title_id;
            title[1] = XeImageHeader()->certificate->version;
            flags |= PKTF_TYPE_ESP_VDP;
            vdp_size = sizeof(title);
        }
    } else {
        flags |= PKTF_TYPE_UDP;
        if (sock->flags & SOCKF_INSECURE) {
            flags |= PKTF_INSECURE;
        }
    }
    if (dst.is_secure()) {
        if (vdp_size + data_size > UDP_SECURE_SIZE_MAX) {
            return XN_E_MSGSIZE;
        }
    } else if (vdp_size + data_size > UDP_SIZE_MAX) {
        return XN_E_MSGSIZE;
    }
    if ((flags & PKTF_TYPE_MASK) >= PKTF_TYPE_ESP_UDP) {
        flags |= xnet_port_mode(sock->src_port, dst_port) << PKTF_PORTS_SHIFT;
    } else if (is_vdp) {
        // outside the security a VDP datagram goes whole, as data
        data_size = request->size;
        data_offset = 0;
        vdp_size = 0;
    }
    XnSocketPacket *packet = (XnSocketPacket *)packet_alloc(
        'nTEN', flags, data_size, vdp_size, sizeof(XnSocketPacket),
        &XnStack::udp_send_complete);
    if (packet == 0) {
        return XN_E_NOBUFS;
    }
    packet->data_size = request->size;
    packet->socket = sock;
    packet->refs = 2;
    packet->set_ports(sock->src_port, dst_port);
    if (data_size > 0) {
        xnet_buffers_copy(request->buffers, request->buffer_count, data_offset,
                          packet->transport_body(), data_size);
    }
    if (vdp_size > 0) {
        if (dst == IPADDR_BROADCAST) {
            memcpy(packet->voice_data(), title, vdp_size);
        } else {
            xnet_buffers_copy(request->buffers, request->buffer_count,
                              data_size + data_offset, packet->voice_data(),
                              vdp_size);
        }
    }
    XnDpcScope dpc;
    sock->send_size += request->size;
    InsertTailList(&sock->send_packets, &packet->link);
    ip_send(packet, dst, IPPROTO_UDP, route);
    return 0;
}

NTSTATUS XnStack::udp_connect(XnSocket *sock, XnIpAddr dst, XnIpPort dst_port)
{
    BOOL partial = (dst == 0 && dst_port != 0) || (dst != 0 && dst_port == 0);
    // @hack redundant: dst != IPADDR_BROADCAST adds nothing after
    // dst.is_multicast(), since the broadcast address is no multicast address
    if (partial || (dst.is_multicast() && dst != IPADDR_BROADCAST) ||
        (dst.is_loopback() && dst != IPADDR_LOOPBACK)) {
        return XN_E_ADDRNOTAVAIL;
    }
    if (dst == sock->dst && dst_port == sock->dst_port) {
        return 0;
    }
    if (dst == IPADDR_BROADCAST && !(sock->flags & SOCKF_BROADCAST)) {
        return XN_E_ACCES;
    }
    XnDpcScope dpc;
    if (sock->flags & SOCKF_CONNECTED) {
        sock->dst = 0;
        sock->dst_port = 0;
        if (sock->route != 0) {
            route_release(sock->route);
            sock->route = 0;
        }
        sock->flags_change(~SOCKF_CONNECTED, 0);
    }
    sock_recv_flush(sock);
    if (dst != 0) {
        if (!(sock->flags & SOCKF_BOUND)) {
            NTSTATUS status = sock_bind(sock, 0);
            if (!NT_SUCCESS(status)) {
                return status;
            }
        }
        sock->dst = dst;
        sock->dst_port = dst_port;
        sock->flags_change(~0U, SOCKF_CONNECTED);
    }
    return 0;
}

void XnStack::udp_deliver(XnSocket *sock, XnIpAddr src, WORD src_port,
                          BYTE *data, UINT size, BYTE *vdp, UINT vdp_size,
                          BOOL is_vdp)
{
    WSABUF parts[3];
    DWORD part_count;
    UINT total;
    WORD length;
    if (is_vdp) {
        length = size;
        parts[0].buf = (char *)&length;
        parts[0].len = VDP_LENGTH_SIZE;
        parts[1].buf = (char *)data;
        parts[1].len = size;
        parts[2].buf = (char *)vdp;
        parts[2].len = vdp_size;
        part_count = 3;
        total = size + vdp_size + VDP_LENGTH_SIZE;
    } else {
        parts[0].buf = (char *)data;
        parts[0].len = size;
        part_count = 1;
        total = size;
    }
    XnSocketRecvRequest *request = sock->recv_request;
    if (request != 0) {
        WSAOVERLAPPED *overlapped = request->overlapped;
        request->set_from(src, src_port);
        UINT copied = __min(total, request->size);
        xnet_buffers_copy(parts, part_count, 0, request->buffer, copied);
        overlapped->Offset = copied;
        // InternalHigh has the flags that WSAGetOverlappedResult gives
        NTSTATUS status;
        if (copied < total) {
            overlapped->InternalHigh = MSG_PARTIAL;
            status = XN_E_MSGSIZE;
        } else {
            overlapped->InternalHigh = 0;
            status = 0;
        }
        sock_request_complete(sock, request, status);
    } else if (sock->recv_size < sock->recv_buffer_size) {
        XnUdpRecvBuffer *buffer = (XnUdpRecvBuffer *)pool_alloc(
            sizeof(XnUdpRecvBuffer) + total, '9TEN');
        if (buffer != 0) {
            xnet_buffers_copy(parts, part_count, 0, (BYTE *)(buffer + 1),
                              total);
            buffer->from_addr = src;
            buffer->from_port = src_port;
            buffer->size = total;
            sock->recv_size += total;
            InsertTailList(&sock->received, &buffer->link);
            if (sock->flags & SOCK_EVENT_READ) {
                KeSetEvent(&sock->event, EVENT_INCREMENT, FALSE);
            }
        }
    }
}

void XnStack::udp_send_complete(XnPacket *packet)
{
    XnSocketPacket *datagram = (XnSocketPacket *)packet;
    if (--datagram->refs > 0) {
        XnSocket *sock = datagram->socket;
        RemoveEntryList(&datagram->link);
        sock->send_size -= datagram->data_size;
        if (sock->send_size < sock->send_buffer_size) {
            XnSocketSendRequest *request = sock->send_request;
            if (request != 0) {
                NTSTATUS status = udp_send(sock, request, PKTF_POOL_ALLOC);
                request->overlapped->Offset = request->size;
                sock_request_complete(sock, request, status);
            } else if (sock->flags & SOCK_EVENT_WRITE) {
                KeSetEvent(&sock->event, EVENT_INCREMENT, FALSE);
            }
        }
    }
    packet_free(packet);
}

void XnStack::udp_recv_datagram(XnPacket *packet, XnIpHeader *ip,
                                XnIpPort src_port, XnIpPort dst_port,
                                BYTE *data, UINT size, BYTE *vdp, UINT vdp_size)
{
    XnIpAddr dst = ip->dst;
    XnIpAddr src = ip->src;
    // @hack redundant: delivered and the final return are unnecessary
    BOOL delivered = FALSE;
    BOOL is_vdp = packet->type() == PKTF_TYPE_ESP_VDP;
    if (dst == IPADDR_BROADCAST) {
        for (XnSocket *sock = sock_first(); sock != 0; sock = sock_next(sock)) {
            if ((sock->flags & (SOCKF_NOMORE_RECV | SOCKF_BOUND | SOCKF_VDP |
                                SOCKF_TCP)) == SOCKF_BOUND &&
                sock->src_port == dst_port &&
                (sock->dst == src || sock->dst == 0) &&
                (sock->dst_port == src_port || sock->dst_port == 0) &&
                (sock->flags & SOCKF_BROADCAST) &&
                (packet->is_esp() || (sock->flags & SOCKF_INSECURE))) {
                udp_deliver(sock, src, src_port, data, size, 0, 0, FALSE);
                delivered = TRUE;
            }
        }
        if (delivered) {
            return;
        }
    } else {
        XnSocket *sock =
            sock_lookup(dst_port, src, src_port, SOCK_DGRAM, FALSE);
        if ((packet->is_esp() || (packet->flags & PKTF_LOOPBACK) ||
             (sock != 0 && (sock->flags & SOCKF_INSECURE))) &&
            sock != 0 && (sock->flags & SOCKF_BOUND) &&
            !(sock->flags & SOCKF_NOMORE_RECV) &&
            ((sock->flags & SOCKF_VDP) || !is_vdp)) {
            udp_deliver(sock, src, src_port, data, size, vdp, vdp_size, is_vdp);
        }
    }
}
