// Kerberos's ASN.1 module: the functions that encode and decode its messages,
// and the tables that list them by kind

#include <string.h>
#include <winbase.h>
#include <windef.h>
#include "xonline/asn1.h"
#include "xonline/kerberos_asn1.h"
#include "xonline/section.h"

// a context tag numbers a field within its sequence. an application tag
// marks a type, a message or a part of one, wherever it stands
#define CONTEXT_TAG(number) (0x80000000 | (number))
#define APPLICATION_TAG(number) (0x40000000 | (number))

// a ticket's key and details, as a KRB-CRED's encrypted part lists them
typedef struct KrbCredInfo {
    BYTE o[2];
    KrbTypedOctets key;
    char *prealm;
    KrbPrincipalName pname;
    XoAsn1BitString flags;
    XoAsn1GeneralizedTime authtime;
    XoAsn1GeneralizedTime starttime;
    XoAsn1GeneralizedTime endtime;
    XoAsn1GeneralizedTime renew_till;
    char *srealm;
    KrbPrincipalName sname;
    KrbTypedOctetsList *caddr;
} KrbCredInfo;

// the bits of sname and caddr are o[1]'s, and the rest are o[0]'s
#define KRB_CRED_INFO_PREALM_PRESENT 0x80
#define KRB_CRED_INFO_PNAME_PRESENT 0x40
#define KRB_CRED_INFO_FLAGS_PRESENT 0x20
#define KRB_CRED_INFO_AUTHTIME_PRESENT 0x10
#define KRB_CRED_INFO_STARTTIME_PRESENT 0x8
#define KRB_CRED_INFO_ENDTIME_PRESENT 0x4
#define KRB_CRED_INFO_RENEW_TILL_PRESENT 0x2
#define KRB_CRED_INFO_SREALM_PRESENT 0x1
#define KRB_CRED_INFO_SNAME_PRESENT 0x80
#define KRB_CRED_INFO_CADDR_PRESENT 0x40

typedef struct KrbCredInfoList {
    struct KrbCredInfoList *next;
    KrbCredInfo value;
} KrbCredInfoList;

typedef struct KrbEncKrbCredPart {
    BYTE o[1];
    KrbCredInfoList *ticket_info;
    long nonce;
    XoAsn1GeneralizedTime timestamp;
    long usec;
    KrbTypedOctets s_address;
    KrbTypedOctets r_address;
} KrbEncKrbCredPart;

#define KRB_ENC_KRB_CRED_PART_NONCE_PRESENT 0x80
#define KRB_ENC_KRB_CRED_PART_TIMESTAMP_PRESENT 0x40
#define KRB_ENC_KRB_CRED_PART_USEC_PRESENT 0x20
#define KRB_ENC_KRB_CRED_PART_S_ADDRESS_PRESENT 0x10
#define KRB_ENC_KRB_CRED_PART_R_ADDRESS_PRESENT 0x8

typedef struct KrbCred {
    long pvno;
    long msg_type;
    KrbTicketList *tickets;
    KrbEncryptedData enc_part;
} KrbCred;

static int krb_dec_error(ASN1decoding_t decoder, DWORD tag, KrbError *value);
static int krb_dec_encrypted_data(ASN1decoding_t decoder, DWORD tag,
                                  KrbEncryptedData *value);
static int krb_enc_pa_pac_request(ASN1encoding_t encoder, DWORD tag,
                                  KrbPaPacRequest *value);
static int krb_dec_ticket(ASN1decoding_t decoder, DWORD tag, KrbTicket *value);
static int krb_dec_ap_rep(ASN1decoding_t decoder, DWORD tag, KrbApRep *value);
static int krb_dec_enc_ap_rep_part(ASN1decoding_t decoder, DWORD tag,
                                   KrbEncApRepPart *value);
static int krb_dec_as_rep(ASN1decoding_t decoder, DWORD tag, KrbKdcRep *value);
static int krb_dec_tgs_rep(ASN1decoding_t decoder, DWORD tag, KrbKdcRep *value);
static int krb_dec_enc_as_rep_part(ASN1decoding_t decoder, DWORD tag,
                                   KrbEncKdcRepPart *value);
static int krb_dec_enc_tgs_rep_part(ASN1decoding_t decoder, DWORD tag,
                                    KrbEncKdcRepPart *value);
static int krb_enc_encrypted_data(ASN1encoding_t encoder, DWORD tag,
                                  KrbEncryptedData *value);
static int krb_enc_pa_enc_ts_enc(ASN1encoding_t encoder, DWORD tag,
                                 KrbPaEncTsEnc *value);
static int krb_enc_ticket(ASN1encoding_t encoder, DWORD tag, KrbTicket *value);
static int krb_enc_authenticator(ASN1encoding_t encoder, DWORD tag,
                                 KrbAuthenticator *value);
static int krb_enc_ap_req(ASN1encoding_t encoder, DWORD tag, KrbApReq *value);
static int krb_enc_ticket_list(ASN1encoding_t encoder, DWORD tag,
                               KrbTicketList **value);
static int krb_enc_enc_krb_cred_part(ASN1encoding_t encoder, DWORD tag,
                                     KrbEncKrbCredPart *value);
static int krb_enc_cred(ASN1encoding_t encoder, DWORD tag, KrbCred *value);
static int krb_enc_kdc_req_body_pdu(ASN1encoding_t encoder, DWORD tag,
                                    KrbKdcReqBody *value);
static int krb_enc_as_req(ASN1encoding_t encoder, DWORD tag, KrbKdcReq *value);
static int krb_enc_tgs_req(ASN1encoding_t encoder, DWORD tag, KrbKdcReq *value);

// the basic rules' encoders already write an octet string and a bit string
// as the distinguished rules require: in one part, with a bit string's
// unused bits cleared
static __inline int ASN1DEREncOctetString(ASN1encoding_t encoder, DWORD tag,
                                          DWORD length, const BYTE *value)
{
    return ASN1BEREncOctetString(encoder, tag, length, value);
}

static __inline int ASN1DEREncBitString(ASN1encoding_t encoder, DWORD tag,
                                        DWORD count, const BYTE *value)
{
    return ASN1BEREncBitString(encoder, tag, count, value);
}

const XoAsn1Function krb_asn1_encoders[KRB_PDUS] = {
#include "xonline/kerberos_asn1/krb_asn1_encoders.inc"
};

const XoAsn1Function krb_asn1_decoders[KRB_PDUS] = {
#include "xonline/kerberos_asn1/krb_asn1_decoders.inc"
};

const XoAsn1FreeFunction krb_asn1_free_functions[KRB_PDUS] = {
#include "xonline/kerberos_asn1/krb_asn1_free_functions.inc"
};

const DWORD krb_asn1_sizes[KRB_PDUS] = {
#include "xonline/kerberos_asn1/krb_asn1_sizes.inc"
};

#define KRB_ASN1_MODULE_NAME 0x3562726b // the bytes krb5

