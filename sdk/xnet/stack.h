// the network stack: one object that is every layer at once, from the adapter
// up to the sockets. the first XNetStartup or WSAStartup makes it, and the last
// cleanup frees it
#ifndef XNET_STACK_H
#define XNET_STACK_H
#include <winbase.h>
#include <windef.h>
#include <winnt.h>
#include <winsockx.h>
#include <xboxkrnl.h>

#include "xnet/addr.h"
#include "xnet/base.h"
#include "xnet/config.h"
#include "xnet/enet.h"
#include "xnet/ip/sec.h"
#include "xnet/sock/socket.h"
#include "xnet/timer.h"
#include "xnet/wire.h"
#include "xnet/xnet.h"
#include "xboxkrnl/memory.h"

class CXo;
struct XnCaptureRing;
class XnDebugNic;
struct XnDebugNicAddr;
struct XnDnsLookup;
struct XnKeyExRelayMsg;
struct XnLogonChallenge;
struct XnNetworkStatus;
struct XnNicDescriptor;
struct XnPppoeDiscovery;
struct XnQosListener;
struct XnQosLookup;
struct XnQosTarget;
struct XnRoute;
struct XnSecMsgHeader;
struct XoGatewayKeyExchange;

// XnStack's flags: what each layer's init, stop and term have done
#define STACK_RANDOM 0x20
#define STACK_TIMER 0x40
#define STACK_POOL 0x80
#define STACK_TIMER_STOPPED 0x100
#define STACK_BASE_TERM 0x200
#define STACK_NIC_INIT 0x400
#define STACK_NIC_SHUTDOWN 0x800 // the HAL is to call xnet_nic_shutdown
#define STACK_NIC_RECV 0x1000 // nic_start has let the adapter receive
#define STACK_NIC_STOP 0x2000
#define STACK_NIC_TERM 0x4000
#define STACK_ENET_INIT 0x8000
#define STACK_ENET_STOPPED 0x40000
#define STACK_ENET_TERM 0x80000
#define STACK_IP_INIT 0x100000
#define STACK_IP_STOPPED 0x800000
#define STACK_IP_TERM 0x1000000
#define STACK_SOCK_INIT 0x2000000
#define STACK_SOCK_TERM 0x20000000
#define STACK_LINK_UP 0x80000000 // the link was up as the adapter started

#define XN_USERS 4 // the users a logon carries

// 1256, in network order. it is one past the last port that bind gives out
#define DNS_CLIENT_PORT 0xe804

// the stack's parameters: a title's, then the stack's own. a byte the title
// gives as 0 takes its default. any other is held to its range
struct XnParams {
    XNetStartupParams startup;
    BYTE enet_xmit_queue_length;
    BYTE arp_retries;
    BYTE arp_retry_seconds;
    BYTE arp_positive_minutes; // how long an answer is kept
    BYTE arp_negative_minutes; // how long a failure is kept
    BYTE ip_reassembly_timeout_seconds;
    BYTE ip_tos;
    BYTE ip_ttl;
    BYTE dhcp_attempts;
    BYTE dhcp_discover_retries;
    BYTE dhcp_init_retries;
    BYTE dhcp_request_retries;
    BYTE dhcp_inform_retries;
    BYTE dhcp_retry_seconds;
    BYTE unk_1a;
    BYTE dhcp_renew_min_seconds;
    BYTE dhcp_lease_min_minutes; // a DHCPACK of a shorter lease is dropped
    BYTE dhcp_lease_days; // a longer lease is cut to this
    // minimum hours remaining to save or reuse a lease
    BYTE dhcp_saved_lease_min_hours;
    // cap saved leases at this many days and ignore longer saved leases
    BYTE dhcp_saved_lease_max_days;
    BYTE dhcp_decline_seconds;
    BYTE pppoe_attempts;
    BYTE pppoe_ac_max; // the access concentrators a scan keeps
    BYTE pppoe_discovery_retries;
    BYTE pppoe_request_retries;
    BYTE ppp_retries;
    BYTE ppp_retry_seconds;
    BYTE ppp_echo_seconds;
    BYTE ppp_timeout_tens; // in tens of seconds
    BYTE autoip_attempts;
    BYTE autoip_probes;
    BYTE autoip_probe_fifths; // in fifths of a second
    BYTE autoip_retry_fifths; // in fifths of a second
    BYTE unk_2d;
    BYTE sock_max_send_k; // in units of 1024 bytes
    BYTE sock_max_recv_k; // in units of 1024 bytes
    BYTE tcp_msl_seconds;
    BYTE tcp_connect_seconds;
    BYTE tcp_linger_seconds;
    BYTE tcp_max_rexmit;
    BYTE tcp_initial_rto_seconds;
    BYTE tcp_min_rto_seconds;
    BYTE tcp_max_rto_seconds;
    BYTE tcp_min_persist_seconds;
    // a key exchange's resends and waits: with a console, then with a server
    BYTE keyex_retries;
    BYTE keyex_interval_seconds;
    BYTE keyex_retries_server;
    BYTE keyex_interval_server_seconds;
    BYTE dns_retries;
    BYTE dns_timeout_seconds;
    BYTE sec_sweep_seconds; // sec_assoc_sweep's round of the associations
    BYTE sec_pulse_seconds;
    BYTE sec_timeout_tens; // in tens of seconds
    BYTE unk_41[3];
    BYTE qos_pair_wait_seconds;
    BYTE unk_45;
    BYTE qos_connect_timeout_seconds;
    BYTE qos_connect_retries;
    BYTE qos_probe_timeout_seconds;
    BYTE qos_probe_retries;
    BYTE unk_4a;
    BYTE qos_data_retries;
};

// what xnet_startup gives each layer's init
struct XnInitParams {
    const XNetStartupParams *startup; // the title's, or null
    const void *unk_4; // null. nothing reads it
    LARGE_INTEGER time; // the performance counter's count at the start
    XnRandomSeed seed; // the saved one, until random_init makes the next
};

// what a debugger's adapter calls in place of the hardware's interrupts. it is
// XnStack's debug_nic_callbacks, and each method finds the stack from there
class XnDebugNicCallbacks
{
  public:
    virtual void packet_complete(XnPacket *packet);
    virtual void recv(DWORD flags, BYTE *data, WORD size, UINT type);
    virtual void xmit_ready(void);
    virtual DWORD get_addr(XnDebugNicAddr *addr);
};

// the stack. its fields and members lie by layer, the lowest first. its timers
// and DPCs run at DPC level. once it has started, code below that level needs
// an XnDpcScope to call a member that changes it. the members that Winsock and
// XOnline call raise the level themselves
class XnStack
{
  public:
    LONG flags; // STACK_ flags
    XnParams params;

    // the pool, of cfgPrivatePoolSizeInPages pages
    BYTE *pool;
    BYTE *pool_end;
    LIST_ENTRY pool_lists[POOL_LISTS]; // [i] is for i + 1 units
    BYTE random_state[XC_RC4_STATE_SIZE];
    // the clock: timer queues timer_dpc, which runs timer_tick
    KDPC timer_dpc;
    KTIMER timer;
    LIST_ENTRY timers; // the XnTimers that are set, the soonest first
    DWORD ticks; // counted from TICKS_START
    DWORD kernel_ticks; // KeTickCount at the last tick

    // the adapter

    BYTE enet_addr[ENET_ADDR_SIZE]; // the station address in use
    BYTE enet_addr_perm[ENET_ADDR_SIZE]; // the console's own
    KDPC nic_dpc;
    ULONG nic_vector;
    KIRQL nic_irql;
    DWORD link_speed; // a NIC_LINK_SPEED_
    DWORD link_state; // XNET_ETHERNET_LINK_ flags
    BOOL xmit_blocked; // enet_xmit_pump waits for a free descriptor
    DWORD phys_offset; // the rings' physical address less their virtual one
    LONG xmit_busy; // the descriptors the adapter has to send
    LONG xmit_max; // a frame may go while xmit_busy is below it
    XnNicDescriptor *xmit_first;
    XnNicDescriptor *xmit_last;
    XnNicDescriptor *xmit_done; // the oldest descriptor still to be sent
    XnNicDescriptor *xmit_next; // the next to fill
    XnPacketQueue xmit_queue; // what the adapter has to send
    LONG recv_count;
    XnNicDescriptor *recv_first;
    XnNicDescriptor *recv_last;
    XnNicDescriptor *recv_next;
    HAL_SHUTDOWN_REGISTRATION nic_shutdown_registration;
    XnDebugNic *debug_nic; // the debugger's adapter, or null
    XnDebugNicCallbacks debug_nic_callbacks;

    // Ethernet and ARP

