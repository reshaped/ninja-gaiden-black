// the library's ASN.1 module encodes and decodes these Kerberos messages and
// their parts. each record with optional fields uses the _PRESENT bits in o[0]
// to mark which fields it holds. the bit definitions follow the record. an
// empty list is null
#ifndef XONLINE_KERBEROS_ASN1_H
#define XONLINE_KERBEROS_ASN1_H

#include "xonline/asn1.h"

// the kinds of value the library codes, as indices in the module's tables
#define KRB_PDU_ERROR 5
#define KRB_PDU_ENCRYPTED_DATA 6
#define KRB_PDU_PA_ENC_TS_ENC 9
#define KRB_PDU_PA_PAC_REQUEST 0x1c
#define KRB_PDU_TICKET 0x1d
#define KRB_PDU_AUTHENTICATOR 0x1f
#define KRB_PDU_AP_REQ 0x20
#define KRB_PDU_AP_REP 0x21
#define KRB_PDU_ENC_AP_REP_PART 0x22
#define KRB_PDU_TICKETS 0x29
#define KRB_PDU_KDC_REQ_BODY 0x2a
#define KRB_PDU_AS_REP 0x2b
#define KRB_PDU_TGS_REP 0x2c
#define KRB_PDU_ENC_AS_REP_PART 0x2d
#define KRB_PDU_ENC_TGS_REP_PART 0x2e
#define KRB_PDU_AS_REQ 0x30
#define KRB_PDU_TGS_REQ 0x31
#define KRB_PDUS 51 // the module's count of kinds

typedef struct KrbIntList {
    struct KrbIntList *next;
    long value;
} KrbIntList;

typedef struct KrbStringList {
    struct KrbStringList *next;
    char *value;
} KrbStringList;

typedef struct KrbPrincipalName {
    long type;
    KrbStringList *names;
} KrbPrincipalName;

// a key, a checksum, an address or an item of authorization data
typedef struct KrbTypedOctets {
    long type;
    XoAsn1OctetString value;
} KrbTypedOctets;

typedef struct KrbTypedOctetsList {
    struct KrbTypedOctetsList *next;
    KrbTypedOctets value;
} KrbTypedOctetsList;

typedef struct KrbLastReq {
    long type;
    XoAsn1GeneralizedTime value;
} KrbLastReq;

typedef struct KrbLastReqList {
    struct KrbLastReqList *next;
    KrbLastReq value;
} KrbLastReqList;

typedef struct KrbPaData {
    long type;
    XoAsn1OctetString value;
} KrbPaData;

typedef struct KrbPaDataList {
    struct KrbPaDataList *next;
    KrbPaData value;
} KrbPaDataList;

typedef struct KrbEncryptedData {
    BYTE o[1];
    long etype;
    long kvno;
    XoAsn1OctetString cipher;
} KrbEncryptedData;

#define KRB_ENCRYPTED_DATA_KVNO_PRESENT 0x80

typedef struct KrbPaPacRequest {
    union {
        WORD bit_mask; // o as a word, which kerberos.cpp stores whole
        BYTE o[1];
    };
    BYTE include_pac;
    KrbIntList *sections;
} KrbPaPacRequest;

#define KRB_PA_PAC_REQUEST_SECTIONS_PRESENT 0x80

typedef struct KrbTicket {
    BYTE o[1];
    long vno;
    char *realm;
    KrbPrincipalName sname;
    KrbEncryptedData enc_part;
    KrbTypedOctetsList *extensions;
} KrbTicket;

#define KRB_TICKET_EXTENSIONS_PRESENT 0x80

typedef struct KrbTicketList {
    struct KrbTicketList *next;
    KrbTicket value;
} KrbTicketList;

typedef struct KrbError {
    BYTE o[1];
    long pvno;
    long msg_type;
    XoAsn1GeneralizedTime ctime;
    long cusec;
    XoAsn1GeneralizedTime stime;
    long susec;
    long error_code;
    char *crealm;
    KrbPrincipalName cname;
    char *realm;
    KrbPrincipalName sname;
    XoAsn1CharString e_text;
    XoAsn1OctetString e_data;
} KrbError;

#define KRB_ERROR_CTIME_PRESENT 0x80
#define KRB_ERROR_CUSEC_PRESENT 0x40
#define KRB_ERROR_CREALM_PRESENT 0x20
#define KRB_ERROR_CNAME_PRESENT 0x10
#define KRB_ERROR_E_TEXT_PRESENT 0x8
#define KRB_ERROR_E_DATA_PRESENT 0x4

// an AS-REP or a TGS-REP
typedef struct KrbKdcRep {
    BYTE o[1];
    long pvno;
    long msg_type;
    KrbPaDataList *padata;
    char *crealm;
    KrbPrincipalName cname;
    KrbTicket ticket;
    KrbEncryptedData enc_part;
} KrbKdcRep;

#define KRB_KDC_REP_PADATA_PRESENT 0x80