void krb_asn1_module_init(XoAsn1Module *module)
{
    ASN1_CreateModule(module, ASN1_THIS_VERSION, ASN1_BER_RULE_DER,
                      ASN1FLAGS_NOASSERT, KRB_PDUS, krb_asn1_encoders,
                      krb_asn1_decoders, krb_asn1_free_functions,
                      krb_asn1_sizes, KRB_ASN1_MODULE_NAME);
}

// a list whose default tag is a context tag codes its whole field, the
// field's tag and the sequence inside it. the record that holds the list
// opens no tag for the field
static int krb_enc_pac_sections(ASN1encoding_t encoder, DWORD tag,
                                KrbIntList **value)
{
    DWORD field_mark, list_mark;
    KrbIntList *item;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : CONTEXT_TAG(1),
                               &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, SEQUENCE_TAG, &list_mark)) {
        return 0;
    }
    for (item = *value; item; item = item->next) {
        if (!ASN1BEREncS32(encoder, INTEGER_TAG, item->value)) {
            return 0;
        }
    }
    if (!ASN1BEREncEndOfContents(encoder, list_mark)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    return 1;
}

static int krb_enc_etype_list(ASN1encoding_t encoder, DWORD tag,
                              KrbIntList **value)
{
    DWORD field_mark, list_mark;
    KrbIntList *item;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : CONTEXT_TAG(8),
                               &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, SEQUENCE_TAG, &list_mark)) {
        return 0;
    }
    for (item = *value; item; item = item->next) {
        if (!ASN1BEREncS32(encoder, INTEGER_TAG, item->value)) {
            return 0;
        }
    }
    if (!ASN1BEREncEndOfContents(encoder, list_mark)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    return 1;
}

static int krb_dec_typed_octets(ASN1decoding_t decoder, DWORD tag,
                                KrbTypedOctets *value)
{
    ASN1decoding_t sequence, field;
    BYTE *sequence_end, *field_end;

    if (!ASN1BERDecExplicitTag(decoder, tag ? tag : SEQUENCE_TAG, &sequence,
                               &sequence_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(0), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecS32Val(field, INTEGER_TAG, &value->type)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(1), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecOctetString(field, OCTET_STRING_TAG, &value->value)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(decoder, sequence, sequence_end)) {
        return 0;
    }
    return 1;
}

static int krb_dec_name_list(ASN1decoding_t decoder, DWORD tag,
                             KrbStringList **value)
{
    ASN1decoding_t field, list;
    BYTE *field_end, *list_end;
    KrbStringList **tail;
    DWORD next_tag;

    if (!ASN1BERDecExplicitTag(decoder, tag ? tag : CONTEXT_TAG(1), &field,
                               &field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(field, SEQUENCE_TAG, &list, &list_end)) {
        return 0;
    }
    tail = value;
    while (ASN1BERDecNotEndOfContents(list, list_end)) {
        if (!ASN1BERDecPeekTag(list, &next_tag)) {
            return 0;
        }
        *tail = ASN1DecAlloc(list, sizeof(**tail));
        if (!*tail) {
            return 0;
        }
        if (!ASN1BERDecZeroCharString(list, GENERAL_STRING_TAG,
                                      &(*tail)->value)) {
            return 0;
        }
        tail = &(*tail)->next;
    }
    *tail = 0;
    if (!ASN1BERDecEndOfContents(field, list, list_end)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(decoder, field, field_end)) {
        return 0;
    }
    return 1;
}

static int krb_dec_last_req(ASN1decoding_t decoder, DWORD tag,
                            KrbLastReq *value)
{
    ASN1decoding_t sequence, field;
    BYTE *sequence_end, *field_end;

    if (!ASN1BERDecExplicitTag(decoder, tag ? tag : SEQUENCE_TAG, &sequence,
                               &sequence_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(0), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecS32Val(field, INTEGER_TAG, &value->type)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(1), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecGeneralizedTime(field, GENERALIZED_TIME_TAG,
                                   &value->value)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(decoder, sequence, sequence_end)) {
        return 0;
    }
    return 1;
}

static int krb_dec_typed_octets_list(ASN1decoding_t decoder, DWORD tag,
                                     KrbTypedOctetsList **value)
{
    ASN1decoding_t list;
    BYTE *list_end;
    KrbTypedOctetsList **tail;
    DWORD next_tag;

    if (!ASN1BERDecExplicitTag(decoder, tag ? tag : SEQUENCE_TAG, &list,
                               &list_end)) {
        return 0;
    }
    tail = value;
    while (ASN1BERDecNotEndOfContents(list, list_end)) {
        if (!ASN1BERDecPeekTag(list, &next_tag)) {
            return 0;
        }
        *tail = ASN1DecAlloc(list, sizeof(**tail));
        if (!*tail) {
            return 0;
        }
        if (!krb_dec_typed_octets(list, 0, &(*tail)->value)) {
            return 0;
        }
        tail = &(*tail)->next;
    }
    *tail = 0;
    if (!ASN1BERDecEndOfContents(decoder, list, list_end)) {
        return 0;
    }
    return 1;
}

static int krb_dec_last_req_list(ASN1decoding_t decoder, DWORD tag,
                                 KrbLastReqList **value)
{
    ASN1decoding_t list;
    BYTE *list_end;
    KrbLastReqList **tail;
    DWORD next_tag;

    if (!ASN1BERDecExplicitTag(decoder, tag ? tag : SEQUENCE_TAG, &list,
                               &list_end)) {
        return 0;
    }
    tail = value;
    while (ASN1BERDecNotEndOfContents(list, list_end)) {
        if (!ASN1BERDecPeekTag(list, &next_tag)) {
            return 0;
        }
        *tail = ASN1DecAlloc(list, sizeof(**tail));
        if (!*tail) {
            return 0;
        }
        if (!krb_dec_last_req(list, 0, &(*tail)->value)) {
            return 0;
        }
        tail = &(*tail)->next;
    }
    *tail = 0;
    if (!ASN1BERDecEndOfContents(decoder, list, list_end)) {
        return 0;
    }
    return 1;
}

static int krb_dec_principal_name(ASN1decoding_t decoder, DWORD tag,
                                  KrbPrincipalName *value)
{
    ASN1decoding_t sequence, field;
    BYTE *sequence_end, *field_end;

    if (!ASN1BERDecExplicitTag(decoder, tag ? tag : SEQUENCE_TAG, &sequence,
                               &sequence_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(0), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecS32Val(field, INTEGER_TAG, &value->type)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!krb_dec_name_list(sequence, 0, &value->names)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(decoder, sequence, sequence_end)) {
        return 0;
    }
    return 1;
}

// Kerberos's specification numbers PA-DATA's fields from 1, not 0
static int krb_dec_pa_data(ASN1decoding_t decoder, DWORD tag, KrbPaData *value)
{
    ASN1decoding_t sequence, field;
    BYTE *sequence_end, *field_end;

    if (!ASN1BERDecExplicitTag(decoder, tag ? tag : SEQUENCE_TAG, &sequence,
                               &sequence_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(1), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecS32Val(field, INTEGER_TAG, &value->type)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(2), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecOctetString(field, OCTET_STRING_TAG, &value->value)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(decoder, sequence, sequence_end)) {
        return 0;
    }
    return 1;
}

static int krb_dec_error(ASN1decoding_t decoder, DWORD tag, KrbError *value)
{
    ASN1decoding_t message, sequence, field;
    BYTE *message_end, *sequence_end, *field_end;
    DWORD next_tag;

    if (!ASN1BERDecExplicitTag(decoder, tag ? tag : APPLICATION_TAG(30),
                               &message, &message_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(message, SEQUENCE_TAG, &sequence,
                               &sequence_end)) {
        return 0;
    }
    memset(value->o, 0, sizeof(value->o));
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(0), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecS32Val(field, INTEGER_TAG, &value->pvno)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(1), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecS32Val(field, INTEGER_TAG, &value->msg_type)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    // a peek that fails leaves next_tag 0, so the field is taken as absent
    ASN1BERDecPeekTag(sequence, &next_tag);
    if (next_tag == CONTEXT_TAG(2)) {
        value->o[0] |= KRB_ERROR_CTIME_PRESENT;
        if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(2), &field,
                                   &field_end)) {
            return 0;
        }
        if (!ASN1BERDecGeneralizedTime(field, GENERALIZED_TIME_TAG,
                                       &value->ctime)) {
            return 0;
        }
        if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
            return 0;
        }
    }
    ASN1BERDecPeekTag(sequence, &next_tag);
    if (next_tag == CONTEXT_TAG(3)) {
        value->o[0] |= KRB_ERROR_CUSEC_PRESENT;
        if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(3), &field,
                                   &field_end)) {
            return 0;
        }
        if (!ASN1BERDecS32Val(field, INTEGER_TAG, &value->cusec)) {
            return 0;
        }
        if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
            return 0;
        }
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(4), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecGeneralizedTime(field, GENERALIZED_TIME_TAG,
                                   &value->stime)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(5), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecS32Val(field, INTEGER_TAG, &value->susec)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(6), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecS32Val(field, INTEGER_TAG, &value->error_code)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    ASN1BERDecPeekTag(sequence, &next_tag);
    if (next_tag == CONTEXT_TAG(7)) {
        value->o[0] |= KRB_ERROR_CREALM_PRESENT;
        if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(7), &field,
                                   &field_end)) {
            return 0;
        }
        if (!ASN1BERDecZeroCharString(field, GENERAL_STRING_TAG,
                                      &value->crealm)) {
            return 0;
        }
        if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
            return 0;
        }
    }
    ASN1BERDecPeekTag(sequence, &next_tag);
    if (next_tag == CONTEXT_TAG(8)) {
        value->o[0] |= KRB_ERROR_CNAME_PRESENT;
        if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(8), &field,
                                   &field_end)) {
            return 0;
        }
        if (!krb_dec_principal_name(field, 0, &value->cname)) {
            return 0;
        }
        if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
            return 0;
        }
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(9), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecZeroCharString(field, GENERAL_STRING_TAG, &value->realm)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(10), &field, &field_end)) {
        return 0;
    }
    if (!krb_dec_principal_name(field, 0, &value->sname)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    ASN1BERDecPeekTag(sequence, &next_tag);
    if (next_tag == CONTEXT_TAG(11)) {
        value->o[0] |= KRB_ERROR_E_TEXT_PRESENT;
        if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(11), &field,
                                   &field_end)) {
            return 0;
        }
        if (!ASN1BERDecCharString(field, GENERAL_STRING_TAG, &value->e_text)) {
            return 0;
        }
        if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
            return 0;
        }
    }
    ASN1BERDecPeekTag(sequence, &next_tag);
    if (next_tag == CONTEXT_TAG(12)) {
        value->o[0] |= KRB_ERROR_E_DATA_PRESENT;
        if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(12), &field,
                                   &field_end)) {
            return 0;
        }
        if (!ASN1BERDecOctetString(field, OCTET_STRING_TAG, &value->e_data)) {
            return 0;
        }
        if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
            return 0;
        }
    }
    if (!ASN1BERDecEndOfContents(message, sequence, sequence_end)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(decoder, message, message_end)) {
        return 0;
    }
    return 1;
}