    XnIpAddr addr; // the console's address, or 0 while it has none
    XnIpAddr mask;
    XnPacketQueue enet_xmit_queue; // what waits for the adapter
    KDPC enet_dpc;
    XnIpAddr arp_probe_addr; // what arp_probe asks after, or 0
    // if set, a station's request for arp_probe_addr answers the probe too
    BOOL arp_probe_target;
    XnArpEntry *arp_last; // the entry arp_lookup last found
    XnArpEntry arp_entries[ARP_ENTRIES];
    XnTimer arp_timer;
    XnCaptureRing *capture; // null: nothing sets it
    XnEnetRecvRoutine enet_recv_routine; // null: nothing sets it

    // IP

    LONG ip_id; // the last id given to a header or a DNS query
    XnPacketQueue reassemblies; // XnIpReassemblys
    UINT reassembly_count;

    // the addressing

    BYTE addressing_state; // an ADDRESSING_ state
    BYTE addressing_retries; // the resends in this state
    BYTE addressing_attempts; // DHCP, PPPoE discovery or AutoIP attempts
    BYTE pad_8cb;
    // ADDRESSING_ flags
    //
    // @hack link: a plain WORD is enough for the flags, but a union with
    // two unused byte fields holds the code of udp_send and
    // ip_recv_fragment in place
    union {
        WORD addressing_flags;
        struct {
            BYTE addressing_flags_low;
            BYTE addressing_flags_high;
        };
    };
    XnIpPort secure_port; // secure_port_set's, or XNET_PORT_SECURE_DEFAULT
    // the gateways and the DNS servers in use. these lists, and the lease's
    // below, end at their first 0
    XnIpAddr gateways[4];
    XnIpAddr dns[4];
    // what a DHCP lease, PPP's IPCP, AutoIP or the settings gave
    XnIpAddr lease_addr;
    XnIpAddr lease_mask;
    XnIpAddr lease_dns[4];
    XnIpAddr lease_gateways[4];
    // the settings' nat_gateway and nat_port, until secure_port_set gives
    // others. the port is in network order here
    BYTE nat_gateway[ENET_ADDR_SIZE];
    WORD nat_port;
    DWORD lease_tick; // when the lease began
    DWORD lease_t1; // the seconds from then to its renewal
    DWORD lease_t2; // the seconds from then to its rebinding
    DWORD lease_seconds;
    XnIpAddr dhcp_server;
    BYTE dhcp_server_enet[ENET_ADDR_SIZE]; // where its last ACK came from
    char host_name[40];
    char ppp_user[64];
    char ppp_password[64];
    char pppoe_ac_name[40];
    char pppoe_service[40];
    BYTE pad_a32[2];
    XnPppoeDiscovery *pppoe_discovery; // null once LCP starts
    BYTE lcp_state; // a PPP_STATE_
    BYTE ppp_flags; // PPPF_ flags
    BYTE ppp_id; // of the request that waits for an answer
    BYTE ppp_id_next;
    BYTE ppp_auth; // a PPP_AUTH_
    BYTE ipcp_state; // a PPP_STATE_
    WORD ppp_mru;
    WORD ppp_peer_mru;
    BYTE pad_a42[2];
    DWORD ppp_magic;
    DWORD ppp_peer_magic;
    // the settings' last PPPoE session. it is ended when its access
    // concentrator offers again
    BYTE pppoe_saved_ac[ENET_ADDR_SIZE];
    WORD pppoe_saved_session;
    BYTE pppoe_ac[ENET_ADDR_SIZE];
    WORD pppoe_session;
    WORD pppoe_type; // the ENET_TYPE_ of the session's frames
    BYTE pad_a5e[2];
    DWORD ppp_recv_tick;
    DWORD ppp_echo_tick;
    XnTimer addressing_timer;
    DWORD network_status; // XN_STATUS_ flags
    DWORD dhcp_xid; // DHCP's transaction id, and PPPoE's Host-Uniq

    // the routes, and the DNS and QoS lookups in progress

    LIST_ENTRY routes;
    // the last address route_lookup took, and the route it gave, or null
    XnIpAddr route_cache_dst;
    XnRoute *route_cache;
    XnDnsLookup *dns_lookups;
    XnQosLookup *qos_lookups; // null: nothing makes one

    // the security

    XnSecKeys system_link_keys; // for broadcasts on the system link
    XnKeyReg *key_regs; // cfgKeyRegMax of them
    XnSecAssoc *sec_assocs; // cfgSecRegMax of them
    XnSecAssoc *sweep_next; // where the sweep goes on, null for the first
    WORD key_reg_count;
    // x.y of the last SPI made, 0.x.y.i. it starts at random, and skips 0
    WORD sec_assoc_seq;
    // each tick adds cfgSecRegMax to sweep_count. the sweep takes off as many
    // sweep_eachs as it holds, and visits an association for each
    DWORD sweep_count;
    DWORD sweep_each; // sec_sweep_seconds, in ticks
    // the time a key exchange with a console carries. it goes up by one with
    // each message, so that the peer can drop a replay
    LARGE_INTEGER keyex_clock;
    // XNET_BROADCAST_VERSION_ flags, for the other versions of this title that
    // broadcasts have come from
    DWORD broadcast_version;
    CXo *xo; // XOnline's object, or null
    DWORD logon_state; // a LOGON_ state
    XnSecAssoc *logon_assoc; // the logon server's, or null
    PKEVENT logon_event; // set when logon_poll has news, or null
    BYTE pad_afc[4];
    XnUser users[XN_USERS];
    BYTE user_changes[XN_USERS]; // USER_CHANGED_ flags of each user
    // the sequence of the pulse that carried user_changes, or 0. the logon
    // server's answer that it came clears them
    DWORD users_sent_seq;
    // the sequence of the logon server's last SEC_MSG_ATTRS with users in it.
    // it is 0 once a pulse has acknowledged it
    DWORD attrs_seq_to_ack;
    DWORD logon_drop_reason; // from the logon server's SEC_MSG_DELETE, or 0
    // the most bits per second of TCP and UDP to SEC_ASSOC_ROUTED peers, or 0
    // for no limit. the logon server and VDP are exempt
    DWORD rate_limit;
    DWORD rate_window; // how far ahead rate_tick may run, in milliseconds
    // when the traffic so far will have gone at rate_limit, by KeTickCount
    DWORD rate_tick;
    XnLogonChallenge *logon_challenge; // or null, where ip_init made none
    DWORD nat_probe_state; // a NAT_PROBE_ state
    DWORD nat_probe_tick; // of the last send
    DWORD nat_probe_retries;
    XnSecAssoc *nat_probe_assoc; // the second server's, or null

    // the sockets

    WORD xnet_startups; // the XNetStartups not yet cleaned up
    WORD wsa_startups; // the WSAStartups not yet cleaned up
    WORD socket_count;
    WORD port_next; // the next port bind gives out, 1024 to 1255
    LIST_ENTRY sockets;
    // the streams tcp_reset ended, until the title closes or reconnects them
    LIST_ENTRY sockets_reset;
    HANDLE config_volume; // xnet_config_open's, or INVALID_HANDLE_VALUE
    BYTE pad_d4c[4];

    // zeroed, from the kernel's pool
    __forceinline void *operator new(unsigned int size)
    {
        return sys_alloc_zeroed(size, 'DTEN');
    }
    void operator delete(void *mem)
    {
        ExFreePool(mem);
    }
    // @hack redundant: an empty __forceinline constructor is declared, though
    // the implicit one is enough
    __forceinline XnStack()
    {
    }

    // the api_ entry points guard against a null this pointer. in that case
    // api_get_title_xnaddr returns XNET_GET_XNADDR_NONE and the others return
    // WSANOTINITIALISED. otherwise they dispatch to stack methods

    INT api_dns_lookup(const char *host, WSAEVENT event, XNDNS **result)
    {
        if (this == 0) {
            return WSANOTINITIALISED;
        }
        return dns_lookup(host, event, result);
    }
    INT api_server_to_in_addr(const IN_ADDR ina, DWORD service_id,
                              IN_ADDR *result)
    {
        if (this == 0) {
            return WSANOTINITIALISED;
        }
        return server_to_in_addr(XnIpAddr(ina.s_addr), service_id, result);
    }
    // return whether WSAStartup has started the stack. where it has not, the
    // thread's last error becomes WSANOTINITIALISED
    __forceinline BOOL sock_check_started(void)
    {
        // @hack spelling: wsa_startups is unsigned, so <= 0 tests the same
        // thing as == 0
        if (this == 0 || wsa_startups <= 0) {
            SetLastError(WSANOTINITIALISED);
            return 0;
        }
        return 1;
    }
    // port is in network order
    __forceinline BOOL is_secure_port(WORD port)
    {
        return port == XNET_PORT_SECURE_DEFAULT || port == secure_port;
    }

