// the security layer of XNet encrypts traffic with other consoles and servers.
// this header covers associations, keys, control messages, XOnline users, and
// logon and NAT probe states
#ifndef XNET_IP_SEC_H
#define XNET_IP_SEC_H
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>

#include "xnet/addr.h"
#include "xnet/base.h"
#include "xnet/ip/dh.h"
#include "xnet/timer.h"
#include "xnet/xnet.h"

struct XnKeyReg;
struct XnQosListener;

#define XNET_PORT_SECURE_DEFAULT ((WORD)0x020c) // 3074, in network order

#define SEC_HMAC_KEY_SIZE 16

// the keys of one direction of secure traffic
struct XnSecKeys {
    BYTE hmac[SEC_HMAC_KEY_SIZE];
    // for DES, only the first XC_SERVICE_DES_KEYSIZE bytes count
    BYTE des[XC_SERVICE_DES3_KEYSIZE];
    BYTE iv[8]; // esp_iv makes each packet's IV from it
};

// an ESP trailer is the low half of the packet's sequence, then ESP_DIGEST_SIZE
// bytes of its HMAC-SHA1 digest, at ESP_TRAILER_DIGEST
#define ESP_TRAILER_DIGEST 2
#define ESP_DIGEST_SIZE 10
// while the digest is worked out, the sequence's high half stands in its place,
// at ESP_TRAILER_DIGEST. the SPI and then zeros follow it. the digest covers
// them too
#define ESP_TRAILER_SPI 4
#define ESP_TRAILER_ZEROS 8
// how many bytes past the encrypted data the digest covers. between counts
// those ahead of the trailer. the trailer counts up to ESP_TRAILER_ZEROS, and
// the sum is rounded up to a multiple of 4
#define ESP_DIGEST_COVERED(between) (((between) + ESP_TRAILER_ZEROS + 3) & ~3)

// an association's keys for one direction
struct XnSecAssocKeys {
    XnSecKeys keys;
    WORD des_size; // the bytes of keys.des that count, for DES or triple DES
};

// the time XOnline stamps an AP request with, in units of 100 ns. no two
// requests have the same one, and the server's answer repeats it
struct XnApRequestTime {
    // the low half first. a LARGE_INTEGER would align it to 8, and XnSecAssoc
    // keeps it at a multiple of 4
    DWORD parts[2];
};

#define AP_REQUEST_TIMES 8

// what an association with a server keeps. the online id, address and port are
// this console's, as the server reported them. they are 0 under
// SEC_ASSOC_TICKET
struct XnSecAssocServer {
    BYTE online_id[20];
    IN_ADDR online_addr;
    WORD online_port; // network order
    WORD pad_1a;
    DWORD ap_request_count; // since the association was made or reset
    DWORD unk_20; // nothing reads or writes it
    // the times of the last requests. request n has its time at n %
    // AP_REQUEST_TIMES. an answer that repeats none of them is dropped
    XnApRequestTime ap_request_times[AP_REQUEST_TIMES];
    DWORD qos_refs; // the QoS targets whose assoc is this one
    // under SEC_ASSOC_TICKET, the id of the exchange's key, whose 16 bytes
    // follow the id. nothing sets it
    const XNKID *xnkid;
};