static int krb_dec_encrypted_data(ASN1decoding_t decoder, DWORD tag,
                                  KrbEncryptedData *value)
{
    ASN1decoding_t sequence, field;
    BYTE *sequence_end, *field_end;
    DWORD next_tag;

    if (!ASN1BERDecExplicitTag(decoder, tag ? tag : SEQUENCE_TAG, &sequence,
                               &sequence_end)) {
        return 0;
    }
    memset(value->o, 0, sizeof(value->o));
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(0), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecS32Val(field, INTEGER_TAG, &value->etype)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    ASN1BERDecPeekTag(sequence, &next_tag);
    if (next_tag == CONTEXT_TAG(1)) {
        value->o[0] |= KRB_ENCRYPTED_DATA_KVNO_PRESENT;
        if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(1), &field,
                                   &field_end)) {
            return 0;
        }
        if (!ASN1BERDecS32Val(field, INTEGER_TAG, &value->kvno)) {
            return 0;
        }
        if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
            return 0;
        }
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(2), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecOctetString(field, OCTET_STRING_TAG, &value->cipher)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(decoder, sequence, sequence_end)) {
        return 0;
    }
    return 1;
}

static int krb_enc_pa_pac_request(ASN1encoding_t encoder, DWORD tag,
                                  KrbPaPacRequest *value)
{
    DWORD sequence_mark, field_mark;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : SEQUENCE_TAG,
                               &sequence_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(0), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncBool(encoder, BOOLEAN_TAG, value->include_pac)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (value->o[0] & KRB_PA_PAC_REQUEST_SECTIONS_PRESENT) {
        if (!krb_enc_pac_sections(encoder, 0, &value->sections)) {
            return 0;
        }
    }
    if (!ASN1BEREncEndOfContents(encoder, sequence_mark)) {
        return 0;
    }
    return 1;
}

