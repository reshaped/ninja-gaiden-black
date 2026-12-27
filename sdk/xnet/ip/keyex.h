// key exchange messages that make association keys with another console or a
// server. the QoS probe and reply travel as two of these messages
#ifndef XNET_IP_KEYEX_H
#define XNET_IP_KEYEX_H
#include <windef.h>

#include "xnet/addr.h"
#include "xnet/xnet.h"

// the head of a record. a control message is one record. a key exchange message
// is a record of its own, then one for each of its options
struct XnSecMsgHeader {
    WORD type; // a KEYEX_ message, a KEYEX_OPT_ option or a SEC_MSG_
    WORD length; // the record's bytes, this header's included
};

// the messages. each goes as UDP between secure ports with an SPI of 0, except
// KEYEX_RELAY_REQUEST, which goes through the logon server in SEC_MSG_KEYEX. a
// KEYEX_PEER_REQUEST is taken either way

// with a console. each carries the sender's KEYEX_OPT_DH_VALUE, except under an
// online peer's key, and ends in KEYEX_OPT_HMAC
#define KEYEX_PEER_REQUEST 0x5800
#define KEYEX_PEER_REPLY 0x5801
// with a server. each carries the sender's KEYEX_OPT_DH_VALUE. the request
// carries KEYEX_OPT_TICKET too, and the reply ends in KEYEX_OPT_SIGNATURE
#define KEYEX_SERVER_REQUEST 0x5802
#define KEYEX_SERVER_REPLY 0x5803
// each is an XnKeyExRelayMsg
#define KEYEX_RELAY_REQUEST 0x5804
#define KEYEX_RELAY_REPLY 0x5805
// QoS's, for a target with no association
#define KEYEX_QOS_PROBE 0x5806
#define KEYEX_QOS_REPLY 0x5807
// with a server, as KEYEX_SERVER_REQUEST and KEYEX_SERVER_REPLY but with no
// KEYEX_OPT_DH_VALUE
#define KEYEX_TICKET_REQUEST 0x5808
#define KEYEX_TICKET_REPLY 0x5809

// the options

// a public Diffie-Hellman value, of DH_VALUE_SIZE bytes
#define KEYEX_OPT_DH_VALUE 0x5880
// the HMAC-SHA1 of the message before it, under its XNKID's registered key
#define KEYEX_OPT_HMAC 0x5881
// XOnline's Kerberos AP request for the server's service, which signs the
// message before it
#define KEYEX_OPT_TICKET 0x5882
// the server's AP reply to that request, which signs the message before it
#define KEYEX_OPT_SIGNATURE 0x5883
#define KEYEX_OPT_PADDING 0x5886 // random bytes that fill a request out
// the logon server's challenge: an XnLogonChallenge cut off after its code
#define KEYEX_OPT_CHALLENGE 0x5887

// whether a message carries the SPI of an association: its lowest byte is 0
// and the rest is not
//
// @hack spelling: the test masks the upper bytes. XnIpAddr's is_secure
// compares the whole value with 0 and gives the same answer
#define KEYEX_SPI_IS_SET(spi) (((spi) & 0xffffff00) != 0 && ((spi) & 0xff) == 0)

// the record that opens KEYEX_PEER_REQUEST and KEYEX_PEER_REPLY. a request
// leaves the responder's SPI and nonce 0
struct XnKeyExPeerMsg {
    XnSecMsgHeader header;
    WORD unk_4; // sent as 0. nothing reads it
    WORD unk_6; // sent as 0. nothing reads it
    XNKID xnkid;
    XnIpAddr spi_initiator;
    XnIpAddr spi_responder;
    BYTE nonce_initiator[8];
    BYTE nonce_responder[8];
    // the sender's keyex_clock. a peer drops a message whose time is no later
    // than the last one's
    __int64 time;
    // both addresses are encrypted from iv under xnkid's registered key
    BYTE iv[8];
    XNADDR xnaddr_initiator;
    XNADDR xnaddr_responder;
};

// how two consoles behind gateways reach each other. the requester sends the
// request to its peer through the logon server. the peer sends the reply
// straight to the requester's online address, which shows the requester where
// the peer is
#pragma pack(push, 2) // sizeof is then the message's 0x2e bytes
struct XnKeyExRelayMsg {
    XnSecMsgHeader header;
    WORD reserved;
    WORD flags; // KEYEX_RELAY_PEER or KEYEX_RELAY_QOS
    XNKID xnkid;
    // the reply repeats nonce and spi, the nonce and SPI of the requester's
    // association. with KEYEX_RELAY_QOS they are the id of its QoS lookup and
    // the index of a target there
    BYTE nonce[8];
    XnIpAddr spi;
    XnIpAddr online_addr; // the requester's, as the logon server sees it
    WORD online_port; // the requester's, in network order
    // the start of the HMAC-SHA1 of the rest of the message, under the key
    // registered for xnkid
    BYTE hmac[12];
};
#pragma pack(pop)

#define KEYEX_RELAY_PEER 0x1 // for a key exchange
#define KEYEX_RELAY_QOS 0x2 // for QoS's connect

#endif