    INT api_random(BYTE *data, UINT size);
    DWORD api_get_title_xnaddr(XNADDR *xnaddr);
    INT api_dns_release(XNDNS *result);
    INT api_settings_apply(const XnSettings *settings, DWORD flags);
    INT api_get_network_status(XnNetworkStatus *status);

    // the base: the clock's timers, the pool, the random stream and packets

    // set timer to run out at tick, or unset it for TIMER_INFINITE
    void timer_set(XnTimer *timer, DWORD tick);
    // set timer to run out in delay ticks, unless it is set to run out sooner.
    // it returns the tick that is delay ticks from now either way
    DWORD timer_set_within(XnTimer *timer, DWORD delay);
    // take size bytes from the pool. it returns null when no free block is that
    // large. only the high half of tag is kept
    void *pool_alloc(UINT size, ULONG tag);
    void *pool_alloc_zeroed(UINT size, ULONG tag);
    void pool_free(void *mem); // mem may be null
    // seed the random stream from init's time and seed, and from what entropy
    // the machine has. init's seed becomes the next start's
    void random_init(XnInitParams *init);
    void random_bytes(BYTE *data, UINT size);
    DWORD random_dword(void);
    // free packet, whose PKTF_POOL_ALLOC says which pool it came from
    void packet_free(XnPacket *packet);
    void timer_tick(void); // it moves the clock on, and runs what is due
    void timer_start(void);
    void base_stop(void); // it stops the clock, and may be called again
    void base_term(void);
    // take a packet for data_size bytes of data and vdp_size of voice data.
    // flags are PKTF_ flags, whose kind says which headers it has room for. for
    // a packet of the security they must hold its PKT_PORTS_ mode too.
    // header_space is the room kept ahead of data. 0 keeps enough for
    // Ethernet's header and a PPPoE session's. a null complete is packet_free.
    // it returns null when there is no room
    XnPacket *packet_alloc(ULONG tag, DWORD flags, UINT data_size,
                           UINT vdp_size, UINT header_space,
                           XnPacketCompletionRoutine complete);

    // a layer's init starts the layers below it first, and its term ends them
    // last. an init returns 0, or the NTSTATUS of what failed. what it took by
    // then is left for its term to free

    NTSTATUS base_init(XnInitParams *init);

    void flags_set(DWORD set); // it adds them in one atomic step

    // the adapter

    void nic_engines_start(void);
    void nic_engines_stop(void);
    void nic_reset(void);
    BOOLEAN nic_isr(void);
    // set the adapter to the link's speed and duplex. first is TRUE for
    // nic_init's call, which also notes whether the link is up. mii_status is
    // not read
    void nic_link_change(DWORD mii_status, BOOL first);
    // return TRUE if the adapter has room for a frame. otherwise schedule
    // enet_xmit_pump to run once space is available
    BOOL nic_xmit_ready_or_arm(void);
    void nic_start(void); // it starts the clock too
    void nic_recv(void);
    void nic_xmit_done(void);
    // give packet to the adapter. nic_xmit_ready_or_arm must have found room
    void nic_xmit(XnPacket *packet);
    void nic_timer(void); // a tick's check for what an interrupt missed
    // receive for station, or for the console's own address where station is
    // null, zero or multicast
    void nic_set_enet_addr(const BYTE *station);
    // send what waits, and wait up to half a second for it to go
    void nic_flush(void);
    void nic_stop(void);
    // what the adapter still has to send is freed, and not completed
    void nic_term(void);
    void nic_dpc_run(void);
    NTSTATUS nic_init(XnInitParams *init);

    // Ethernet, ARP and the capture of frames

    // copy size bytes from the capture's ring to data, or with read clear from
    // data to the ring. ring is where in the ring to begin. a null data copies
    // nothing. it returns where in the ring the copy ends
    BYTE *capture_copy(BYTE *ring, UINT size, BYTE *data, BOOL read);
    // empty the ARP cache and end the probe. the packets that wait there are
    // completed unsent, or with discard set freed and not completed
    void arp_flush(BOOL discard);
    void enet_stop(void); // it stops the adapter too
    void enet_queue_dpc(void); // it has enet_xmit_pump run soon
    // copy packet's frame to the capture ring, if any. xmit is not read
    void capture_frame(XnPacket *packet, BOOL xmit);
    // what waits to be sent is freed, and not completed
    void enet_term(void);
    // queue packet for the next hop. PKTF_FRAME and PKTF_PPPOE packets already
    // contain complete frames. a local address or 127.0.0.1 routes back to
    // ip_recv. undeliverable packets, including those with next == 0, complete
    // without transmission
    void enet_xmit(XnPacket *packet, XnIpAddr next);
    // send an ARP message of op, from spa about tpa, to the station tha. a null
    // tha is every station
    void arp_send(WORD op, XnIpAddr spa, XnIpAddr tpa, const BYTE *tha);
    // look up ip_addr in the ARP cache. on a miss, ARP_FIND returns null.
    // ARP_ADD and ARP_RESOLVE return null if no slot is available
    XnArpEntry *arp_lookup(XnIpAddr ip_addr, UINT mode);
    void arp_timer_fire(XnTimer *timer);
    void arp_recv(XnPacket *packet);
    // send packet, an IP datagram, to the station dst. nic_xmit_ready_or_arm
    // must have found room
    void enet_xmit_frame(XnPacket *packet, const BYTE *dst);
    // addressing_probe_answered reports a reply for tpa or, if target is set, a
    // request for tpa. spa is the source address. zero tpa ends the probe.
    // IPADDR_BROADCAST announces the local address and leaves the current probe
    // unchanged
    void arp_probe(XnIpAddr spa, XnIpAddr tpa, BOOL target);
    // process a received frame. type is an ENET_TYPE_ value and packet->data
    // starts after the header
    void enet_recv(XnPacket *packet, UINT type);
    // submit queued frames until the adapter is full
    void enet_xmit_pump(void);
    NTSTATUS enet_init(XnInitParams *init);

    // IP's start, the end of its routes and reassemblies, and the security's
    // keys and cipher

    void logon_challenge_free(void);
    void ip_reassembly_free(XnPacket *packet); // remove from reassemblies too
    void ip_reassembly_timeout(XnTimer *timer);
    // let go of a reference to route. the last frees it
    void route_release(XnRoute *route);
    XnKeyReg *key_reg_lookup(const XNKID *xnkid); // it returns null for none
    // encrypt or decrypt size bytes of data in place, a multiple of 8, in CBC
    // mode from iv. op is XC_SERVICE_ENCRYPT or XC_SERVICE_DECRYPT. a key_size
    // of 8 is DES, and any other triple DES
    void des_crypt(DWORD op, const BYTE *key, UINT key_size, const BYTE *iv,
                   BYTE *data, UINT size);
    // derive assoc's keys and IVs for both directions, from data and assoc's
    // nonces under key. data is written over, but comes back as it was.
    // initiator says whether this console began the exchange
    void sec_keys_derive_secret(XnSecAssoc *assoc, const BYTE *key,
                                UINT key_size, BYTE *data, UINT data_size,
                                BOOL initiator);
    void event_timer_fire(XnTimer *timer);
    // put in iv the IV for the packet of sequence seq. base_iv is the IV of the
    // packet's direction
    void esp_iv(const DWORD *base_iv, DWORD seq, DWORD *iv);
    // raise the processor to DPC level, or lower it to passive level
    void dpc_level_set(BOOL raise);
    // it returns WSAENOBUFS with no room for its tables or the logon's
    // challenge. NT_SUCCESS takes that for success, and sec_assoc_sweep then
    // divides by zero at the clock's first tick
    NTSTATUS ip_init(XnInitParams *init);

    // IP's routes, the TCP it receives, and the security's associations with
    // the keys of their exchanges