static int krb_dec_encrypted_pa_data(ASN1decoding_t decoder, DWORD tag,
                                     KrbPaDataList **value)
{
    ASN1decoding_t field, list;
    BYTE *field_end, *list_end;
    KrbPaDataList **tail;
    DWORD next_tag;

    if (!ASN1BERDecExplicitTag(decoder, tag ? tag : CONTEXT_TAG(12), &field,
                               &field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(field, SEQUENCE_TAG, &list, &list_end)) {
        return 0;
    }
    tail = value;
    while (ASN1BERDecNotEndOfContents(list, list_end)) {
        if (!ASN1BERDecPeekTag(list, &next_tag)) {
            return 0;
        }
        *tail = ASN1DecAlloc(list, sizeof(**tail));
        if (!*tail) {
            return 0;
        }
        if (!krb_dec_pa_data(list, 0, &(*tail)->value)) {
            return 0;
        }
        tail = &(*tail)->next;
    }
    *tail = 0;
    if (!ASN1BERDecEndOfContents(field, list, list_end)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(decoder, field, field_end)) {
        return 0;
    }
    return 1;
}

static int krb_dec_kdc_rep_padata(ASN1decoding_t decoder, DWORD tag,
                                  KrbPaDataList **value)
{
    ASN1decoding_t field, list;
    BYTE *field_end, *list_end;
    KrbPaDataList **tail;
    DWORD next_tag;

    if (!ASN1BERDecExplicitTag(decoder, tag ? tag : CONTEXT_TAG(2), &field,
                               &field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(field, SEQUENCE_TAG, &list, &list_end)) {
        return 0;
    }
    tail = value;
    while (ASN1BERDecNotEndOfContents(list, list_end)) {
        if (!ASN1BERDecPeekTag(list, &next_tag)) {
            return 0;
        }
        *tail = ASN1DecAlloc(list, sizeof(**tail));
        if (!*tail) {
            return 0;
        }
        if (!krb_dec_pa_data(list, 0, &(*tail)->value)) {
            return 0;
        }
        tail = &(*tail)->next;
    }
    *tail = 0;
    if (!ASN1BERDecEndOfContents(field, list, list_end)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(decoder, field, field_end)) {
        return 0;
    }
    return 1;
}

static int krb_dec_ticket(ASN1decoding_t decoder, DWORD tag, KrbTicket *value)
{
    ASN1decoding_t ticket, sequence, field;
    BYTE *ticket_end, *sequence_end, *field_end;
    DWORD next_tag;

    if (!ASN1BERDecExplicitTag(decoder, tag ? tag : APPLICATION_TAG(1), &ticket,
                               &ticket_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(ticket, SEQUENCE_TAG, &sequence,
                               &sequence_end)) {
        return 0;
    }
    memset(value->o, 0, sizeof(value->o));
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(0), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecS32Val(field, INTEGER_TAG, &value->vno)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(1), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecZeroCharString(field, GENERAL_STRING_TAG, &value->realm)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(2), &field, &field_end)) {
        return 0;
    }
    if (!krb_dec_principal_name(field, 0, &value->sname)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(3), &field, &field_end)) {
        return 0;
    }
    if (!krb_dec_encrypted_data(field, 0, &value->enc_part)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    ASN1BERDecPeekTag(sequence, &next_tag);
    if (next_tag == CONTEXT_TAG(4)) {
        value->o[0] |= KRB_TICKET_EXTENSIONS_PRESENT;
        if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(4), &field,
                                   &field_end)) {
            return 0;
        }
        if (!krb_dec_typed_octets_list(field, 0, &value->extensions)) {
            return 0;
        }
        if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
            return 0;
        }
    }
    if (!ASN1BERDecEndOfContents(ticket, sequence, sequence_end)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(decoder, ticket, ticket_end)) {
        return 0;
    }
    return 1;
}

static int krb_dec_kdc_rep(ASN1decoding_t decoder, DWORD tag, KrbKdcRep *value)
{
    ASN1decoding_t sequence, field;
    BYTE *sequence_end, *field_end;
    DWORD next_tag;

    if (!ASN1BERDecExplicitTag(decoder, tag ? tag : SEQUENCE_TAG, &sequence,
                               &sequence_end)) {
        return 0;
    }
    memset(value->o, 0, sizeof(value->o));
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(0), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecS32Val(field, INTEGER_TAG, &value->pvno)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(1), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecS32Val(field, INTEGER_TAG, &value->msg_type)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    ASN1BERDecPeekTag(sequence, &next_tag);
    if (next_tag == CONTEXT_TAG(2)) {
        value->o[0] |= KRB_KDC_REP_PADATA_PRESENT;
        if (!krb_dec_kdc_rep_padata(sequence, 0, &value->padata)) {
            return 0;
        }
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(3), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecZeroCharString(field, GENERAL_STRING_TAG, &value->crealm)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(4), &field, &field_end)) {
        return 0;
    }
    if (!krb_dec_principal_name(field, 0, &value->cname)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(5), &field, &field_end)) {
        return 0;
    }
    if (!krb_dec_ticket(field, 0, &value->ticket)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(6), &field, &field_end)) {
        return 0;
    }
    if (!krb_dec_encrypted_data(field, 0, &value->enc_part)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(decoder, sequence, sequence_end)) {
        return 0;
    }
    return 1;
}

static int krb_dec_enc_kdc_rep_part(ASN1decoding_t decoder, DWORD tag,
                                    KrbEncKdcRepPart *value)
{
    ASN1decoding_t sequence, field;
    BYTE *sequence_end, *field_end;
    DWORD next_tag;

    if (!ASN1BERDecExplicitTag(decoder, tag ? tag : SEQUENCE_TAG, &sequence,
                               &sequence_end)) {
        return 0;
    }
    memset(value->o, 0, sizeof(value->o));
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(0), &field, &field_end)) {
        return 0;
    }
    if (!krb_dec_typed_octets(field, 0, &value->key)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(1), &field, &field_end)) {
        return 0;
    }
    if (!krb_dec_last_req_list(field, 0, &value->last_req)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(2), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecS32Val(field, INTEGER_TAG, &value->nonce)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    ASN1BERDecPeekTag(sequence, &next_tag);
    if (next_tag == CONTEXT_TAG(3)) {
        value->o[0] |= KRB_ENC_KDC_REP_PART_KEY_EXPIRATION_PRESENT;
        if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(3), &field,
                                   &field_end)) {
            return 0;
        }
        if (!ASN1BERDecGeneralizedTime(field, GENERALIZED_TIME_TAG,
                                       &value->key_expiration)) {
            return 0;
        }
        if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
            return 0;
        }
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(4), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecBitString(field, BIT_STRING_TAG, &value->flags)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(5), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecGeneralizedTime(field, GENERALIZED_TIME_TAG,
                                   &value->authtime)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    ASN1BERDecPeekTag(sequence, &next_tag);
    if (next_tag == CONTEXT_TAG(6)) {
        value->o[0] |= KRB_ENC_KDC_REP_PART_STARTTIME_PRESENT;
        if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(6), &field,
                                   &field_end)) {
            return 0;
        }
        if (!ASN1BERDecGeneralizedTime(field, GENERALIZED_TIME_TAG,
                                       &value->starttime)) {
            return 0;
        }
        if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
            return 0;
        }
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(7), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecGeneralizedTime(field, GENERALIZED_TIME_TAG,
                                   &value->endtime)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    ASN1BERDecPeekTag(sequence, &next_tag);
    if (next_tag == CONTEXT_TAG(8)) {
        value->o[0] |= KRB_ENC_KDC_REP_PART_RENEW_TILL_PRESENT;
        if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(8), &field,
                                   &field_end)) {
            return 0;
        }
        if (!ASN1BERDecGeneralizedTime(field, GENERALIZED_TIME_TAG,
                                       &value->renew_till)) {
            return 0;
        }
        if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
            return 0;
        }
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(9), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecZeroCharString(field, GENERAL_STRING_TAG, &value->srealm)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(10), &field, &field_end)) {
        return 0;
    }
    if (!krb_dec_principal_name(field, 0, &value->sname)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    ASN1BERDecPeekTag(sequence, &next_tag);
    if (next_tag == CONTEXT_TAG(11)) {
        value->o[0] |= KRB_ENC_KDC_REP_PART_CADDR_PRESENT;
        if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(11), &field,
                                   &field_end)) {
            return 0;
        }
        if (!krb_dec_typed_octets_list(field, 0, &value->caddr)) {
            return 0;
        }
        if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
            return 0;
        }
    }
    ASN1BERDecPeekTag(sequence, &next_tag);
    if (next_tag == CONTEXT_TAG(12)) {
        value->o[0] |= KRB_ENC_KDC_REP_PART_ENCRYPTED_PA_DATA_PRESENT;
        if (!krb_dec_encrypted_pa_data(sequence, 0,
                                       &value->encrypted_pa_data)) {
            return 0;
        }
    }
    if (!ASN1BERDecEndOfContents(decoder, sequence, sequence_end)) {
        return 0;
    }
    return 1;
}

