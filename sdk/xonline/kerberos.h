// the Kerberos exchanges at logon get a machine account for the console, an
// account ticket for its users and tickets for its services
#ifndef XONLINE_KERBEROS_H
#define XONLINE_KERBEROS_H

#include <winnt.h>
#include <xonline.h>

struct KrbIntList;

// the most requests an exchange keeps the nonces of
#define XO_KERB_NONCES 8

// a TGS request for up to XO_KERB_NORMAL_SERVICES services gives each id as a
// DWORD. a larger request gives up to XO_KERB_NORMAL_SERVICES ids below
// XO_KERB_COMPACT_ID_END as bytes, and up to XO_KERB_EXTRA_SERVICES others as
// DWORDs
#define XO_KERB_NORMAL_SERVICES 12
#define XO_KERB_EXTRA_SERVICES 4
#define XO_KERB_COMPACT_ID_END 0x100

// the bits of a service ticket's rate_limit that hold the seconds XNet's sends
// may run ahead of the rate. the bits above them hold the rate, in bits a
// second
#define XO_RATE_LIMIT_SECONDS 0xff

// the KDC's errors the logon tells apart. the reader of a reply returns one
// in the low 16 bits of an NTSTATUS
#define KDC_ERR_C_PRINCIPAL_UNKNOWN 6
#define KDC_ERR_CLIENT_REVOKED 18
#define KDC_ERR_TGT_REVOKED 20
#define KDC_ERR_PREAUTH_FAILED 24
#define KDC_ERR_PREAUTH_REQUIRED 25
#define KRB_AP_ERR_BAD_INTEGRITY 31
#define KRB_AP_ERR_TKT_EXPIRED 32
#define KRB_AP_ERR_SKEW 37
#define KRB_ERR_GENERIC 60 // kerberos.cpp's own, for any other failure
// kerberos.cpp's own, for data that is empty or ends inside a value
#define KDC_ERR_MORE_DATA ((NTSTATUS)0x80000001)

#pragma pack(push, 4)

// the console's machine account, as its server's reply carries it
struct XoMachineAccount {
    ULONGLONG machine_id;
    BYTE gamertag[16];
    BYTE domain[20];
    BYTE realm[24];
    BYTE key[16];
};

// an AS exchange and what it gets: an account ticket, or the machine account.
// a logon chains its AS exchanges, and makes each with the ticket of the one
// before. the account ticket cache finds a ticket by machine_id and users. it
// keeps the times, and the fields from name to the end
struct XoAccountTicket {
    // the machine account's id, or 0 in the exchange that gets it
    ULONGLONG machine_id;
    // the users the chain has asked for so far, 0 after the last
    ULONGLONG users[XONLINE_MAX_LOGON_USERS];
    // the ticket's life, as FILETIMEs read as numbers
    LARGE_INTEGER start_time;
    LARGE_INTEGER end_time;
    DWORD nonce_count;
    DWORD nonces[XO_KERB_NONCES]; // one for each request sent, in order
    BYTE key[16]; // the account's key
    // the request's key: key, or one made from it and chained's session key
    BYTE request_key[16];
    // the e-data of the KDC's last error, for the next request to send back
    DWORD pa_data_length;
    BYTE pa_data[0x28];
    // the chain's ticket before this one, or null. as_request_take frees it
    XoAccountTicket *chained;
    XoMachineAccount *machine_account; // what the exchange got, or null
    char name[0x40];
    char realm[0x18];
    char request_realm[0x18]; // the realm the request asked
    BYTE unk_120[0x20];
    BYTE session_key[16]; // sealed in the cache
    BYTE signature[20]; // the HMAC of the session key before its seal
    DWORD ticket_length;
    BYTE ticket[0x400]; // as the AS's reply encodes it
};

// a user's byte in XoGatewayKeyExchange, 0 for one the ticket doesn't name
#define XO_GATEWAY_USER_FLAGS 0x1f // the low bits of its dwUserFlags
#define XO_GATEWAY_USER_NAMED 0x20 // the ticket names the user
#define XO_GATEWAY_USER_INDEX_SHIFT 6 // its index in the ticket's user_ids