    // take a TCP segment that came outside the security
    void ip_recv_tcp(XnPacket *packet, XnIpHeader *ip, XnTcpHeader *tcp_header,
                     UINT size);
    // write packet's IP header. ip_output fills its source, and ip_xmit its
    // length and checksum
    void ip_header_fill(XnPacket *packet, XnIpAddr dst, BYTE protocol);
    void ip_reassembly_flush(void);
    // unlist route, mark it ROUTE_DELETED and let go of the list's reference
    void route_delete(XnRoute *route);
    // return the route to dst, referenced for the caller, or null for none
    XnRoute *route_lookup(XnIpAddr dst);
    // add a route to dst under mask through next, or change the one there is.
    // default routes, whose mask is 0, are told apart by next too. the longest
    // mask comes first in the list, and then the least metric. next must be a
    // single host's address and mask a subnet mask. dst must be an address a
    // host can have, unless flags have ROUTE_ANY_DST. otherwise, or with no
    // room, nothing is added
    void route_add(XnIpAddr dst, XnIpAddr mask, XnIpAddr next, WORD flags,
                   WORD metric);
    // take an ICMP redirect of dst from old to new_next. it is ignored unless
    // dst's route goes through old, and new_next is on the console's network.
    // each one it takes leaks a reference to the route dst had
    void route_redirect(XnIpAddr dst, XnIpAddr old, XnIpAddr new_next);
    // return the association with the console of xnaddr's Ethernet address,
    // under the key of xnkid, or null. it may be reset
    XnSecAssoc *sec_assoc_lookup_peer(const XNADDR *xnaddr, const XNKID *xnkid);
    // return the association with the server at addr for service_id, or null.
    // it may be reset. info is XOnline's key exchange for service_id. another
    // service's association there will do, where one ticket serves both
    XnSecAssoc *sec_assoc_lookup_server(XnIpAddr addr, DWORD service_id,
                                        XoGatewayKeyExchange *info);
    // start assoc's clocks now, with the parameters' pulse and timeout
    void sec_assoc_set_times(XnSecAssoc *assoc);
    // derive the keys for assoc from a key exchange secret, as
    // sec_keys_derive_secret does. for an online peer the secret is the two
    // XNADDRs, and xnaddr belongs to this console. for other peers it is the
    // Diffie-Hellman secret from x and gx of this console and gy of the peer.
    // each case ignores the arguments for the other secret
    void sec_keys_derive_exchange(XnSecAssoc *assoc, const XNADDR *xnaddr,
                                  const BYTE *key, UINT key_size, const BYTE *x,
                                  const BYTE *gx, const BYTE *gy,
                                  BOOL initiator);
    // whether addr is a secure address whose association is reset or gone
    BOOL sec_addr_is_reset(XnIpAddr addr);
    // decrypt packet, a TCP segment already sent to addr inside the security,
    // to send it again. it returns FALSE where the association is gone or not
    // ready, or the digest is wrong. the packet must not be sent then
    BOOL esp_unwrap_tcp(XnPacket *packet, XnIpAddr addr);

    // what XOnline sets and reads: the console's address, the users and their
    // attributes, the send rate and the event timers

    // XNetGetTitleXnAddr's work
    DWORD title_xnaddr_get(XNADDR *xnaddr);
    // move the logon from LOGON_USERS to LOGON_DONE. it stays where any
    // server's key exchange, or answer about the users, is still to come
    void logon_users_finish(void);
    // return the second word of user's attributes, or 0 for no such user. user
    // is an index of users
    DWORD user_attr1_get(DWORD user);
    // read user attributes into attrs, a buffer of count words. the first word
    // of each attribute specifies its slot and size in words. missing
    // attributes return version zero and zeroed data. stop at the first size
    // mismatch or attribute exceeding count or USER_ATTR_SLOTS. return FALSE
    // for an unknown user
    BOOL user_attrs_read(DWORD user, DWORD *attrs, UINT count);
    // take each attribute at attrs that is of a later version than user's own.
    // if there was one, set user's events. it returns FALSE for no such user
    BOOL user_attrs_update(DWORD user, const DWORD *attrs, UINT count);
    // signal event when user attributes change. pass a valid event handle.
    // return a slot for user_event_remove or zero if the user is unknown or all
    // USER_EVENTS slots are occupied
    DWORD user_event_add(DWORD user, HANDLE event);
    // let go of user's event at slot. it returns 0 where there is none
    DWORD user_event_remove(DWORD user, DWORD slot);
    // set rate_limit, held between 4000 and 100000000, or to 0 for no limit.
    // seconds, held between 1 and 3600, gives rate_window
    void rate_limit_set(DWORD bits_per_sec, DWORD seconds);
    void keyex_clock_reset(void); // it takes the system time
    // have timer set event once msec milliseconds have passed, in place of what
    // it was to do. INFINITE only stops it. a timer of zeros will do for the
    // first call. a wait of more than 9 days may end early
    void event_timer_set(XnEventTimer *timer, HANDLE event, DWORD msec);

    // what IP sends, inside the security or not, and the associations' lives:
    // their key exchanges, pulses, resets and the logon

    // write a KEYEX_OPT_TICKET option at header, in at most ticket_space bytes:
    // XOnline's AP request for assoc's service, signed with digest. xo must not
    // be null. it returns FALSE, and writes nothing, where XOnline makes
    // none
    BOOL keyex_write_ticket(XnSecAssoc *assoc, XnSecMsgHeader *header,
                            UINT ticket_space, const BYTE *digest);
    // fill in packet's lengths and checksums, and send it on. *route is the
    // route to its destination. a null or deleted one is looked up, and left
    // there for the caller to release. route may be null. a packet with no way
    // to go is completed unsent
    void ip_xmit(XnPacket *packet, XnRoute **route);
    void route_flush(void);
    // encrypt packet and send it to assoc's peer, or for null to every console
    // on the system link. assoc must have its keys. a packet over the rate
    // limit is completed unsent
    void esp_xmit(XnPacket *packet, XnSecAssoc *assoc, XnRoute **route);

    // each sends assoc's peer one message, or none without room in the pool

    // where XOnline makes no AP request, this and keyex_send_server send
    // nothing, and leak the packet
    void keyex_send_ticket(XnSecAssoc *assoc);
    void keyex_send_server(XnSecAssoc *assoc);
    // the message is a SEC_MSG_ of type, whose data is the two buffers
    void sec_send_control(XnSecAssoc *assoc, WORD type, const void *data1,
                          UINT size1, const void *data2, UINT size2);
    void sec_send_delete(XnSecAssoc *assoc, DWORD reason);
    void sec_send_pulse(XnSecAssoc *assoc);
    // it also makes assoc SEC_STATE_USERS_SENT, whose timer sends again. xo
    // must not be null
    void sec_send_users(XnSecAssoc *assoc);
    void sec_send_nat_probe(XnSecAssoc *assoc);

    // end assoc for reason, a SEC_DELETE_. it stays SEC_STATE_RESET, so that
    // its address says it is gone. the peer is told, its TCP connections are
    // reset and what waits is completed unsent. the logon fails with its
    // server's
    void sec_assoc_reset(XnSecAssoc *assoc, DWORD reason);
    // reset assoc, then free it
    void sec_assoc_free(XnSecAssoc *assoc, DWORD reason);
    // tell the peer of every ready association that it is gone. with
    // free_online set, that goes for online peers and servers alone, and their
    // associations are freed too
    void sec_send_delete_all(BOOL free_online);
    // the security's tick: send the pulses that are due, and reset the
    // associations whose peers are silent
    void sec_assoc_sweep(void);
    // carry the logon on, and return its LOGON_ state. a caller polls while the
    // logon runs. it must be at passive level, since the logon server's code
    // may run here. each pointer may be null. *online gets the console's
    // 20-byte online id from LOGON_DONE on. it gets zeros before, or for a
    // logon with no server. *settings_changed gets whether there is a lease or
    // PPPoE session to save. *drop_reason gets the reason the logon server gave
    // for ending the logon, or 0
    DWORD logon_poll(BYTE *online, BOOL *settings_changed, DWORD *drop_reason);
    // end the logon, forget the users, and free the associations of servers and
    // online peers. it must be called below DPC level. in LOGON_READING it
    // waits up to five seconds for the disc. a read that takes longer goes on,
    // and still writes into logon_challenge when it ends
    void logon_end(void);
    // tell the peers, send what waits, then stop addressing and all below it
    void ip_stop(void);
    // send the key exchange of assoc, a console's. to an online peer it sends
    // nothing before LOGON_DONE. a resend to one behind another gateway goes
    // through the logon server too, unless no_relay is set
    void keyex_send_peer(XnSecAssoc *assoc, BOOL no_relay);
    // forget the key of xnkid, with its QoS listener and its associations. it
    // returns 0, or WSAEINVAL for no such key
    INT key_unregister(const XNKID *xnkid);
    // set XOnline's object. null ends the logon, as logon_end does, but at DPC
    // level. the wait for the disc in LOGON_READING then has no limit
    void xonline_set(CXo *xo);
    // the caller is to call logon_challenge_free after it
    void ip_term(void);
    // take a relayed key exchange request, or the answer to one
    void keyex_recv_relay(XnPacket *packet, XnIpAddr src, XnIpPort src_port,
                          XnKeyExRelayMsg *msg, UINT size);
    // begin assoc's key exchange, or send its message again
    void sec_assoc_connect(XnSecAssoc *assoc);
    // keep packet until assoc is ready. begin the key exchange if none has
    void sec_assoc_queue(XnSecAssoc *assoc, XnPacket *packet);
    // an association's timer: send again what waits for an answer, or reset the
    // association after the last try. SEC_STATE_USERS_SENT has no last try
    void sec_assoc_timer(XnTimer *timer);
    // start a logon through server, the secure address of the logon server. it
    // is for the XN_USERS users of xuids, or for null those the stack has.
    // logon_end must have ended any logon before it. event is set whenever
    // logon_poll has news. a server of 0 makes the logon LOGON_DONE at once,
    // and one with no association LOGON_FAILED. where event names no event,
    // nothing starts
    void logon_start(XnIpAddr server, const ULONGLONG *xuids, HANDLE event);
    // change the users to the XN_USERS of xuids, and have every server
    // authenticate them again, in LOGON_USERS. a user who stays keeps his
    // attributes and events. the events of one who leaves must be removed
    // first, or they are never let go. it returns FALSE, and does nothing, for
    // null or for a logon that is not LOGON_DONE
    BOOL logon_users_set(const ULONGLONG *xuids);
    // start or carry on the NAT probe, and return its NAT_PROBE_ state. a
    // caller polls while that is NAT_PROBE_PENDING. once nat_probe_state holds
    // a result, every later call returns it, even after a new logon. server is
    // the secure address of the second server. the first is the logon server.
    // without a logon, it is a ready server whose association is for neither
    // XO_SERVICE_NAT_PROBE nor service 0x11. with reset set, the end of the
    // probe resets an association it connected or sent on
    DWORD nat_probe(XnIpAddr server, BOOL reset);
    // send packet, whose IP header is filled in. one of the security goes under
    // its destination's association, and waits there for the keys. before
    // LOGON_DONE, one to a server doesn't wait. one outside the security needs
    // PKTF_INSECURE, unless the console sends it to itself. what can't go is
    // completed unsent
    void ip_output(XnPacket *packet, XnRoute **route);
    // fill in packet's IP header, and send it as ip_output does. it raises to
    // DPC level itself
    void ip_send(XnPacket *packet, XnIpAddr dst, BYTE protocol,
                 XnRoute **route);
    // take an association, SEC_STATE_NEW. with none free, it takes over the
    // reset one whose console has gone unheard the longest. a server's is never
    // taken. it returns null when there is none
    XnSecAssoc *sec_assoc_alloc(void);