static int krb_dec_ap_rep(ASN1decoding_t decoder, DWORD tag, KrbApRep *value)
{
    ASN1decoding_t message, sequence, field;
    BYTE *message_end, *sequence_end, *field_end;

    if (!ASN1BERDecExplicitTag(decoder, tag ? tag : APPLICATION_TAG(15),
                               &message, &message_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(message, SEQUENCE_TAG, &sequence,
                               &sequence_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(0), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecS32Val(field, INTEGER_TAG, &value->pvno)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(1), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecS32Val(field, INTEGER_TAG, &value->msg_type)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(2), &field, &field_end)) {
        return 0;
    }
    if (!krb_dec_encrypted_data(field, 0, &value->enc_part)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(message, sequence, sequence_end)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(decoder, message, message_end)) {
        return 0;
    }
    return 1;
}

static int krb_dec_enc_ap_rep_part(ASN1decoding_t decoder, DWORD tag,
                                   KrbEncApRepPart *value)
{
    ASN1decoding_t part, sequence, field;
    BYTE *part_end, *sequence_end, *field_end;
    DWORD next_tag;

    if (!ASN1BERDecExplicitTag(decoder, tag ? tag : APPLICATION_TAG(27), &part,
                               &part_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(part, SEQUENCE_TAG, &sequence, &sequence_end)) {
        return 0;
    }
    memset(value->o, 0, sizeof(value->o));
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(0), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecGeneralizedTime(field, GENERALIZED_TIME_TAG,
                                   &value->ctime)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(1), &field, &field_end)) {
        return 0;
    }
    if (!ASN1BERDecS32Val(field, INTEGER_TAG, &value->cusec)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
        return 0;
    }
    ASN1BERDecPeekTag(sequence, &next_tag);
    if (next_tag == CONTEXT_TAG(2)) {
        value->o[0] |= KRB_ENC_AP_REP_PART_SUBKEY_PRESENT;
        if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(2), &field,
                                   &field_end)) {
            return 0;
        }
        if (!krb_dec_typed_octets(field, 0, &value->subkey)) {
            return 0;
        }
        if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
            return 0;
        }
    }
    ASN1BERDecPeekTag(sequence, &next_tag);
    if (next_tag == CONTEXT_TAG(3)) {
        value->o[0] |= KRB_ENC_AP_REP_PART_SEQ_NUMBER_PRESENT;
        if (!ASN1BERDecExplicitTag(sequence, CONTEXT_TAG(3), &field,
                                   &field_end)) {
            return 0;
        }
        if (!ASN1BERDecU32Val(field, INTEGER_TAG, &value->seq_number)) {
            return 0;
        }
        if (!ASN1BERDecEndOfContents(sequence, field, field_end)) {
            return 0;
        }
    }
    if (!ASN1BERDecEndOfContents(part, sequence, sequence_end)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(decoder, part, part_end)) {
        return 0;
    }
    return 1;
}

static int krb_dec_as_rep(ASN1decoding_t decoder, DWORD tag, KrbKdcRep *value)
{
    ASN1decoding_t message;
    BYTE *message_end;

    if (!ASN1BERDecExplicitTag(decoder, tag ? tag : APPLICATION_TAG(11),
                               &message, &message_end)) {
        return 0;
    }
    if (!krb_dec_kdc_rep(message, 0, value)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(decoder, message, message_end)) {
        return 0;
    }
    return 1;
}

static int krb_dec_tgs_rep(ASN1decoding_t decoder, DWORD tag, KrbKdcRep *value)
{
    ASN1decoding_t message;
    BYTE *message_end;

    if (!ASN1BERDecExplicitTag(decoder, tag ? tag : APPLICATION_TAG(13),
                               &message, &message_end)) {
        return 0;
    }
    if (!krb_dec_kdc_rep(message, 0, value)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(decoder, message, message_end)) {
        return 0;
    }
    return 1;
}

static int krb_dec_enc_as_rep_part(ASN1decoding_t decoder, DWORD tag,
                                   KrbEncKdcRepPart *value)
{
    ASN1decoding_t part;
    BYTE *part_end;

    if (!ASN1BERDecExplicitTag(decoder, tag ? tag : APPLICATION_TAG(25), &part,
                               &part_end)) {
        return 0;
    }
    if (!krb_dec_enc_kdc_rep_part(part, 0, value)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(decoder, part, part_end)) {
        return 0;
    }
    return 1;
}

static int krb_dec_enc_tgs_rep_part(ASN1decoding_t decoder, DWORD tag,
                                    KrbEncKdcRepPart *value)
{
    ASN1decoding_t part;
    BYTE *part_end;

    if (!ASN1BERDecExplicitTag(decoder, tag ? tag : APPLICATION_TAG(26), &part,
                               &part_end)) {
        return 0;
    }
    if (!krb_dec_enc_kdc_rep_part(part, 0, value)) {
        return 0;
    }
    if (!ASN1BERDecEndOfContents(decoder, part, part_end)) {
        return 0;
    }
    return 1;
}

static int krb_enc_name_list(ASN1encoding_t encoder, DWORD tag,
                             KrbStringList **value)
{
    DWORD field_mark, list_mark;
    KrbStringList *item;
    DWORD length;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : CONTEXT_TAG(1),
                               &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, SEQUENCE_TAG, &list_mark)) {
        return 0;
    }
    for (item = *value; item; item = item->next) {
        length = lstrlenA(item->value);
        if (!ASN1BEREncOctetString(encoder, GENERAL_STRING_TAG, length,
                                   item->value)) {
            return 0;
        }
    }
    if (!ASN1BEREncEndOfContents(encoder, list_mark)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    return 1;
}

static int krb_enc_typed_octets(ASN1encoding_t encoder, DWORD tag,
                                KrbTypedOctets *value)
{
    DWORD sequence_mark, field_mark;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : SEQUENCE_TAG,
                               &sequence_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(0), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncS32(encoder, INTEGER_TAG, value->type)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(1), &field_mark)) {
        return 0;
    }
    if (!ASN1DEREncOctetString(encoder, OCTET_STRING_TAG, value->value.length,
                               value->value.value)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, sequence_mark)) {
        return 0;
    }
    return 1;
}