// the Diffie-Hellman exchange that XNet runs with a ticket's security
// gateway. XNet gets it from CXo::service_key_exchange_for_xnet
struct XoGatewayKeyExchange {
    union {
        DWORD private_key[24]; // as XcModExp takes it
        BYTE private_key_bytes[96];
    };
    union {
        DWORD public_key[24];
        BYTE public_key_bytes[96];
    };
    BYTE session_key[16];
    // ticket index within this logon. XNet uses it to tell which services
    // belong to which ticket
    DWORD ticket_index;
    // the most bytes of the AP request that sends the ticket
    DWORD ap_request_size_max;
    // an XO_GATEWAY_USER_ byte for each logon user
    union {
        BYTE user_flags[XONLINE_MAX_LOGON_USERS];
        DWORD user_flags_word;
    };
};

// a TGS exchange for up to XO_SERVICES services, and the one ticket it gets
// for them. the service ticket cache finds a ticket by the fields from
// machine_id to service_ids. it keeps the times, and the fields from
// service_ip to the end
struct XoServiceTicket {
    ULONGLONG machine_id;
    ULONGLONG user_ids[XONLINE_MAX_LOGON_USERS];
    DWORD title_id;
    DWORD title_version;
    DWORD service_count;
    // the services' ids, laid out as XO_KERB_NORMAL_SERVICES says. an entry of
    // extended is 0 where it names no service
    union {
        DWORD services[XO_KERB_NORMAL_SERVICES];
        struct {
            BYTE compact[32];
            DWORD extra[XO_KERB_EXTRA_SERVICES];
        } extended;
    } service_ids;
    LARGE_INTEGER start_time;
    LARGE_INTEGER end_time;
    DWORD nonce_count;
    DWORD nonces[XO_KERB_NONCES];
    LARGE_INTEGER times[XO_KERB_NONCES]; // of each request's authenticator
    HRESULT result; // the TGS's result for the request as a whole
    XoGatewayKeyExchange exchange;
    DWORD service_ip;
    // the logon's limit on XNet's sends, split as XO_RATE_LIMIT_SECONDS says
    DWORD rate_limit;
    // the ports of the services in service_ids.extended: compact_ports for
    // those in compact, and extra_ports for those in extra
    WORD compact_ports[XO_KERB_NORMAL_SERVICES];
    WORD extra_ports[XO_KERB_EXTRA_SERVICES];
    // indexed like user_ids. the logon ORs user_flags into dwUserFlags
    HRESULT user_results[XONLINE_MAX_LOGON_USERS];
    DWORD user_flags[XONLINE_MAX_LOGON_USERS];
    // indexed like service_ids. a service of S_FALSE must be asked for again
    union {
        HRESULT all[XO_KERB_NORMAL_SERVICES + XO_KERB_EXTRA_SERVICES];
        struct {
            HRESULT results[XO_KERB_NORMAL_SERVICES];
            WORD ports[XO_KERB_NORMAL_SERVICES];
        } normal;
        struct {
            HRESULT compact[XO_KERB_NORMAL_SERVICES];
            HRESULT extra[XO_KERB_EXTRA_SERVICES];
            BYTE pad_240[8];
        } extended;
    } service_results;
    char client_name[0x40];
    char client_realm[0x18];
    char request_realm[0x18];
    BYTE session_key[16];
    BYTE signature[20];
    DWORD ticket_length;
    BYTE ticket[0x400];
};

#pragma pack(pop)

#define XO_ACCOUNT_TICKET_TAG 0x2014 // an XoAccountTicket's heap tag

// the encryption types that every request to the KDC offers
extern KrbIntList xo_kerb_encryption_types;
// the end of a ticket's life that every request asks for
extern LARGE_INTEGER xo_kerb_max_time;
// the version a TGS request names in its PA_SERVICE_REQUEST datum
extern const ULONGLONG xo_kerb_client_version;

#endif