    // what IP receives: datagrams, fragments, key exchanges and control
    // messages; and the associations made, and found by their SPI

    // return the association at secure address spi, or null. it may be reset
    XnSecAssoc *sec_assoc_lookup(XnIpAddr spi);
    // each returns null where sec_assoc_alloc does. xnkid must point to the
    // xnkid in a registered XnKeyReg, and not to a copy. the key's kind says
    // whether the peer is on the system link or online
    XnSecAssoc *sec_assoc_create_peer(const XNADDR *xnaddr, const XNKID *xnkid);
    XnSecAssoc *sec_assoc_create_server(XnIpAddr server, DWORD service_id);
    void sec_assoc_send_waiting(XnSecAssoc *assoc);
    // make assoc SEC_STATE_READY, and send what waits on it. with notify set
    // and nothing waiting, it sends SEC_MSG_HELLO, since the peer waits for a
    // packet under the keys
    void sec_assoc_ready(XnSecAssoc *assoc, BOOL notify);

    // the keyex_recv_ members take a key exchange message, of size bytes at
    // data. one that fails a check is dropped. src and src_port are its
    // sender's, or 0 where it came through the logon server

    void keyex_recv_peer(XnPacket *packet, XnIpAddr src, XnIpPort src_port,
                         BYTE *data, UINT size);
    // the logon server's reply also makes the logon LOGON_DONE, or
    // LOGON_CHALLENGED where it holds a challenge
    void keyex_recv_server_reply(XnPacket *packet, XnIpAddr src, WORD src_port,
                                 BYTE *data, UINT size);
    // it drops every reply: nothing sets SEC_ASSOC_TICKET
    void keyex_recv_ticket_reply(XnPacket *packet, XnIpAddr src, WORD src_port,
                                 const BYTE *data, UINT size);
    INT server_to_in_addr(XnIpAddr server, DWORD service_id,
                          IN_ADDR *result); // XNetServerToInAddr's work
    // it takes a message of any type, and QoS's probes and replies
    void keyex_recv(XnPacket *packet, XnIpAddr src, XnIpPort src_port,
                    BYTE *data, UINT size);
    // the message came inside assoc, in the packet of sequence seq
    void sec_control_recv(XnPacket *packet, XnSecAssoc *assoc, DWORD seq,
                          BYTE *data, UINT size);
    // take a UDP datagram to a secure port, of size bytes from its header at
    // udp. it is decrypted in place, and its contents go to the sockets or to
    // sec_control_recv. its IP header's source becomes the association's secure
    // address. one with an SPI of 0 is a key exchange message
    void esp_recv(XnPacket *packet, XnIpHeader *ip, XnUdpHeader *udp,
                  UINT size);
    // size counts from the UDP header
    void ip_recv_udp(XnPacket *packet, XnIpHeader *ip, XnUdpHeader *udp,
                     UINT size);
    // take the IP datagram at packet's data. packet stays the caller's
    void ip_recv(XnPacket *packet);
    // keep a fragment, and hand its datagram to ip_recv once it is whole. a
    // fragment that doesn't fit the others drops the datagram
    void ip_recv_fragment(XnPacket *packet, XnIpHeader *ip, UINT header_size,
                          UINT total_size);

    // ICMP

    // take an ICMP message, of size bytes at data. it follows a redirect, and
    // answers an echo request while ADDRESSING_ICMP_ECHO is set
    void icmp_recv(XnPacket *packet, XnIpHeader *ip, BYTE *data, UINT size);

    // the addressing: its states, what each sends and receives of DHCP, PPPoE
    // and PPP, the settings applied and its timer

    void addressing_stop(void);
    // copy src, up to src_length characters, to dst and end it with a 0. it
    // returns FALSE, with dst empty, where dst_size is too small
    BOOL string_copy_bounded(char *dst, UINT dst_size, const char *src,
                             UINT src_length);
    // return whether two names agree, case aside. only the first half of each
    // is compared. names of one character, or of over 64, all agree with
    // one another
    BOOL pppoe_names_equal(const char *first, int first_length,
                           const char *second, int second_length);
    INT network_status_get(XnNetworkStatus *status); // it returns 0
    void addressing_lease_apply(void);
    // save the PPPoE session and any DHCP lease with enough time remaining. set
    // lease_saved to zero if no lease qualifies. return TRUE after saving. for
    // null settings, report only whether there is anything to save
    BOOL addressing_lease_save(XnSettings *settings);
    // make port, in host order, the secure port, or XNET_PORT_SECURE_DEFAULT
    // for 0. while a DHCP lease that a server has confirmed is held, settings
    // gets port as nat_port. its nat_gateway gets that server's Ethernet
    // address. settings must not be null. it returns whether settings
    // changed
    BOOL secure_port_set(XnSettings *settings, WORD port);
    void dhcp_send(void);
    void pppoe_send_discovery(void);
    void pppoe_send_padt(const BYTE *dst, WORD type, WORD session);
    // take the option at data in a configure message. protocol selects LCP or
    // IPCP, and code is the message code. returns PPP_OPTION_ACCEPT, _NAK,
    // _REJECT or _MALFORMED. on a NAK, write the value to ask for at *reply and
    // advance *reply past it. reply may be null. with apply set, the option
    // also takes effect, but an option in a request does so only if accepted
    // and reply is null
    UINT ppp_option_take(const BYTE *data, WORD protocol, BYTE code,
                         BYTE **reply, BOOL apply);
    // send a PPP packet of code, whose data is up to four buffers. dst, type
    // and session give a PPPoE session's access concentrator, Ethernet type and
    // id. a null dst means the stack's own session
    void ppp_send(WORD protocol, BYTE code, BYTE id, const void *data1,
                  UINT size1, const void *data2, UINT size2, const void *data3,
                  UINT size3, const void *data4, UINT size4, const BYTE *dst,
                  WORD type, WORD session);
    void pap_send_request(void);
    // end the PPPoE session of dst, type and session, which are as ppp_send's.
    // a null dst ends the stack's own, and forgets it. for a session of 0
    // nothing is sent
    void pppoe_terminate(const BYTE *dst, WORD type, WORD session);
    // send a configure request: LCP's in ADDRESSING_PPP_LCP, or else IPCP's
    void ppp_send_configure_request(void);
    // enter state and send the corresponding request. retry resends in the same
    // state. state changes increment dhcp_xid, so callers decrement it first to
    // preserve a DHCP transaction. exhausted retries select ADDRESSING_NONE
    // unless the title requested ADDRESSING_AUTOIP as the DHCP fallback
    void addressing_set_state(BYTE state, DWORD retry);
    // enter state, a phase of PPP. it passes over the authentication where the
    // peer asks for none. ADDRESSING_PPP_UP with no address ends in
    // ADDRESSING_NONE
    void ppp_set_phase(BYTE state);
    // take arp_probe's answer. station is not read
    void addressing_probe_answered(const BYTE *station);
    // give up the console's address, its routes and the PPPoE session. every
    // association but a LAN peer's is reset, and so are the TCP connections
    // outside the security. the station address and the secure port go back to
    // their defaults. the addressing's fields ahead of addressing_timer are
    // cleared
    void addressing_reset(void);
    // xnet_settings_apply's work
    INT settings_apply(const XnSettings *settings, DWORD flags);
    // stay in ADDRESSING_NONE until settings_apply. addressing_reset releases a
    // held address. otherwise add status to network_status. a lease in renewal
    // no longer counts as held, so its address stays in use without further
    // renewal
    void addressing_give_up(DWORD status);
    // size counts from past the UDP header
    void dhcp_recv(XnPacket *packet, XnUdpHeader *udp, UINT size);
    void ppp_recv_control(XnPacket *packet, WORD protocol);
    void ppp_recv_auth(XnPacket *packet, WORD protocol);
    // PPP's tick: send echoes, and give up addressing if the peer is silent
    void ppp_keepalive(void);
    void addressing_timer_fire(XnTimer *timer);
    void pppoe_recv(XnPacket *packet, UINT type); // type is its ENET_TYPE_
    NTSTATUS addressing_init(void); // it returns STATUS_SUCCESS