static int krb_enc_principal_name(ASN1encoding_t encoder, DWORD tag,
                                  KrbPrincipalName *value)
{
    DWORD sequence_mark, field_mark;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : SEQUENCE_TAG,
                               &sequence_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(0), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncS32(encoder, INTEGER_TAG, value->type)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!krb_enc_name_list(encoder, 0, &value->names)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, sequence_mark)) {
        return 0;
    }
    return 1;
}

static int krb_enc_typed_octets_list(ASN1encoding_t encoder, DWORD tag,
                                     KrbTypedOctetsList **value)
{
    DWORD list_mark;
    KrbTypedOctetsList *item;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : SEQUENCE_TAG, &list_mark)) {
        return 0;
    }
    for (item = *value; item; item = item->next) {
        if (!krb_enc_typed_octets(encoder, 0, &item->value)) {
            return 0;
        }
    }
    if (!ASN1BEREncEndOfContents(encoder, list_mark)) {
        return 0;
    }
    return 1;
}

static int krb_enc_pa_data(ASN1encoding_t encoder, DWORD tag, KrbPaData *value)
{
    DWORD sequence_mark, field_mark;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : SEQUENCE_TAG,
                               &sequence_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(1), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncS32(encoder, INTEGER_TAG, value->type)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(2), &field_mark)) {
        return 0;
    }
    if (!ASN1DEREncOctetString(encoder, OCTET_STRING_TAG, value->value.length,
                               value->value.value)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, sequence_mark)) {
        return 0;
    }
    return 1;
}

static int krb_enc_encrypted_data(ASN1encoding_t encoder, DWORD tag,
                                  KrbEncryptedData *value)
{
    DWORD sequence_mark, field_mark;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : SEQUENCE_TAG,
                               &sequence_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(0), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncS32(encoder, INTEGER_TAG, value->etype)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (value->o[0] & KRB_ENCRYPTED_DATA_KVNO_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(1), &field_mark)) {
            return 0;
        }
        if (!ASN1BEREncS32(encoder, INTEGER_TAG, value->kvno)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(2), &field_mark)) {
        return 0;
    }
    if (!ASN1DEREncOctetString(encoder, OCTET_STRING_TAG, value->cipher.length,
                               value->cipher.value)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, sequence_mark)) {
        return 0;
    }
    return 1;
}

static int krb_enc_pa_enc_ts_enc(ASN1encoding_t encoder, DWORD tag,
                                 KrbPaEncTsEnc *value)
{
    DWORD sequence_mark, field_mark;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : SEQUENCE_TAG,
                               &sequence_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(0), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncGeneralizedTime(encoder, GENERALIZED_TIME_TAG,
                                   &value->patimestamp)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (value->o[0] & KRB_PA_ENC_TS_ENC_PAUSEC_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(1), &field_mark)) {
            return 0;
        }
        if (!ASN1BEREncS32(encoder, INTEGER_TAG, value->pausec)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (!ASN1BEREncEndOfContents(encoder, sequence_mark)) {
        return 0;
    }
    return 1;
}

static int krb_enc_kdc_req_padata(ASN1encoding_t encoder, DWORD tag,
                                  KrbPaDataList **value)
{
    DWORD field_mark, list_mark;
    KrbPaDataList *item;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : CONTEXT_TAG(3),
                               &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, SEQUENCE_TAG, &list_mark)) {
        return 0;
    }
    for (item = *value; item; item = item->next) {
        if (!krb_enc_pa_data(encoder, 0, &item->value)) {
            return 0;
        }
    }
    if (!ASN1BEREncEndOfContents(encoder, list_mark)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    return 1;
}

static int krb_enc_ticket(ASN1encoding_t encoder, DWORD tag, KrbTicket *value)
{
    DWORD ticket_mark, sequence_mark, field_mark;
    DWORD length;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : APPLICATION_TAG(1),
                               &ticket_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, SEQUENCE_TAG, &sequence_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(0), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncS32(encoder, INTEGER_TAG, value->vno)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    // @hack spelling: set length before writing the field's tag instead of
    // passing lstrlenA(value->realm) directly to ASN1BEREncOctetString
    length = lstrlenA(value->realm);
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(1), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncOctetString(encoder, GENERAL_STRING_TAG, length,
                               value->realm)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(2), &field_mark)) {
        return 0;
    }
    if (!krb_enc_principal_name(encoder, 0, &value->sname)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(3), &field_mark)) {
        return 0;
    }
    if (!krb_enc_encrypted_data(encoder, 0, &value->enc_part)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (value->o[0] & KRB_TICKET_EXTENSIONS_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(4), &field_mark)) {
            return 0;
        }
        if (!krb_enc_typed_octets_list(encoder, 0, &value->extensions)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (!ASN1BEREncEndOfContents(encoder, sequence_mark)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, ticket_mark)) {
        return 0;
    }
    return 1;
}

static int krb_enc_authenticator(ASN1encoding_t encoder, DWORD tag,
                                 KrbAuthenticator *value)
{
    DWORD authenticator_mark, sequence_mark, field_mark;
    DWORD length;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : APPLICATION_TAG(2),
                               &authenticator_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, SEQUENCE_TAG, &sequence_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(0), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncS32(encoder, INTEGER_TAG, value->vno)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    // @hack spelling: set length before writing the field's tag instead of
    // passing lstrlenA(value->crealm) directly to ASN1BEREncOctetString
    length = lstrlenA(value->crealm);
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(1), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncOctetString(encoder, GENERAL_STRING_TAG, length,
                               value->crealm)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(2), &field_mark)) {
        return 0;
    }
    if (!krb_enc_principal_name(encoder, 0, &value->cname)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (value->o[0] & KRB_AUTHENTICATOR_CKSUM_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(3), &field_mark)) {
            return 0;
        }
        if (!krb_enc_typed_octets(encoder, 0, &value->cksum)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(4), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncS32(encoder, INTEGER_TAG, value->cusec)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(5), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncGeneralizedTime(encoder, GENERALIZED_TIME_TAG,
                                   &value->ctime)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (value->o[0] & KRB_AUTHENTICATOR_SUBKEY_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(6), &field_mark)) {
            return 0;
        }
        if (!krb_enc_typed_octets(encoder, 0, &value->subkey)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (value->o[0] & KRB_AUTHENTICATOR_SEQ_NUMBER_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(7), &field_mark)) {
            return 0;
        }
        if (!ASN1BEREncU32(encoder, INTEGER_TAG, value->seq_number)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (value->o[0] & KRB_AUTHENTICATOR_AUTHORIZATION_DATA_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(8), &field_mark)) {
            return 0;
        }
        if (!krb_enc_typed_octets_list(encoder, 0,
                                       &value->authorization_data)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (!ASN1BEREncEndOfContents(encoder, sequence_mark)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, authenticator_mark)) {
        return 0;
    }
    return 1;
}