// a security association: the keys and the state of the secure traffic with one
// console or one server
struct XnSecAssoc {
    // SEC_ASSOC_ flags. lan, online_peer and server name the first three bits
    //
    // @hack type: the union adds these names although code could test flags
    union {
        WORD flags;
        struct {
            WORD lan : 1;
            WORD online_peer : 1;
            WORD server : 1;
        };
    };
    BYTE state; // a SEC_STATE_
    BYTE retries; // the resends left before the timer resets it
    // the SPI, which the peer puts in what it sends here. it is also the secure
    // address a title knows the peer by, 0.x.y.i. i is the association's index
    // in sec_assocs, and x.y the sec_assoc_seq it was made with
    DWORD spi;
    DWORD peer_spi; // the peer's, put in what is sent to it
    // recv_seq is the first sequence that recv_window has a bit for. bit i is
    // set once sequence recv_seq + i has come. a packet before recv_seq, or one
    // that has come, is dropped
    DWORD recv_seq;
    DWORD recv_window;
    DWORD xmit_seq; // the last sequence sent, 0 before the first
    DWORD recv_tick; // when the last packet came under the keys
    DWORD xmit_tick; // when the last packet went under the keys
    DWORD pulse_tick; // when sec_assoc_sweep last sent a pulse or a hello
    // once ready, a pulse or a hello goes after this long with nothing sent
    DWORD pulse_interval_ticks;
    DWORD timeout_ticks; // once ready, it is reset after this long unheard
    XnPacketQueue waiting; // packets to send once the exchange is done
    XnTimer timer; // sends again what waits for an answer
    BYTE nonces[2][8]; // indexed by SEC_NONCE_
    XnSecAssocKeys keys[2]; // indexed by SEC_KEYS_
    // where the peer is reached. it is IPADDR_SYSTEM_LINK for a LAN peer, and 0
    // while an online peer's is not known
    XnIpAddr peer_addr;
    WORD peer_port; // network order
    WORD pad_be;
    union {
        // with a console
        struct {
            XnKeyReg *key_reg;
            XNADDR peer_xnaddr;
            // the time of the peer's last key exchange message. one no later is
            // a replay, and dropped
            __int64 peer_keyex_time;
        };
        // with a server
        struct {
            DWORD service_id;
            XnSecAssocServer server_info;
        };
    };
};

#define SEC_NONCE_INITIATOR 0
#define SEC_NONCE_RESPONDER 1
#define SEC_KEYS_RECV 0
#define SEC_KEYS_XMIT 1
// the digests that an association's keys are cut from: two for what the
// initiator sends, two for what the responder sends, and one for both IVs
#define SEC_DERIVE_DIGESTS 5

// XnSecAssoc's flags. an association is of one kind: SEC_ASSOC_LAN,
// SEC_ASSOC_ONLINE_PEER, SEC_ASSOC_SERVER or SEC_ASSOC_TICKET

#define SEC_ASSOC_LAN 0x1 // a console reached by its Ethernet address
#define SEC_ASSOC_ONLINE_PEER 0x2 // a console reached by IP
#define SEC_ASSOC_SERVER 0x4 // an XOnline service's server
#define SEC_ASSOC_DELETE_SENT 0x8 // send the peer no SEC_MSG_DELETE
// server_to_in_addr gave a title its address. nothing tests it
#define SEC_ASSOC_TITLE_SERVER 0x10
// a server whose exchange is by ticket alone. nothing sets it
#define SEC_ASSOC_TICKET 0x20
#define SEC_ASSOC_UNK_40 0x40 // nothing sets it
// the associations that go by IP, from the console's address and secure port
#define SEC_ASSOC_ROUTED                                                       \
    (SEC_ASSOC_ONLINE_PEER | SEC_ASSOC_SERVER | SEC_ASSOC_TICKET |             \
     SEC_ASSOC_UNK_40)

// an association's states, in order. it takes packets under its keys from
// SEC_STATE_ANSWERED on, and sends them from SEC_STATE_READY on. only the
// answer to the logon's challenge is sent before that, in
// SEC_STATE_CHALLENGED

#define SEC_STATE_FREE 0
#define SEC_STATE_RESET 1 // it carries nothing more, but keeps its SPI
#define SEC_STATE_NEW 2 // no key exchange has begun
#define SEC_STATE_SENT 3 // its request waits for a reply
// it answered a peer's request. it waits for a packet under the keys
#define SEC_STATE_ANSWERED 4
// the logon server's reply held a challenge. it waits for the server's first
// packet after the answer
#define SEC_STATE_CHALLENGED 5
#define SEC_STATE_READY 6 // the exchange is done
#define SEC_STATE_HEARD 7 // a packet under the keys has come
#define SEC_STATE_USERS_SENT 8 // SEC_MSG_USERS waits for its answer

// a title's key for the exchanges with its peers. nothing registers one
struct XnKeyReg {
    XNKID xnkid;
    BYTE hmac[SEC_HMAC_KEY_SIZE]; // for the digests and the keys derived
    BYTE des[XC_SERVICE_DES3_KEYSIZE]; // for the addresses in the messages
    BYTE dh_private[DH_VALUE_SIZE];
    BYTE dh_public[DH_VALUE_SIZE];
    XnQosListener *qos_listener; // null: nothing sets it
};