    // DNS

    // make lookup final with status, and set its event
    void dns_complete(XnDnsLookup *lookup, INT status);
    INT dns_release(XNDNS *result); // XNetDnsRelease's work
    // send the DNS query and start its timer. if no DNS server is configured,
    // finish with WSAHOST_NOT_FOUND. allocation failure skips both the send and
    // the timer, so a failed first allocation leaves the lookup pending
    // indefinitely
    void dns_send(XnDnsLookup *lookup);
    // take an answer, the size bytes past the UDP header at udp
    void dns_recv(XnPacket *packet, BYTE *udp, UINT size);
    void dns_timer(XnTimer *timer);
    INT dns_lookup(const char *host, HANDLE event,
                   XNDNS **result); // XNetDnsLookup's work

    // QoS: a lookup's probes of its targets, and a listener's replies

    void qos_lookup_signal(XnQosLookup *lookup); // it sets lookup's event
    // store the performance counter in *time. replace zero with one because
    // zero means no timestamp
    void qos_time_now(LARGE_INTEGER *time);
    DWORD qos_time_usec_between(const LARGE_INTEGER *end,
                                const LARGE_INTEGER *start);
    // values must be sorted, and count above 0
    DWORD qos_median(const DWORD *values, UINT count);
    void qos_sort(DWORD *values, int count); // the least first
    // return the rate to target that its pairs of probes show, in bits per
    // second. with down set, it is the rate back. where no pair has a spacing
    // that way, the result is garbage
    DWORD qos_target_bits_per_sec(XnQosLookup *lookup, XnQosTarget *target,
                                  BOOL down);
    // answer the request at entry, with the listener's data or a pair
    void qos_listener_send_reply(XnQosListener *listener, LIST_ENTRY *entry);
    // answer the first request that waits. where the listener's rate has no
    // room for the reply yet, set its timer instead
    void qos_listener_pace(XnQosListener *listener);

    // send a probe to target. paired lookups send pairs until only the target
    // data remains outstanding

    void qos_target_send_probe(XnQosLookup *lookup, XnQosTarget *target);
    // it also asks the logon server to connect the target
    void qos_target_send_connect(XnQosLookup *lookup, XnQosTarget *target);
    // it probes inside the target's association
    void qos_target_send_secure_probe(XnQosLookup *lookup, XnQosTarget *target);

    // fill in the target's results from the pairs answered. with none, the
    // round trips are QOS_RTT_MAX and the rates are left as they are
    void qos_target_fill_info(XnQosLookup *lookup, XnQosTarget *target);
    // make the target's results final
    void qos_target_complete(XnQosLookup *lookup, XnQosTarget *target);
    // free packet, which may be null, now or once it is sent
    void qos_packet_free(XnPacket *packet);
    // take a lookup's probe for a listener, whose reply waits its turn
    void qos_listener_recv_probe(XnPacket *packet, XnIpAddr src, WORD src_port,
                                 BYTE *data, UINT size);
    void qos_listener_free(XnQosListener *listener); // listener may be null
    // move target to state. one that comes to QOS_TARGET_DONE is completed
    void qos_target_set_state(XnQosLookup *lookup, XnQosTarget *target,
                              BYTE state);
    // carry the lookup on: time its targets out, send the probes its rate
    // allows, and set its timer
    void qos_lookup_step(XnQosLookup *lookup);
    void qos_lookup_recv_reply(XnPacket *packet, XnIpAddr src, WORD src_port,
                               BYTE *data, UINT size);
    // take a target's answer to qos_target_send_connect. the target is reached
    // at src and src_port from now on
    void qos_lookup_recv_connect_reply(XnPacket *packet, XnIpAddr src,
                                       XnIpPort src_port, BYTE *data,
                                       UINT size);
    void qos_lookup_recv_secure_reply(XnPacket *packet, XnSecAssoc *assoc,
                                      BYTE *data, UINT size);
    // tell the lookups that wait on assoc that it is ready or reset
    void qos_sec_assoc_changed(XnSecAssoc *assoc);

    // the winsock_ methods implement the calls declared in winsockx.h. on
    // failure they set the last error for the calling thread