static int krb_enc_ap_req(ASN1encoding_t encoder, DWORD tag, KrbApReq *value)
{
    DWORD message_mark, sequence_mark, field_mark;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : APPLICATION_TAG(14),
                               &message_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, SEQUENCE_TAG, &sequence_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(0), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncS32(encoder, INTEGER_TAG, value->pvno)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(1), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncS32(encoder, INTEGER_TAG, value->msg_type)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(2), &field_mark)) {
        return 0;
    }
    if (!ASN1DEREncBitString(encoder, BIT_STRING_TAG, value->ap_options.length,
                             value->ap_options.value)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(3), &field_mark)) {
        return 0;
    }
    if (!krb_enc_ticket(encoder, 0, &value->ticket)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(4), &field_mark)) {
        return 0;
    }
    if (!krb_enc_encrypted_data(encoder, 0, &value->authenticator)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, sequence_mark)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, message_mark)) {
        return 0;
    }
    return 1;
}

static int krb_enc_cred_info(ASN1encoding_t encoder, DWORD tag,
                             KrbCredInfo *value)
{
    DWORD sequence_mark, field_mark;
    DWORD length;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : SEQUENCE_TAG,
                               &sequence_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(0), &field_mark)) {
        return 0;
    }
    if (!krb_enc_typed_octets(encoder, 0, &value->key)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (value->o[0] & KRB_CRED_INFO_PREALM_PRESENT) {
        // @hack spelling: set length before writing the field's tag instead of
        // passing lstrlenA(value->prealm) directly to ASN1BEREncOctetString
        length = lstrlenA(value->prealm);
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(1), &field_mark)) {
            return 0;
        }
        if (!ASN1BEREncOctetString(encoder, GENERAL_STRING_TAG, length,
                                   value->prealm)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (value->o[0] & KRB_CRED_INFO_PNAME_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(2), &field_mark)) {
            return 0;
        }
        if (!krb_enc_principal_name(encoder, 0, &value->pname)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (value->o[0] & KRB_CRED_INFO_FLAGS_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(3), &field_mark)) {
            return 0;
        }
        if (!ASN1DEREncBitString(encoder, BIT_STRING_TAG, value->flags.length,
                                 value->flags.value)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (value->o[0] & KRB_CRED_INFO_AUTHTIME_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(4), &field_mark)) {
            return 0;
        }
        if (!ASN1BEREncGeneralizedTime(encoder, GENERALIZED_TIME_TAG,
                                       &value->authtime)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (value->o[0] & KRB_CRED_INFO_STARTTIME_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(5), &field_mark)) {
            return 0;
        }
        if (!ASN1BEREncGeneralizedTime(encoder, GENERALIZED_TIME_TAG,
                                       &value->starttime)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (value->o[0] & KRB_CRED_INFO_ENDTIME_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(6), &field_mark)) {
            return 0;
        }
        if (!ASN1BEREncGeneralizedTime(encoder, GENERALIZED_TIME_TAG,
                                       &value->endtime)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (value->o[0] & KRB_CRED_INFO_RENEW_TILL_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(7), &field_mark)) {
            return 0;
        }
        if (!ASN1BEREncGeneralizedTime(encoder, GENERALIZED_TIME_TAG,
                                       &value->renew_till)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (value->o[0] & KRB_CRED_INFO_SREALM_PRESENT) {
        // @hack spelling: set length before writing the field's tag instead of
        // passing lstrlenA(value->srealm) directly to ASN1BEREncOctetString
        length = lstrlenA(value->srealm);
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(8), &field_mark)) {
            return 0;
        }
        if (!ASN1BEREncOctetString(encoder, GENERAL_STRING_TAG, length,
                                   value->srealm)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (value->o[1] & KRB_CRED_INFO_SNAME_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(9), &field_mark)) {
            return 0;
        }
        if (!krb_enc_principal_name(encoder, 0, &value->sname)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (value->o[1] & KRB_CRED_INFO_CADDR_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(10), &field_mark)) {
            return 0;
        }
        if (!krb_enc_typed_octets_list(encoder, 0, &value->caddr)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (!ASN1BEREncEndOfContents(encoder, sequence_mark)) {
        return 0;
    }
    return 1;
}

static int krb_enc_ticket_list(ASN1encoding_t encoder, DWORD tag,
                               KrbTicketList **value)
{
    DWORD list_mark;
    KrbTicketList *item;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : SEQUENCE_TAG, &list_mark)) {
        return 0;
    }
    for (item = *value; item; item = item->next) {
        if (!krb_enc_ticket(encoder, 0, &item->value)) {
            return 0;
        }
    }
    if (!ASN1BEREncEndOfContents(encoder, list_mark)) {
        return 0;
    }
    return 1;
}

static int krb_enc_cred_info_list(ASN1encoding_t encoder, DWORD tag,
                                  KrbCredInfoList **value)
{
    DWORD field_mark, list_mark;
    KrbCredInfoList *item;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : CONTEXT_TAG(0),
                               &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, SEQUENCE_TAG, &list_mark)) {
        return 0;
    }
    for (item = *value; item; item = item->next) {
        if (!krb_enc_cred_info(encoder, 0, &item->value)) {
            return 0;
        }
    }
    if (!ASN1BEREncEndOfContents(encoder, list_mark)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    return 1;
}

static int krb_enc_cred_tickets(ASN1encoding_t encoder, DWORD tag,
                                KrbTicketList **value)
{
    DWORD field_mark, list_mark;
    KrbTicketList *item;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : CONTEXT_TAG(2),
                               &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, SEQUENCE_TAG, &list_mark)) {
        return 0;
    }
    for (item = *value; item; item = item->next) {
        if (!krb_enc_ticket(encoder, 0, &item->value)) {
            return 0;
        }
    }
    if (!ASN1BEREncEndOfContents(encoder, list_mark)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    return 1;
}

static int krb_enc_additional_tickets(ASN1encoding_t encoder, DWORD tag,
                                      KrbTicketList **value)
{
    DWORD field_mark, list_mark;
    KrbTicketList *item;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : CONTEXT_TAG(11),
                               &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, SEQUENCE_TAG, &list_mark)) {
        return 0;
    }
    for (item = *value; item; item = item->next) {
        if (!krb_enc_ticket(encoder, 0, &item->value)) {
            return 0;
        }
    }
    if (!ASN1BEREncEndOfContents(encoder, list_mark)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    return 1;
}