// an EncASRepPart or an EncTGSRepPart
typedef struct KrbEncKdcRepPart {
    BYTE o[1];
    KrbTypedOctets key;
    KrbLastReqList *last_req;
    long nonce;
    XoAsn1GeneralizedTime key_expiration;
    XoAsn1BitString flags;
    XoAsn1GeneralizedTime authtime;
    XoAsn1GeneralizedTime starttime;
    XoAsn1GeneralizedTime endtime;
    XoAsn1GeneralizedTime renew_till;
    char *srealm;
    KrbPrincipalName sname;
    KrbTypedOctetsList *caddr;
    KrbPaDataList *encrypted_pa_data;
} KrbEncKdcRepPart;

#define KRB_ENC_KDC_REP_PART_KEY_EXPIRATION_PRESENT 0x80
#define KRB_ENC_KDC_REP_PART_STARTTIME_PRESENT 0x40
#define KRB_ENC_KDC_REP_PART_RENEW_TILL_PRESENT 0x20
#define KRB_ENC_KDC_REP_PART_CADDR_PRESENT 0x10
#define KRB_ENC_KDC_REP_PART_ENCRYPTED_PA_DATA_PRESENT 0x8

typedef struct KrbApRep {
    long pvno;
    long msg_type;
    KrbEncryptedData enc_part;
} KrbApRep;

typedef struct KrbEncApRepPart {
    BYTE o[1];
    XoAsn1GeneralizedTime ctime;
    long cusec;
    KrbTypedOctets subkey;
    DWORD seq_number;
} KrbEncApRepPart;

#define KRB_ENC_AP_REP_PART_SUBKEY_PRESENT 0x80
#define KRB_ENC_AP_REP_PART_SEQ_NUMBER_PRESENT 0x40

typedef struct KrbPaEncTsEnc {
    union {
        WORD bit_mask; // o as a word, which kerberos.cpp stores whole
        BYTE o[1];
    };
    XoAsn1GeneralizedTime patimestamp;
    long pausec;
} KrbPaEncTsEnc;

#define KRB_PA_ENC_TS_ENC_PAUSEC_PRESENT 0x80

typedef struct KrbAuthenticator {
    BYTE o[1];
    long vno;
    char *crealm;
    KrbPrincipalName cname;
    KrbTypedOctets cksum;
    long cusec;
    XoAsn1GeneralizedTime ctime;
    KrbTypedOctets subkey;
    DWORD seq_number;
    KrbTypedOctetsList *authorization_data;
} KrbAuthenticator;

#define KRB_AUTHENTICATOR_CKSUM_PRESENT 0x80
#define KRB_AUTHENTICATOR_SUBKEY_PRESENT 0x40
#define KRB_AUTHENTICATOR_SEQ_NUMBER_PRESENT 0x20
#define KRB_AUTHENTICATOR_AUTHORIZATION_DATA_PRESENT 0x10

typedef struct KrbApReq {
    long pvno;
    long msg_type;
    XoAsn1BitString ap_options;
    KrbTicket ticket;
    KrbEncryptedData authenticator;
} KrbApReq;

typedef struct KrbKdcReqBody {
    BYTE o[1];
    XoAsn1BitString kdc_options;
    KrbPrincipalName cname;
    char *realm;
    KrbPrincipalName sname;
    XoAsn1GeneralizedTime from;
    XoAsn1GeneralizedTime till;
    XoAsn1GeneralizedTime rtime;
    long nonce;
    KrbIntList *etype;
    KrbTypedOctetsList *addresses;
    KrbEncryptedData enc_authorization_data;
    KrbTicketList *additional_tickets;
} KrbKdcReqBody;

#define KRB_KDC_REQ_BODY_CNAME_PRESENT 0x80
#define KRB_KDC_REQ_BODY_SNAME_PRESENT 0x40
#define KRB_KDC_REQ_BODY_FROM_PRESENT 0x20
#define KRB_KDC_REQ_BODY_RTIME_PRESENT 0x10
#define KRB_KDC_REQ_BODY_ADDRESSES_PRESENT 0x8
#define KRB_KDC_REQ_BODY_ENC_AUTHORIZATION_DATA_PRESENT 0x4
#define KRB_KDC_REQ_BODY_ADDITIONAL_TICKETS_PRESENT 0x2

// an AS-REQ or a TGS-REQ
typedef struct KrbKdcReq {
    BYTE o[4];
    long pvno;
    long msg_type;
    KrbPaDataList *padata;
    KrbKdcReqBody req_body;
} KrbKdcReq;

#define KRB_KDC_REQ_PADATA_PRESENT 0x80

#ifdef __cplusplus
extern "C" {
#endif

// fill module with the functions that encode and decode each kind. they
// encode by the distinguished rules, DER, and decode by the basic ones, BER
void krb_asn1_module_init(XoAsn1Module *module);

#ifdef __cplusplus
}
#endif

#endif