    NTSTATUS sock_init(XnInitParams *init);
    void sock_free(XnSocket *sock); // sock_close must be done with it
    // let go of the socket's reference to packet, an XnSocketPacket. it is
    // freed now, or once the adapter has sent it
    void sock_packet_release(XnPacket *packet);
    void sock_recv_flush(XnSocket *sock); // what it has received is freed
    INT winsock_shutdown(SOCKET s, INT how);
    INT winsock_ioctlsocket(SOCKET s, LONG cmd, DWORD *argp);
    // set buffer sizes in bytes, capped at the configured limits. streams past
    // TCP_STATE_LISTEN reject a smaller receive buffer with XN_E_INVAL but
    // still apply the send size
    NTSTATUS sock_set_buffer_sizes(XnSocket *sock, INT send_size,
                                   INT recv_size);
    // bind sock to port, or for 0 to the next free one from 1024 to 1255. it
    // returns 0, or XN_E_ADDRINUSE
    NTSTATUS sock_bind(XnSocket *sock, XnIpPort port);
    // add an entry for each socket of set, from entry_count on, and hold each
    // socket once. set may be null. it returns 0, or the Winsock error of a
    // socket it can't hold. the sockets before that one stay held
    INT select_entries_add(fd_set *set, XnSelectEntry *entries, INT entry_count,
                           DWORD events);
    // return the requested ready events. failed streams report SOCK_EVENT_ERROR
    // even if unrequested. after SOCKF_CONNECT_SEEN, polling only for
    // SOCK_EVENT_ERROR returns zero, but wait modes other than SOCK_POLL_ONLY
    // still arm that event. reporting SOCK_EVENT_CONNECT sets
    // SOCKF_CONNECT_SEEN except in SOCK_POLL_ARM_PEEK mode
    DWORD sock_poll_events(XnSocket *sock, DWORD events, INT wait);
    // queue a receive until data arrives and return XN_E_IO_PENDING. a missing
    // event or pending receive returns XN_E_WOULDBLOCK. keep request directly
    // if it uses the socket event. otherwise copy it or return XN_E_NOBUFS if
    // allocation fails
    NTSTATUS sock_queue_recv(XnSocket *sock, XnSocketRecvRequest *request);
    // request requires an overlapped structure. return zero if there is space
    // to send. otherwise queue a copy and return XN_E_IO_PENDING. return
    // XN_E_WOULDBLOCK for an existing request or XN_E_NOBUFS on allocation
    // failure
    NTSTATUS sock_queue_send(XnSocket *sock, XnSocketSendRequest *request);
    // wait below DPC level for one of the requested socket events. timeout is
    // in milliseconds. zero waits indefinitely and values of 0x80000000 or more
    // expire immediately. return zero, XN_E_TIMEDOUT or the socket error
    NTSTATUS sock_wait(XnSocket *sock, DWORD events, DWORD timeout);
    // complete request, which may be null, with status. it sets the event, and
    // frees a copy. the caller fills in the overlapped's Offset and
    // InternalHigh first
    void sock_request_complete(XnSocket *sock, XnSocketRequest *request,
                               NTSTATUS status);
    // reset the TCP connections to addr, or for 0 those outside the security
    void tcp_reset_from(XnIpAddr addr);
    // end sock's requests, and let go of all it has to read and send
    void sock_drain(XnSocket *sock);
    INT winsock_setsockopt(SOCKET s, INT level, INT optname, const char *optval,
                           INT optlen);
    INT winsock_bind(SOCKET s, const sockaddr *name, INT namelen);
    INT winsock_connect(SOCKET s, const sockaddr *name, INT namelen);
    INT winsock_select(INT nfds, fd_set *readfds, fd_set *writefds,
                       fd_set *exceptfds, const timeval *timeout);
    BOOL winsock_get_overlapped_result(SOCKET s, WSAOVERLAPPED *overlapped,
                                       DWORD *transferred, BOOL wait,
                                       DWORD *flags);
    INT winsock_cancel_overlapped_io(SOCKET s);
    // WSARecv's and WSASend's work, once the socket is held. each returns 0, a
    // failure, or XN_E_IO_PENDING for an overlapped request that goes on
    NTSTATUS sock_recv(XnSocket *sock, XnSocketRecvRequest *request);
    NTSTATUS sock_send(XnSocket *sock, XnSocketSendRequest *request);
    // find a socket of type for local port src_port and peer dst at dst_port.
    // prefer an exact peer match over a wildcard. skip_closing excludes
    // SOCKF_CLOSING sockets. return null on a miss
    XnSocket *sock_lookup(WORD src_port, XnIpAddr dst, WORD dst_port, BYTE type,
                          BOOL skip_closing);
    // close sock, and free it unless it is SOCKF_OWNED. a stream may close
    // gracefully first, on its own, unless abort is set. it returns 0
    NTSTATUS sock_close(XnSocket *sock, BOOL abort);
    INT winsock_recv(SOCKET s, WSABUF *buffers, DWORD buffer_count,
                     DWORD *received, DWORD *flags, WSAOVERLAPPED *overlapped,
                     void *completion_routine);
    INT winsock_send(SOCKET s, WSABUF *buffers, DWORD buffer_count, DWORD *sent,
                     DWORD flags, WSAOVERLAPPED *overlapped,
                     void *completion_routine);
    INT winsock_send_to(SOCKET s, WSABUF *buffers, DWORD buffer_count,
                        DWORD *sent, DWORD flags, const sockaddr *to,
                        INT to_size, WSAOVERLAPPED *overlapped,
                        void *completion_routine);
    void sock_close_all(void);
    // allocate an unlisted socket from the stack or kernel pool. tcp selects a
    // stream. at cfgSockMaxSockets, drop a closing stream. return null if none
    // can be dropped or allocation fails
    XnSocket *sock_alloc(BOOL tcp, BOOL pool);
    INT winsock_closesocket(SOCKET s);
    void sock_term(void);
    SOCKET winsock_socket(INT af, INT type, INT protocol);

    // TCP

    // cut seq_start to seq_end, the numbers a segment spans, to tcp's receive
    // window. it returns whether any are left. for a segment that spans none,
    // it returns whether its number is in the window or at either end
    BOOL tcp_window_trim(XnTcpSocket *tcp, DWORD seq_start, DWORD seq_end,
                         DWORD *trimmed_start, DWORD *trimmed_end);
    // return the sequence number for a segment with no data: seq_send_next, or
    // the end of the peer window if the window has shrunk to end before
    // seq_send_next
    DWORD tcp_ack_seq(XnTcpSocket *tcp);
    // move seq_recv_next past size bytes, and set recv_window to match. after a
    // read, a call with a size of 0 grows recv_window into the room it made
    void tcp_recv_advance(XnTcpSocket *tcp, UINT size);
    // work the round trip of the segment being timed, which ends now, into rto.
    // rtt_tick must be set, and is cleared
    void tcp_rtt_update(XnTcpSocket *tcp);
    // put buffer, whose data begins at seq, on received ahead of the pieces
    // that came out of sequence. at least one such piece must be there. seq is
    // seq_recv_next. it returns the bytes now in sequence from there on
    DWORD tcp_recv_insert_in_order(XnTcpSocket *tcp, DWORD seq,
                                   XnTcpRecvBuffer *buffer);
    // insert buffer into received in sequence order. seq starts beyond
    // seq_recv_next. if seq falls within a queued segment, discard the entire
    // buffer even if it extends past the segment
    void tcp_recv_insert_out_of_order(XnTcpSocket *tcp, DWORD seq,
                                      XnTcpRecvBuffer *buffer);
    // give tcp's waiting receive the data that begins at seq_recv_next, and
    // return the bytes it took. it completes once full, or for a TCP_PSH or
    // TCP_URG in flags
    UINT tcp_recv_direct(XnTcpSocket *tcp, BYTE flags, const BYTE *data,
                         UINT size);
    // drop the newest of tcp's pending connections, down to max
    void tcp_pending_trim(XnTcpSocket *tcp, UINT max);
    // move what tcp has received to request, and return the bytes moved.
    // recv_size must not be 0. request's size comes back 0 once it is to
    // complete, full or not
    UINT tcp_recv_copy(XnTcpSocket *tcp, XnSocketRecvRequest *request);
    // take a packet for data_size bytes to dst, as packet_alloc does, and write
    // its ports. one to a secure dst is of the security. any other leaves the
    // console only where tcp is SOCKF_INSECURE, which a null tcp is not
    XnPacket *tcp_packet_alloc(XnTcpSocket *tcp, XnIpAddr dst, WORD src_port,
                               WORD dst_port, DWORD flags, UINT data_size,
                               UINT header_space,
                               XnPacketCompletionRoutine complete);
    void tcp_seg_complete(XnPacket *packet);
    // send seg with the current acknowledgement and window. rexmit indicates a
    // retry. if the adapter still holds the segment, skip transmission but
    // increment the send count. sending the first segment in send_packets also
    // sets rexmit_tick
    void tcp_seg_xmit(XnTcpSocket *tcp, XnTcpSegment *seg, BOOL rexmit);
    // end tcp's connection with status. it returns tcp, now on sockets_reset. a
    // pending or closing one is closed for good instead, and it returns null.
    // for a connection that never came up, XN_E_CONNRESET becomes
    // XN_E_CONNREFUSED
    XnTcpSocket *tcp_reset(XnTcpSocket *tcp, NTSTATUS status);
    // take a connection onto listener's pending list. it returns null when the
    // list is full or there is no socket
    XnTcpSocket *tcp_pending_new(XnTcpSocket *listener);
    // send a reset to dst with sequence number seq, acknowledgement ack and
    // TCP_RST added to flags. tcp may be null as in tcp_packet_alloc
    void tcp_xmit_rst(XnTcpSocket *tcp, XnIpAddr dst, WORD src_port,
                      WORD dst_port, DWORD seq, DWORD ack, BYTE flags);
    // send the peer a reset. tcp itself is left as it is
    void tcp_xmit_abort(XnTcpSocket *tcp);
    // send an acknowledgement, and clear ack_owed. with no room for the packet,
    // it stays owed
    void tcp_xmit_ack(XnTcpSocket *tcp);
    // return whether the peer's window is still too small for the first
    // segment. SOCKF_PERSIST must be set. once there is room the flag is
    // cleared, and a segment that went as a probe goes again
    BOOL tcp_persist_check(XnTcpSocket *tcp);
    // send the first segment again at once, and enter fast recovery
    void tcp_fast_rexmit(XnTcpSocket *tcp);
    // take the peer's FIN at seq. one ahead of its turn is ignored
    void tcp_recv_fin(XnTcpSocket *tcp, DWORD seq);
    // bring tcp up on the segment that acknowledges its SYN
    void tcp_establish(XnTcpSocket *tcp, const XnTcpHeaderTail *tcp_header);
    // read what tcp has received. with nothing to read, it returns 0 once the
    // peer has sent its FIN. before that it returns the failure that ended the
    // connection, or sock_queue_recv's status
    NTSTATUS tcp_recv(XnTcpSocket *tcp, XnSocketRecvRequest *request);
    // send seg_unsent, which must not be null, if the windows allow, and return
    // whether it went. with nothing in flight, a refusal sets SOCKF_PERSIST
    BOOL tcp_xmit_next(XnTcpSocket *tcp);
    // resend the first queued segment. after tcp_max_rexmit sends, reset the
    // socket. return tcp or null if the reset closed the socket
    XnTcpSocket *tcp_rexmit_timeout(XnTcpSocket *tcp);
    // queue seg, with flags and data_size bytes, and send it as soon as the
    // windows allow. a SYN or a FIN has no data
    void tcp_seg_queue(XnTcpSocket *tcp, XnTcpSegment *seg, BYTE flags,
                       UINT data_size);
    void tcp_timer(XnTimer *timer);
    // queue tcp's SYN, or with ack set its SYN|ACK, in place of a SYN queued
    // before. it returns 0, or resets tcp and returns XN_E_NOBUFS
    NTSTATUS tcp_xmit_syn(XnTcpSocket *tcp, BOOL ack);
    NTSTATUS tcp_xmit_fin(XnTcpSocket *tcp); // it returns 0 or XN_E_NOBUFS
    // process a SYN in TCP_STATE_SYN_SENT. an acknowledgement of the local SYN
    // completes the connection. otherwise reply with SYN|ACK. return FALSE on
    // invalid options or reply failure
    BOOL tcp_recv_syn_ack(XnTcpSocket *tcp, const XnTcpHeaderTail *tcp_header,
                          const BYTE *options, UINT options_size);
    // stop tcp's sending, its receiving or both, as flags has SOCKF_NOMORE_SEND
    // and SOCKF_NOMORE_RECV. a request that waits on either completes with
    // XN_E_SHUTDOWN. stopping the receiving with data unread resets the
    // connection. it then returns XN_E_CONNRESET, or 0 with reset_ok set.
    // stopping the sending queues a FIN. it returns XN_E_NOTCONN in a state
    // that can't send one, and XN_E_NOBUFS with no room for it
    NTSTATUS tcp_shutdown(XnTcpSocket *tcp, DWORD flags, BOOL reset_ok);
    // queue request's data, and send what the windows allow. flags are the
    // packets' PKTF_ flags. it returns 0 with request's size cut to what was
    // queued, or XN_E_NOBUFS with no room for any. it returns the failure that
    // ended the connection, and size then doesn't say what was queued
    NTSTATUS tcp_send(XnTcpSocket *tcp, XnSocketSendRequest *request,
                      DWORD flags);
    // take the peer's acknowledgement: free the segments it covers, and send
    // what it makes room for
    void tcp_recv_ack(XnTcpSocket *tcp, DWORD ack);
    // take a segment of a connection that is up. it returns tcp, or null where
    // the segment has closed it, reset it or brought it to
    // TCP_STATE_TIME_WAIT
    XnTcpSocket *tcp_recv_data(XnTcpSocket *tcp,
                               const XnTcpHeaderTail *tcp_header, BYTE *data,
                               UINT size);
    // close tcp, and return whether it is done. FALSE means that it goes on to
    // close gracefully, until close_tick at the latest. with abort set, or a
    // linger of 0 seconds, it is done at once
    BOOL tcp_close(XnTcpSocket *tcp, BOOL abort);
    // connect to dst at dst_port or answer an incoming SYN if syn_received is
    // set. return zero once started or propagate errors from sock_bind and
    // tcp_xmit_syn. XN_E_ADDRNOTAVAIL covers zero addresses or ports,
    // broadcast, multicast and loopback addresses other than 127.0.0.1.
    // listeners return XN_E_INVAL and pending connections return XN_E_ALREADY.
    // duplicate endpoints or a failed prior attempt to the same peer return
    // XN_E_ADDRINUSE. an established connection that later failed returns its
    // error
    NTSTATUS tcp_connect(XnTcpSocket *tcp, XnIpAddr dst, XnIpPort dst_port,
                         BOOL syn_received);
    // take a SYN for listener, which a new connection answers if there is room
    // for one. it returns FALSE where the options are malformed, and a reset is
    // to answer
    BOOL tcp_recv_syn(XnTcpSocket *listener, const XnTcpHeaderTail *tcp_header,
                      XnIpAddr src, XnIpPort src_port, const BYTE *options,
                      UINT options_size);
    // take a segment. tcp_header is its header past the ports, and data the
    // size bytes past the options
    void tcp_recv_segment(XnPacket *packet, XnIpHeader *ip, XnIpPort src_port,
                          XnIpPort dst_port, XnTcpHeaderTail *tcp_header,
                          BYTE *data, UINT size);