static int krb_enc_enc_krb_cred_part(ASN1encoding_t encoder, DWORD tag,
                                     KrbEncKrbCredPart *value)
{
    DWORD part_mark, sequence_mark, field_mark;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : APPLICATION_TAG(29),
                               &part_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, SEQUENCE_TAG, &sequence_mark)) {
        return 0;
    }
    if (!krb_enc_cred_info_list(encoder, 0, &value->ticket_info)) {
        return 0;
    }
    if (value->o[0] & KRB_ENC_KRB_CRED_PART_NONCE_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(1), &field_mark)) {
            return 0;
        }
        if (!ASN1BEREncS32(encoder, INTEGER_TAG, value->nonce)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (value->o[0] & KRB_ENC_KRB_CRED_PART_TIMESTAMP_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(2), &field_mark)) {
            return 0;
        }
        if (!ASN1BEREncGeneralizedTime(encoder, GENERALIZED_TIME_TAG,
                                       &value->timestamp)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (value->o[0] & KRB_ENC_KRB_CRED_PART_USEC_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(3), &field_mark)) {
            return 0;
        }
        if (!ASN1BEREncS32(encoder, INTEGER_TAG, value->usec)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (value->o[0] & KRB_ENC_KRB_CRED_PART_S_ADDRESS_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(4), &field_mark)) {
            return 0;
        }
        if (!krb_enc_typed_octets(encoder, 0, &value->s_address)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (value->o[0] & KRB_ENC_KRB_CRED_PART_R_ADDRESS_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(5), &field_mark)) {
            return 0;
        }
        if (!krb_enc_typed_octets(encoder, 0, &value->r_address)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (!ASN1BEREncEndOfContents(encoder, sequence_mark)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, part_mark)) {
        return 0;
    }
    return 1;
}

static int krb_enc_kdc_req_body(ASN1encoding_t encoder, DWORD tag,
                                KrbKdcReqBody *value)
{
    DWORD sequence_mark, field_mark;
    DWORD length;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : SEQUENCE_TAG,
                               &sequence_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(0), &field_mark)) {
        return 0;
    }
    if (!ASN1DEREncBitString(encoder, BIT_STRING_TAG, value->kdc_options.length,
                             value->kdc_options.value)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (value->o[0] & KRB_KDC_REQ_BODY_CNAME_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(1), &field_mark)) {
            return 0;
        }
        if (!krb_enc_principal_name(encoder, 0, &value->cname)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    // @hack spelling: set length before writing the field's tag instead of
    // passing lstrlenA(value->realm) directly to ASN1BEREncOctetString
    length = lstrlenA(value->realm);
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(2), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncOctetString(encoder, GENERAL_STRING_TAG, length,
                               value->realm)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (value->o[0] & KRB_KDC_REQ_BODY_SNAME_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(3), &field_mark)) {
            return 0;
        }
        if (!krb_enc_principal_name(encoder, 0, &value->sname)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (value->o[0] & KRB_KDC_REQ_BODY_FROM_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(4), &field_mark)) {
            return 0;
        }
        if (!ASN1BEREncGeneralizedTime(encoder, GENERALIZED_TIME_TAG,
                                       &value->from)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(5), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncGeneralizedTime(encoder, GENERALIZED_TIME_TAG,
                                   &value->till)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (value->o[0] & KRB_KDC_REQ_BODY_RTIME_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(6), &field_mark)) {
            return 0;
        }
        if (!ASN1BEREncGeneralizedTime(encoder, GENERALIZED_TIME_TAG,
                                       &value->rtime)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(7), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncS32(encoder, INTEGER_TAG, value->nonce)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!krb_enc_etype_list(encoder, 0, &value->etype)) {
        return 0;
    }
    if (value->o[0] & KRB_KDC_REQ_BODY_ADDRESSES_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(9), &field_mark)) {
            return 0;
        }
        if (!krb_enc_typed_octets_list(encoder, 0, &value->addresses)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (value->o[0] & KRB_KDC_REQ_BODY_ENC_AUTHORIZATION_DATA_PRESENT) {
        if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(10), &field_mark)) {
            return 0;
        }
        if (!krb_enc_encrypted_data(encoder, 0,
                                    &value->enc_authorization_data)) {
            return 0;
        }
        if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
            return 0;
        }
    }
    if (value->o[0] & KRB_KDC_REQ_BODY_ADDITIONAL_TICKETS_PRESENT) {
        if (!krb_enc_additional_tickets(encoder, 0,
                                        &value->additional_tickets)) {
            return 0;
        }
    }
    if (!ASN1BEREncEndOfContents(encoder, sequence_mark)) {
        return 0;
    }
    return 1;
}

static int krb_enc_cred(ASN1encoding_t encoder, DWORD tag, KrbCred *value)
{
    DWORD message_mark, sequence_mark, field_mark;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : APPLICATION_TAG(22),
                               &message_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, SEQUENCE_TAG, &sequence_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(0), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncS32(encoder, INTEGER_TAG, value->pvno)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(1), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncS32(encoder, INTEGER_TAG, value->msg_type)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!krb_enc_cred_tickets(encoder, 0, &value->tickets)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(3), &field_mark)) {
        return 0;
    }
    if (!krb_enc_encrypted_data(encoder, 0, &value->enc_part)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, sequence_mark)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, message_mark)) {
        return 0;
    }
    return 1;
}

// Kerberos's specification numbers KDC-REQ's fields from 1, not 0
static int krb_enc_kdc_req(ASN1encoding_t encoder, DWORD tag, KrbKdcReq *value)
{
    DWORD sequence_mark, field_mark;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : SEQUENCE_TAG,
                               &sequence_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(1), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncS32(encoder, INTEGER_TAG, value->pvno)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(2), &field_mark)) {
        return 0;
    }
    if (!ASN1BEREncS32(encoder, INTEGER_TAG, value->msg_type)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (value->o[0] & KRB_KDC_REQ_PADATA_PRESENT) {
        if (!krb_enc_kdc_req_padata(encoder, 0, &value->padata)) {
            return 0;
        }
    }
    if (!ASN1BEREncExplicitTag(encoder, CONTEXT_TAG(4), &field_mark)) {
        return 0;
    }
    if (!krb_enc_kdc_req_body(encoder, 0, &value->req_body)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, field_mark)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, sequence_mark)) {
        return 0;
    }
    return 1;
}

// a request's body as a kind of its own, KRB_PDU_KDC_REQ_BODY, which the
// library encodes alone to checksum it
static int krb_enc_kdc_req_body_pdu(ASN1encoding_t encoder, DWORD tag,
                                    KrbKdcReqBody *value)
{
    if (!krb_enc_kdc_req_body(encoder, tag, value)) {
        return 0;
    }
    return 1;
}

static int krb_enc_as_req(ASN1encoding_t encoder, DWORD tag, KrbKdcReq *value)
{
    DWORD message_mark;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : APPLICATION_TAG(10),
                               &message_mark)) {
        return 0;
    }
    if (!krb_enc_kdc_req(encoder, 0, value)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, message_mark)) {
        return 0;
    }
    return 1;
}

static int krb_enc_tgs_req(ASN1encoding_t encoder, DWORD tag, KrbKdcReq *value)
{
    DWORD message_mark;

    if (!ASN1BEREncExplicitTag(encoder, tag ? tag : APPLICATION_TAG(12),
                               &message_mark)) {
        return 0;
    }
    if (!krb_enc_kdc_req(encoder, 0, value)) {
        return 0;
    }
    if (!ASN1BEREncEndOfContents(encoder, message_mark)) {
        return 0;
    }
    return 1;
}