#define USER_ATTR_SLOTS 15
#define USER_EVENTS 3

// a user signed in to XOnline. XnStack's users keep the logon's order
struct XnUser {
    ULONGLONG xuid; // 0 for no user
    // the user's attributes, 1 to 4 words each. an attribute's first word names
    // the slot it begins at
    DWORD attrs[USER_ATTR_SLOTS];
    DWORD state;
    PKEVENT events[USER_EVENTS]; // set when an attribute changes, or null
    DWORD session[2];
    DWORD data_size;
    BYTE data[32];
};

// the fields of an attribute's first word
#define USER_ATTR_WORDS_MASK 0x3 // the attribute's words, less one
#define USER_ATTR_SLOT_SHIFT 2
#define USER_ATTR_SLOT_MASK 0x1f // applied after the shift
#define USER_ATTR_VERSION_MASK 0xffffff00 // 0 for a slot with no attribute

// user_changes's flags: what the next pulse tells the logon server of a user.
// nothing sets any of them
#define USER_CHANGED_STATE 0x1
#define USER_CHANGED_SESSION 0x2
#define USER_CHANGED_DATA 0x4

// the control messages, one to a packet, under an association's keys. each is
// an XnSecMsgHeader and what follows it

#define SEC_MSG_DELETE 0x5300 // the association is gone. a DWORD says why
#define SEC_DELETE_NO_REASON 0
#define SEC_DELETE_KEY_UNREGISTERED 1
#define SEC_MSG_HELLO 0x5301 // empty, so that the peer hears something
// to a server: the sequence of the SEC_MSG_ATTRS it acknowledges, or 0. a pulse
// to the logon server then carries what has changed in each user
#define SEC_MSG_PULSE 0x5302
// a key exchange message that the logon server passes on. ahead of it are the
// 20 bytes of a console's online id. in one sent to the server, that is the
// console to pass it to
#define SEC_MSG_KEYEX 0x5304
#define SEC_MSG_USERS 0x5305 // to a server: an AP request for new users
#define SEC_MSG_USERS_ACK 0x5306 // its answer: the time of that request
#define SEC_MSG_QOS_PROBE 0x5307
#define SEC_MSG_QOS_REPLY 0x5308
// from the logon server: the last sequence it took, then users' attributes
#define SEC_MSG_ATTRS 0x5309
#define SEC_MSG_CHALLENGE_ANSWER 0x530a // an XnLogonAnswer
#define SEC_MSG_NAT_PROBE 0x530b
#define SEC_MSG_NAT_PROBE_ANSWER 0x530c

// the logon's states, XnStack's logon_state

#define LOGON_NONE 0
#define LOGON_FAILED 1 // the server's association is missing or reset
#define LOGON_KEYEX 2 // the key exchange with the logon server runs
#define LOGON_CHALLENGED 3 // the server's challenge waits for logon_poll
#define LOGON_READING 4 // the disc's sector for the answer is being read
#define LOGON_ANSWERED 5 // the answer waits for a packet from the server
#define LOGON_DONE 6
#define LOGON_USERS 7 // the servers authenticate a new list of users

// the NAT probe's states, XnStack's nat_probe_state. the probe asks whether the
// console's gateway shows every server the same port for the secure port. it
// compares what a first server saw with what a second one did

#define NAT_PROBE_NONE 0 // none has run, or there is no NAT
// they see the same port. nat_probe also answers so once secure_port_set has
// given nat_port, and where it can't tell
#define NAT_PROBE_MAPPED 1
// they see the same port, but the second never answered the probe
#define NAT_PROBE_NO_ANSWER 2
#define NAT_PROBE_OTHER_PORT 3 // they differ, or there is no first server
#define NAT_PROBE_PENDING 4 // nat_probe is to be called again

// run the code of the logon server's challenge, whose signature must hold. ebp
// gives the code its own address, and edx gives it data. edi is 0x100 bytes
// before the code, where it writes its output. ebx, esi, edi, ebp and the flags
// are kept
extern "C" void __fastcall xnet_call_code(void *code, void *data);

#endif