    // UDP and VDP

    // stop sock's sending, its receiving or both, as flags has
    // SOCKF_NOMORE_SEND and SOCKF_NOMORE_RECV. a request that waits on either
    // completes with XN_E_SHUTDOWN. stopping the receiving frees what has come.
    // it returns 0
    NTSTATUS udp_shutdown(XnSocket *sock, DWORD flags);
    // read the first datagram received. one too long for request is cut, and
    // returns XN_E_MSGSIZE. with none, it returns sock_queue_recv's status
    NTSTATUS udp_recv(XnSocket *sock, XnSocketRecvRequest *request);
    // send request's datagram, to its address or else sock's. a VDP socket's
    // begins with the 2-byte length of its data, and voice data follows the
    // data. flags are the packet's PKTF_ flags. it returns 0, or XN_E_NOBUFS
    // with no room. it returns 0 too for a datagram that ip_output can't send.
    // one to another host outside the security needs a SOCKF_INSECURE socket.
    // XN_E_HOSTUNREACH means a secure address whose association is reset or
    // gone. XN_E_MSGSIZE means a bad length, or more than 1304 bytes to a
    // secure address or 1364 to another. a broadcast inside the security takes
    // 8 fewer
    NTSTATUS udp_send(XnSocket *sock, XnSocketSendRequest *request,
                      DWORD flags);
    // restrict sends and receives to dst and dst_port. zero both to allow any
    // peer. changing peers discards queued input. return zero or the sock_bind
    // error. XN_E_ADDRNOTAVAIL covers a single zero argument, multicast or a
    // loopback address other than 127.0.0.1. broadcast requires SOCKF_BROADCAST
    // or returns XN_E_ACCES
    NTSTATUS udp_connect(XnSocket *sock, XnIpAddr dst, XnIpPort dst_port);
    // give sock a datagram from src and src_port. with is_vdp set, data goes
    // behind its own 2-byte length, and ahead of the vdp_size bytes at vdp. it
    // is dropped where sock's receive buffer is full
    void udp_deliver(XnSocket *sock, XnIpAddr src, WORD src_port, BYTE *data,
                     UINT size, BYTE *vdp, UINT vdp_size, BOOL is_vdp);
    // completion routine for udp_send
    //
    // @hack link: this declaration could sit beside udp_send. it is here to
    // hold the code of udp_send in place
    void udp_send_complete(XnPacket *packet);
    // give a datagram to the sockets on dst_port that take it. one from another
    // console, outside the security, needs a SOCKF_INSECURE socket. a broadcast
    // goes to every UDP socket with SOCKF_BROADCAST, and a VDP datagram to a
    // VDP socket alone
    void udp_recv_datagram(XnPacket *packet, XnIpHeader *ip, XnIpPort src_port,
                           XnIpPort dst_port, BYTE *data, UINT size, BYTE *vdp,
                           UINT vdp_size);

    // the stack's sockets, one after another. sock_next takes null for the
    // first, and both return null past the last
    XnSocket *sock_first(void);
    XnSocket *sock_next(XnSocket *sock);

    // set the fields a connection starts from, for a new stream or one whose
    // connection has ended. the other fields are left as they are
    __forceinline void tcp_init_state(XnTcpSocket *tcp);
};

#define TCP_WINDOW_MAX 0xffff // the largest window TCP's header can give

__forceinline void XnStack::tcp_init_state(XnTcpSocket *tcp)
{
    tcp->linger.l_linger = params.tcp_linger_seconds;
    tcp->recv_mss = tcp->send_mss = TCP_MSS_DEFAULT;
    tcp->linger.l_onoff = 0;
    tcp->seg_unsent = 0;
    tcp->slow_start_threshold = tcp->congestion_window = TCP_WINDOW_MAX;
    tcp->srtt_x8 = 0;
    tcp->rto = tcp->rttvar_x4 =
        params.tcp_initial_rto_seconds * TICKS_PER_SECOND;
    InitializeListHead(&tcp->pending);
    tcp->timer.init(&XnStack::tcp_timer);
}

inline XnSocket *XnStack::sock_first(void)
{
    return sock_next(0);
}

__forceinline XnSocket *XnStack::sock_next(XnSocket *sock)
{
    LIST_ENTRY *entry = sock ? sock->link.Flink : sockets.Flink;
    return entry != &sockets ? (XnSocket *)entry : 0;
}

#endif
