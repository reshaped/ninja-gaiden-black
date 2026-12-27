// the AS, TGS and AP requests and replies for Kerberos logon, the Xbox-specific
// pre-authentication data they carry, and RC4-HMAC

#include <ctype.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include <xonline.h>
#include "xboxkrnl/crypto.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/types.h"
#include "xnet/config.h"
#include "xnet/md5.h"
#include "xnet/xnet.h"
#include "xonline/asn1.h"
#include "xonline/client.h"
#include "xonline/http.h"
#include "xonline/kerberos.h"
#include "xonline/kerberos_asn1.h"
#include "xonline/section.h"
#include "xonline/kerberos/text.inc"

// the protocol's version, which every message and authenticator gives
#define KERBEROS_VERSION 5

// the messages' types
#define KRB_AS_REQ 10
#define KRB_TGS_REQ 12
#define KRB_AP_REQ 14
#define KRB_AP_REP 15

// the types of a principal's name
#define KRB_NT_SRV_INST 2
#define KRB_NT_ENTERPRISE_PRINCIPAL 10

#define MD5_DIGEST_SIZE 16
#define KERB_ETYPE_RC4_HMAC_NT 23 // the type of every key and cipher here
#define KERB_KEY_SIZE MD5_DIGEST_SIZE // an RC4-HMAC key is such a digest
#define KERB_CHECKSUM_MD5 7
// the type of the checksum in an AP request made for XNet, which carries
// XNet's own bytes, and of the subkey the reply gives back
#define XNET_AP_TYPE (-131)

// the types of pre-authentication data
#define PA_TGS_REQ 1
#define PA_ENC_TIMESTAMP 2
#define PA_CHAINED_TICKET 0x82
#define PA_PAC_REQUEST_EX 0x83
#define PA_SERVICE_REQUEST 0xc9
#define PA_SERVICE_REPLY 0xca
#define PA_MACHINE_ACCOUNT 0xcb
#define PA_GAMERTAG 0xcc
#define PA_SERVER_DATA 0xcd
#define PA_CLIENT_VERSION 0xce

// the key usages RC4-HMAC enciphers and signs with
#define KEY_USAGE_PA_ENC_TIMESTAMP 1
#define KEY_USAGE_AS_REP_PART 3
#define KEY_USAGE_TGS_REQ_AUTHENTICATOR 7
#define KEY_USAGE_TGS_REP_PART 8
#define KEY_USAGE_AP_REQ_AUTHENTICATOR 11
#define KEY_USAGE_AP_REP_PART 12
#define KEY_USAGE_CHAINED_KEY 0x400
#define KEY_USAGE_NONCE_KEY 0x402
#define KEY_USAGE_SERVICE_REQUEST 0x4b1
#define KEY_USAGE_SERVICE_REPLY 0x4b2
#define KEY_USAGE_MACHINE_ACCOUNT 0x4b3

// the options of a KDC request and of an AP request, each a bit of a word
// whose top bit is option 0. xo_kerb_flags_to_bits turns the word into the
// bit string a request carries
#define KDC_OPT_CANONICALIZE 0x00010000
#define AP_OPTS_MUTUAL_REQUIRED 0x20000000
#define OPTIONS_BITS 32

// a Kerberos error's status has its code in the low 16 bits, under these
#define KDC_ERROR_STATUS 0xafff0000

// the bytes of the arena a message is coded in
#define ARENA_SIZE 2000
#define TGS_ARENA_SIZE 3000 // a TGS exchange's

#define FILE_TIME_MICROSECOND 10 // in a FILETIME's units of 100 ns

#define ARENA_FRAMES 8 // the most that may be open at once

// where heap.next stood as each open frame began, the latest last
struct XoKerbMarks {
    DWORD count;
    BYTE *entries[ARENA_FRAMES];
};

// a block of the caller's stack that messages are coded in. the ASN.1 coders
// allocate from heap too. closing a frame takes back what was allocated in it.
// scratch holds an encoding that fits it while the encoding's frame closes
struct XoKerbArena {
    XoAsn1Heap heap;
    BYTE *scratch;
    DWORD scratch_size;
    XoKerbMarks marks;
    CXo *xo;
};

// zero size bytes at space and use them for the arena. scratch may be null
// @hack spelling: arena->scratch_size is set to 0 and set again if scratch is
// not null, though one store of scratch != 0 ? scratch_size : 0 is enough
// @hack spelling: the memset of arena->heap.base sits among the stores, though
// memset(space, 0, size) before them is enough
__forceinline void xo_kerb_arena_init(XoKerbArena *arena, BYTE *space,
                                      DWORD size, BYTE *scratch,
                                      DWORD scratch_size, CXo *xo)
{
    arena->heap.base = space;
    arena->heap.end = space + size;
    arena->scratch_size = 0;
    arena->heap.next = space;
    arena->marks.count = 0;
    memset(arena->heap.base, 0, size);
    arena->scratch = scratch;
    if (scratch != 0) {
        arena->scratch_size = scratch_size;
    }
    arena->xo = xo;
}

// allocate size bytes rounded up to a multiple of 4. if the block doesn't fit,
// return null and leave the arena unchanged
// @hack spelling: next is advanced before the test and restored on failure,
// though testing before the store is enough
__forceinline void *xo_kerb_alloc(XoKerbArena *arena, DWORD size)
{
    BYTE *block = arena->heap.next;
    arena->heap.next = block + ((size + 3) & ~3);
    if (arena->heap.next > arena->heap.end) {
        arena->heap.next = block;
        block = 0;
    }
    return block;
}

inline void xo_kerb_marks_push(XoKerbMarks *marks, BYTE *mark)
{
    marks->entries[marks->count++] = mark;
}

inline BYTE *xo_kerb_marks_pop(XoKerbMarks *marks)
{
    return marks->entries[--marks->count];
}

// open a frame at heap.next
inline void xo_kerb_mark(XoKerbArena *arena)
{
    xo_kerb_marks_push(&arena->marks, arena->heap.next);
}

// close the latest frame: rewind heap.next to where the frame began, and
// clear the memory allocated from this frame
__forceinline void xo_kerb_release(XoKerbArena *arena)
{
    BYTE *mark = xo_kerb_marks_pop(&arena->marks);
    DWORD size = arena->heap.next - mark;
    arena->heap.next = mark;
    memset(mark, 0, size);
}

// @hack spelling: xo_kerb_release is written again here with heap.next read
// before the pop, though calling xo_kerb_release is enough
static inline void xo_kerb_release_end_first(XoKerbArena *arena)
{
    BYTE *end = arena->heap.next;
    arena->heap.next = xo_kerb_marks_pop(&arena->marks);
    memset(arena->heap.next, 0, end - arena->heap.next);
}

// copy length bytes of *value to temporary, or to the arena's scratch where
// temporary is null, and return the copy
static __forceinline BYTE *xo_kerb_save_bytes(XoKerbArena *arena, BYTE **value,
                                              DWORD length, BYTE *temporary)
{
    if (temporary == 0) {
        temporary = arena->scratch;
    }
    memcpy(temporary, *value, length);
    return temporary;
}

// a frame of the arena that may keep one encoding. keep takes a copy of it
// held outside the arena. release closes the frame, copies the encoding back
// into the arena, and points *destination at it. discard only closes the
// frame
class XoKerbFrame
{
    XoKerbArena *arena;
    BYTE *saved;
    BYTE **destination;
    DWORD length;

  public:
    void begin(XoKerbArena *frame_arena)
    {
        arena = frame_arena;
        saved = 0;
        xo_kerb_mark(arena);
    }

    void keep(BYTE **destination, DWORD length, BYTE *copy)
    {
        this->length = length;
        this->destination = destination;
        saved = copy;
    }

    __forceinline void discard()
    {
        xo_kerb_release_end_first(arena);
    }

    __forceinline void release()
    {
        xo_kerb_release(arena);
        if (saved != 0) {
            *destination = (BYTE *)xo_kerb_alloc(arena, length);
            memcpy(*destination, saved, length);
        }
    }
};

// what RC4-HMAC puts before the data it enciphers: the HMAC-MD5 checksum
// of the confounder and the data, then the random confounder, which is
// enciphered with the data
struct XoKerbRc4Header {
    BYTE checksum[MD5_DIGEST_SIZE];
    BYTE confounder[8];
};

// what a PA_GAMERTAG datum holds. the HMACs are under the account's key
struct XoKerbPaGamertag {
    LARGE_INTEGER time; // when it was made, as xo_kerb_unique_time gives it
    // the HMAC-SHA-1 of the gamertag in capitals
    BYTE gamertag_digest[XC_SERVICE_DIGEST_SIZE];
    // the SHA-1 of the first PROOF_DIGEST_BYTES bytes of the HMAC-SHA-1 of
    // the capitals twice over, followed by time
    BYTE proof[XC_SERVICE_DIGEST_SIZE];
};

// what a PA_CLIENT_VERSION datum holds: digest, and text up to its zero
struct XoKerbPaClientVersion {
    // the HMAC-SHA-1 of text and its zero, under the nonce's key
    BYTE digest[XC_SERVICE_DIGEST_SIZE];
    // the library's version, the title's id and the title's version, as text
    char text[0x80];
};

#define SERVICE_REQUEST_VERSION 1

// what a TGS request asks of services, enciphered in its PA_SERVICE_REQUEST
#pragma pack(push, 4)
struct XoKerbServiceRequest {
    WORD version; // SERVICE_REQUEST_VERSION
    WORD size; // the record's own size
    ULONGLONG client_version;
    DWORD title;
    DWORD title_version;
    DWORD region;
    ULONGLONG users[XONLINE_MAX_LOGON_USERS];
    DWORD service_count;
    // the ids, as an XoServiceTicket's service_ids holds them
    BYTE services[XO_KERB_NORMAL_SERVICES * sizeof(DWORD)];
};
#pragma pack(pop)

// the TGS's result and port for a service the request names by a DWORD id
struct XoKerbServiceResult {
    DWORD id;
    HRESULT result;
    WORD port;
    WORD pad_a;
};

// the TGS's result and port for a service the request names by a byte id
struct XoKerbCompactResult {
    BYTE id;
    BYTE pad_1;
    WORD port;
    HRESULT result;
};

// what a TGS reply's PA_SERVICE_REPLY datum gives once deciphered. its
// services are in normal where the request named XO_KERB_NORMAL_SERVICES
// or fewer, and else in extended
struct XoKerbServiceReply {
    HRESULT result;
    HRESULT user_results[XONLINE_MAX_LOGON_USERS];
    DWORD user_flags[XONLINE_MAX_LOGON_USERS];
    DWORD rate_limit; // as an XoServiceTicket's rate_limit
    BYTE unk_28[0x20];
    DWORD service_ip;
    DWORD unk_4c;
    union {
        XoKerbServiceResult normal[XO_KERB_NORMAL_SERVICES];
        struct {
            XoKerbCompactResult compact[XO_KERB_NORMAL_SERVICES];
            XoKerbServiceResult extra[XO_KERB_EXTRA_SERVICES];
        } extended;
    } services;
};

static inline NTSTATUS xo_kerb_prepare_cipher(XoKerbArena *arena,
                                              KrbEncryptedData *encrypted,
                                              DWORD length)
{
    NTSTATUS status = STATUS_SUCCESS;
    encrypted->cipher.length = sizeof(XoKerbRc4Header) + length;
    encrypted->cipher.value =
        (BYTE *)xo_kerb_alloc(arena, encrypted->cipher.length);
    if (encrypted->cipher.value == 0) {
        status = KRB_ERR_GENERIC;
    }
    return status;
}

// the time xo_kerb_unique_time last read from the clock
LARGE_INTEGER xo_kerb_last_time;
// what xo_kerb_unique_time added to xo_kerb_last_time for the time it gave
// last, in a FILETIME's units
DWORD xo_kerb_time_step;

// the first datum of type in list, or null
KrbPaData *xo_kerb_find_pa_data(int type, KrbPaDataList *list)
{
    while (list != 0 && list->value.type != type) {
        list = list->next;
    }
    return list != 0 ? &list->value : 0;
}

// set time to kerb_time and microseconds, as a FILETIME count. a kerb_time in
// UTC that is all zeros or the start of 1970 gives 0
void xo_kerb_time_to_large_integer(LARGE_INTEGER *time,
                                   const XoAsn1GeneralizedTime *kerb_time,
                                   int microseconds)
{
    XoAsn1GeneralizedTime none;
    TIME_FIELDS fields;
    memset(&none, 0, sizeof(none));
    none.universal = 1;
    if (memcmp(&none, kerb_time, sizeof(none)) == 0) {
        time->QuadPart = 0;
        return;
    }
    none.year = 1970;
    none.month = 1;
    none.day = 1;
    if (memcmp(&none, kerb_time, sizeof(none)) == 0) {
        time->QuadPart = 0;
        return;
    }
    fields.Year = kerb_time->year;
    fields.Month = kerb_time->month;
    fields.Day = kerb_time->day;
    fields.Hour = kerb_time->hour;
    fields.Minute = kerb_time->minute;
    fields.Second = kerb_time->second;
    fields.Milliseconds = kerb_time->millisecond;
    fields.Weekday = 0;
    RtlTimeFieldsToTime(&fields, time);
    time->QuadPart += microseconds * FILE_TIME_MICROSECOND;
}

#define LAST_YEAR 2037 // the latest a time is written with
#define MICROSECONDS_PER_SECOND 1000000

// set kerb_time to time, a FILETIME count, in UTC. *microseconds, where
// microseconds is not null, gets the microseconds past the second. 0 gives
// the start of 1970, and a year past LAST_YEAR becomes LAST_YEAR
void xo_kerb_time_from_large_integer(XoAsn1GeneralizedTime *kerb_time,
                                     long *microseconds,
                                     const LARGE_INTEGER *time)
{
    TIME_FIELDS fields;
    memset(kerb_time, 0, sizeof(*kerb_time));
    if (time->QuadPart == 0) {
        kerb_time->year = 1970;
        kerb_time->month = 1;
        kerb_time->day = 1;
        if (microseconds != 0) {
            *microseconds = 0;
        }
    } else {
        RtlTimeToTimeFields(time, &fields);
        if (fields.Year > LAST_YEAR) {
            kerb_time->year = LAST_YEAR;
        } else {
            kerb_time->year = fields.Year;
        }
        // @hack redundant: millisecond and difference are set to 0, though the
        // memset has already cleared them
        kerb_time->millisecond = 0;
        kerb_time->month = (BYTE)fields.Month;
        kerb_time->day = (BYTE)fields.Day;
        kerb_time->hour = (BYTE)fields.Hour;
        kerb_time->minute = (BYTE)fields.Minute;
        kerb_time->second = (BYTE)fields.Second;
        if (microseconds != 0) {
            *microseconds = (long)(time->QuadPart / FILE_TIME_MICROSECOND %
                                   MICROSECONDS_PER_SECOND);
        }
        kerb_time->difference = 0;
    }
    kerb_time->universal = 1;
}

// close encoder, or decoder where encoder is null
void xo_kerb_free_coder(XoAsn1Encoder *encoder, XoAsn1Decoder *decoder)
{
    if (encoder != 0) {
        ASN1_CloseEncoder(encoder);
    } else if (decoder != 0) {
        ASN1_CloseDecoder(decoder);
    }
}

// return options with their bytes reversed, so that as a bit string they
// begin with their top bit
DWORD xo_kerb_flags_to_bits(DWORD options)
{
    DWORD bits;
    ((BYTE *)&bits)[0] = ((BYTE *)&options)[3];
    ((BYTE *)&bits)[1] = ((BYTE *)&options)[2];
    ((BYTE *)&bits)[2] = ((BYTE *)&options)[1];
    ((BYTE *)&bits)[3] = ((BYTE *)&options)[0];
    return bits;
}

// set time to the current FILETIME count. if the clock repeats its last
// reading, set time to one microsecond past the previous result
void xo_kerb_unique_time(LARGE_INTEGER *time)
{
    GetSystemTimeAsFileTime((FILETIME *)time);
    LARGE_INTEGER now = *time;
    if (now.QuadPart == xo_kerb_last_time.QuadPart) {
        xo_kerb_time_step += FILE_TIME_MICROSECOND;
        time->QuadPart += xo_kerb_time_step;
    } else {
        xo_kerb_time_step = 0;
        xo_kerb_last_time = now;
    }
}

NTSTATUS xo_kerb_system_time_set(LARGE_INTEGER time)
{
    return NtSetSystemTime(&time, 0);
}

// write name into buffer, of size bytes: its type as decimal text, then
// each of its names, each text with its zero, and a zero after the last. it
// returns 0, STATUS_INSUFFICIENT_RESOURCES where the type doesn't fit, or
// KRB_ERR_GENERIC where the names don't
NTSTATUS xo_kerb_name_to_string(const KrbPrincipalName *name, DWORD size,
                                char *buffer)
{
    NTSTATUS status = STATUS_SUCCESS;
    if (xo_snprintf(buffer, size, NAME_TYPE_FORMAT_TEXT, name->type) < 0) {
        status = STATUS_INSUFFICIENT_RESOURCES;
    } else {
        char *text = buffer + strlen(buffer) + 1;
        buffer += size;
        for (KrbStringList *entry = name->names; entry != 0;
             entry = entry->next) {
            DWORD length = strlen(entry->value) + 1;
            if (text + length + 1 > buffer) {
                status = KRB_ERR_GENERIC;
                goto done;
            }
            memcpy(text, entry->value, length);
            text += length;
        }
        *text = 0;
    }
done:
    return status;
}

#define HMAC_BLOCK_SIZE 64
#define HMAC_INNER_PAD 0x36363636
#define HMAC_OUTER_PAD 0x5c5c5c5c

// put the HMAC-MD5 of data and then data_2 under key in digest. a key longer
// than HMAC_BLOCK_SIZE is cut to it, where RFC 2104 hashes one. it returns
// TRUE
BOOLEAN xo_kerb_hmac_md5(const BYTE *key, DWORD key_length, const void *data,
                         DWORD length, const void *data_2, DWORD length_2,
                         BYTE *digest)
{
    BYTE inner[HMAC_BLOCK_SIZE];
    BYTE outer[HMAC_BLOCK_SIZE];
    BYTE outer_and_inner[HMAC_BLOCK_SIZE + MD5_DIGEST_SIZE];
    XnMd5Context md5;
    if (key_length > HMAC_BLOCK_SIZE) {
        key_length = HMAC_BLOCK_SIZE;
    }
    memset(inner, 0, sizeof(inner));
    memcpy(inner, key, key_length);
    memset(outer, 0, sizeof(outer));
    memcpy(outer, key, key_length);
    for (DWORD i = 0; i < HMAC_BLOCK_SIZE; i += sizeof(DWORD)) {
        *(DWORD *)&inner[i] ^= HMAC_INNER_PAD;
        *(DWORD *)&outer[i] ^= HMAC_OUTER_PAD;
    }
    xnet_md5_init(&md5);
    xnet_md5_update(&md5, inner, sizeof(inner));
    if (length != 0) {
        xnet_md5_update(&md5, (const BYTE *)data, length);
    }
    if (length_2 != 0) {
        xnet_md5_update(&md5, (const BYTE *)data_2, length_2);
    }
    xnet_md5_final(&md5);
    memcpy(outer_and_inner, outer, sizeof(outer));
    memcpy(outer_and_inner + sizeof(outer), md5.digest, sizeof(md5.digest));
    xnet_md5_init(&md5);
    xnet_md5_update(&md5, outer_and_inner, sizeof(outer_and_inner));
    xnet_md5_final(&md5);
    memcpy(digest, md5.digest, sizeof(md5.digest));
    return TRUE;
}

// decipher input, an XoKerbRc4Header and the data after it, under key and
// usage. output, which may be input, gets the data's *output_length bytes. it
// returns 0, or STATUS_LOGON_FAILURE where input is shorter than the header
// or the checksum is wrong
NTSTATUS xo_kerb_rc4_hmac_decrypt(const BYTE *key, DWORD key_length,
                                  DWORD usage, const BYTE *input,
                                  DWORD input_length, BYTE *output,
                                  DWORD *output_length)
{
    BYTE rc4[XC_RC4_STATE_SIZE];
    BYTE cipher_key[KERB_KEY_SIZE];
    BYTE checksum[MD5_DIGEST_SIZE];
    BYTE usage_key[KERB_KEY_SIZE];
    XoKerbRc4Header header;
    if (input_length < sizeof(header)) {
        return STATUS_LOGON_FAILURE;
    }
    xo_kerb_hmac_md5(key, key_length, &usage, sizeof(usage), 0, 0, usage_key);
    memcpy(&header, input, sizeof(header));
    *output_length = input_length - sizeof(header);
    memmove(output, input + sizeof(header), *output_length);
    xo_kerb_hmac_md5(usage_key, sizeof(usage_key), header.checksum,
                     sizeof(header.checksum), 0, 0, cipher_key);
    XcRC4Key(rc4, sizeof(cipher_key), cipher_key);
    XcRC4Crypt(rc4, sizeof(header.confounder), header.confounder);
    XcRC4Crypt(rc4, *output_length, output);
    xo_kerb_hmac_md5(usage_key, sizeof(usage_key), header.confounder,
                     sizeof(header.confounder), output, *output_length,
                     checksum);
    return memcmp(header.checksum, checksum, sizeof(checksum)) != 0
               ? STATUS_LOGON_FAILURE
               : STATUS_SUCCESS;
}

// put in nonce_key the key of a request's nonce: the RC4-HMAC checksum of
// nonce under key, with KEY_USAGE_NONCE_KEY. nothing reads arena
void xo_kerb_nonce_key(XoKerbArena *arena, const KrbTypedOctets *key,
                       DWORD nonce, BYTE *nonce_key)
{
    DWORD usage = KEY_USAGE_NONCE_KEY;
    BYTE signing_key[KERB_KEY_SIZE];
    XnMd5Context md5;
    xo_kerb_hmac_md5(key->value.value, key->value.length, SIGNING_KEY_TEXT,
                     sizeof(SIGNING_KEY_TEXT), 0, 0, signing_key);
    xnet_md5_init(&md5);
    xnet_md5_update(&md5, (const BYTE *)&usage, sizeof(usage));
    xnet_md5_update(&md5, (const BYTE *)&nonce, sizeof(nonce));
    xnet_md5_final(&md5);
    xo_kerb_hmac_md5(signing_key, sizeof(signing_key), md5.digest,
                     sizeof(md5.digest), 0, 0, nonce_key);
}

// how much of the HMAC of the capitals twice over goes into a PA_GAMERTAG
// datum's proof
#define PROOF_DIGEST_BYTES 8

// put a PA_GAMERTAG datum of gamertag, under key, first in list. it returns
// 0, or STATUS_INSUFFICIENT_RESOURCES where the arena has no room
NTSTATUS xo_kerb_add_pa_gamertag(XoKerbArena *arena, const char *gamertag,
                                 const KrbTypedOctets *key,
                                 KrbPaDataList **list)
{
    NTSTATUS status = STATUS_SUCCESS;
    KrbPaDataList *node =
        (KrbPaDataList *)xo_kerb_alloc(arena, sizeof(KrbPaDataList));
    if (node == 0) {
        status = STATUS_INSUFFICIENT_RESOURCES;
    } else {
        XoKerbPaGamertag *data =
            (XoKerbPaGamertag *)xo_kerb_alloc(arena, sizeof(XoKerbPaGamertag));
        if (data == 0) {
            status = STATUS_INSUFFICIENT_RESOURCES;
        } else {
            char upper[XONLINE_GAMERTAG_SIZE];
            BYTE digest[XC_SERVICE_DIGEST_SIZE];
            BYTE sha[XC_SHA_CONTEXT_SIZE];
            memset(upper, 0, sizeof(upper));
            for (DWORD i = 0; i < sizeof(upper) && gamertag[i] != 0; i++) {
                upper[i] = (char)toupper(gamertag[i]);
            }
            XcHMAC(key->value.value, key->value.length, (BYTE *)upper,
                   sizeof(upper), 0, 0, data->gamertag_digest);
            XcHMAC(key->value.value, key->value.length, (BYTE *)upper,
                   sizeof(upper), (BYTE *)upper, sizeof(upper), digest);
            xo_kerb_unique_time(&data->time);
            XcSHAInit(sha);
            XcSHAUpdate(sha, digest, PROOF_DIGEST_BYTES);
            XcSHAUpdate(sha, (BYTE *)&data->time, sizeof(data->time));
            XcSHAFinal(sha, data->proof);
            node->value.type = PA_GAMERTAG;
            node->value.value.length = sizeof(*data);
            node->value.value.value = (BYTE *)data;
            node->next = *list;
            *list = node;
        }
    }
    return status;
}

// put a PA_SERVER_DATA datum of a copy of value's length bytes first in
// list. it returns 0, or STATUS_INSUFFICIENT_RESOURCES where the arena has no
// room
NTSTATUS xo_kerb_add_pa_server_data(XoKerbArena *arena, DWORD length,
                                    const void *value, KrbPaDataList **list)
{
    NTSTATUS status = STATUS_SUCCESS;
    KrbPaDataList *node =
        (KrbPaDataList *)xo_kerb_alloc(arena, sizeof(KrbPaDataList));
    if (node == 0) {
        status = STATUS_INSUFFICIENT_RESOURCES;
    } else {
        BYTE *copy = (BYTE *)xo_kerb_alloc(arena, length);
        if (copy == 0) {
            status = STATUS_INSUFFICIENT_RESOURCES;
        } else {
            memcpy(copy, value, length);
            node->value.type = PA_SERVER_DATA;
            node->value.value.length = length;
            node->value.value.value = copy;
            node->next = *list;
            *list = node;
        }
    }
    return status;
}

// put a PA_CLIENT_VERSION datum first in list, signed under the key of nonce.
// it returns 0, or STATUS_INSUFFICIENT_RESOURCES where the arena has no
// room
NTSTATUS xo_kerb_add_pa_client_version(XoKerbArena *arena,
                                       const KrbTypedOctets *key, DWORD nonce,
                                       KrbPaDataList **list)
{
    NTSTATUS status = STATUS_SUCCESS;
    KrbPaDataList *node =
        (KrbPaDataList *)xo_kerb_alloc(arena, sizeof(KrbPaDataList));
    if (node == 0) {
        status = STATUS_INSUFFICIENT_RESOURCES;
    } else {
        XoKerbPaClientVersion *data = (XoKerbPaClientVersion *)xo_kerb_alloc(
            arena, sizeof(XoKerbPaClientVersion));
        if (data == 0) {
            status = STATUS_INSUFFICIENT_RESOURCES;
        } else {
            BYTE nonce_key[KERB_KEY_SIZE];
            // @hack redundant: a frame of the arena around code that leaves
            // nothing allocated in it, closed in each arm
            xo_kerb_mark(arena);
            xo_kerb_nonce_key(arena, key, nonce, nonce_key);
            DWORD version = arena->xo->title_version;
            DWORD title = arena->xo->title_id;
            // @bug logic: where the text doesn't fit, xo_snprintf returns -1
            // and length is 0, so the test never holds. no title's id or
            // version makes the text that long
            int length = xo_snprintf(data->text, sizeof(data->text),
                                     CLIENT_VERSION_FORMAT_TEXT,
                                     LIBRARY_VERSION_TEXT, title, version) +
                         1;
            if (length < 0) {
                status = STATUS_INSUFFICIENT_RESOURCES;
                xo_kerb_release(arena);
            } else {
                XcHMAC(nonce_key, sizeof(nonce_key), (BYTE *)data->text, length,
                       0, 0, data->digest);
                node->value.value.value = (BYTE *)data;
                node->value.value.length = sizeof(data->digest) + length;
                xo_kerb_release(arena);
                node->value.type = PA_CLIENT_VERSION;
                node->next = *list;
                *list = node;
            }
        }
    }
    return status;
}

// put in chained_key the key that an AS request chained to ticket is made
// under: the RC4-HMAC checksum of ticket's session key under key, with
// KEY_USAGE_CHAINED_KEY
void xo_kerb_chained_key(const KrbTypedOctets *key,
                         const XoAccountTicket *ticket, BYTE *chained_key)
{
    DWORD usage = KEY_USAGE_CHAINED_KEY;
    BYTE signing_key[KERB_KEY_SIZE];
    XnMd5Context md5;
    xo_kerb_hmac_md5(key->value.value, key->value.length, SIGNING_KEY_TEXT,
                     sizeof(SIGNING_KEY_TEXT), 0, 0, signing_key);
    xnet_md5_init(&md5);
    xnet_md5_update(&md5, (const BYTE *)&usage, sizeof(usage));
    xnet_md5_update(&md5, ticket->session_key, sizeof(ticket->session_key));
    xnet_md5_final(&md5);
    xo_kerb_hmac_md5(signing_key, sizeof(signing_key), md5.digest,
                     sizeof(md5.digest), 0, 0, chained_key);
}

// make an encoder in *encoder, or a decoder in *decoder where encoder is null,
// on the arena. it returns 0, or KRB_ERR_GENERIC
int xo_kerb_create_coder(XoKerbArena *arena, XoAsn1Encoder **encoder,
                         XoAsn1Decoder **decoder)
{
    int status = KRB_ERR_GENERIC;
    int result;
    XoAsn1Module *module = &arena->xo->kerb_module;
    if (encoder != 0) {
        result = ASN1_CreateEncoder(&arena->heap, module, encoder, 0, 0, 0);
    } else {
        result = ASN1_CreateDecoder(&arena->heap, module, decoder, 0, 0, 0);
    }
    if (result == ASN1_SUCCESS) {
        status = 0;
    }
    return status;
}

// encode data, of kind pdu, into *buffer, of *length bytes. a null *buffer
// gets the encoding's place in the arena. *length gets the encoding's bytes.
// it returns 0, or for a failure KRB_ERR_GENERIC or
// STATUS_INSUFFICIENT_RESOURCES. the encoder stays in the arena
NTSTATUS xo_kerb_encode(XoKerbArena *arena, void *data, int pdu, DWORD *length,
                        BYTE **buffer)
{
    XoAsn1Encoder *encoder = 0;
    XoKerbFrame frame;
    int result;
    NTSTATUS status = xo_kerb_create_coder(arena, &encoder, 0);
    if (status != 0) {
        goto done;
    }
    frame.begin(arena);
    if (*buffer != 0) {
        result = ASN1_Encode(encoder, data, pdu, ASN1_FLAG_SET_BUFFER, *buffer,
                             *length);
    } else {
        result = ASN1_Encode(encoder, data, pdu, ASN1_FLAG_ALLOCATE, 0, 0);
    }
    if (result < 0) {
        status = KRB_ERR_GENERIC;
    } else if (*buffer != 0) {
        if (*buffer == encoder->buffer) {
            *length = encoder->length;
            goto encoded;
        }
        *length = 0;
        *buffer = 0;
        status = STATUS_INSUFFICIENT_RESOURCES;
    } else {
        *length = encoder->length;
        *buffer = encoder->buffer;
        DWORD size = *length;
        BYTE *temporary =
            arena->scratch_size >= size ? 0 : (BYTE *)_alloca(size);
        frame.keep(buffer, size,
                   xo_kerb_save_bytes(arena, buffer, size, temporary));
        goto encoded;
    }
    frame.discard();
    goto done;
encoded:
    xo_kerb_free_coder(encoder, 0);
    frame.release();
done:
    return status;
}

// decode length bytes at buffer, of kind pdu, into the arena, and point *data
// at the value. it returns 0, KDC_ERR_MORE_DATA where the data ends inside a
// value or ASN1_Decode refuses its arguments, or KRB_ERR_GENERIC. a failed
// decode leaves *data null
NTSTATUS xo_kerb_decode(XoKerbArena *arena, const BYTE *buffer, DWORD length,
                        int pdu, void **data)
{
    XoAsn1Decoder *decoder = 0;
    NTSTATUS status = xo_kerb_create_coder(arena, 0, &decoder);
    if (status != 0) {
        return status;
    }
    *data = 0;
    int result = ASN1_Decode(decoder, data, pdu, ASN1_FLAG_SET_BUFFER,
                             (BYTE *)buffer, length);
    if (result < 0) {
        if (result == ASN1_ERR_BADARGS || result == ASN1_ERR_EOD) {
            status = KDC_ERR_MORE_DATA;
        } else {
            status = KRB_ERR_GENERIC;
        }
        // @hack redundant: *data is cleared again after a failure, though
        // ASN1_Decode leaves it null and the first clear is enough
        *data = 0;
    }
    xo_kerb_free_coder(0, decoder);
    return status;
}

// decipher encrypted's cipher under key and usage into output, as
// xo_kerb_rc4_hmac_decrypt does. nothing reads arena
NTSTATUS xo_kerb_decrypt(XoKerbArena *arena, const KrbEncryptedData *encrypted,
                         const KrbTypedOctets *key, DWORD usage, DWORD *length,
                         BYTE *output)
{
    NTSTATUS status = STATUS_SUCCESS;
    if (xo_kerb_rc4_hmac_decrypt(
            key->value.value, key->value.length, usage, encrypted->cipher.value,
            encrypted->cipher.length, output, length) < 0) {
        status = STATUS_LOGON_FAILURE;
    }
    return status;
}

// make name of type, with first and then second where that is not null. it
// returns 0, or KRB_ERR_GENERIC where the arena has no room
int xo_kerb_build_name(XoKerbArena *arena, KrbPrincipalName *name, int type,
                       char *first, char *second)
{
    int status = 0;
    name->type = type;
    KrbStringList *entry =
        (KrbStringList *)xo_kerb_alloc(arena, sizeof(*entry));
    if (entry == 0) {
        status = KRB_ERR_GENERIC;
    } else {
        entry->value = first;
        entry->next = 0;
        name->names = entry;
        if (second != 0) {
            KrbStringList *last =
                (KrbStringList *)xo_kerb_alloc(arena, sizeof(*last));
            if (last == 0) {
                status = KRB_ERR_GENERIC;
            } else {
                last->value = second;
                last->next = 0;
                entry->next = last;
            }
        }
    }
    return status;
}

// make name of text, as xo_kerb_name_to_string writes one. its names point
// into text. it returns 0, or KRB_ERR_GENERIC where the arena has no room
int xo_kerb_name_from_string(XoKerbArena *arena, char *text,
                             KrbPrincipalName *name)
{
    int status = 0;
    memset(name, 0, sizeof(*name));
    name->type = atoi(text);
    char *component = text + strlen(text) + 1;
    KrbStringList *last = 0;
    while (*component != 0) {
        KrbStringList *entry =
            (KrbStringList *)xo_kerb_alloc(arena, sizeof(*entry));
        if (entry == 0) {
            status = KRB_ERR_GENERIC;
            break;
        }
        entry->next = 0;
        entry->value = component;
        if (last != 0) {
            last->next = entry;
        } else {
            name->names = entry;
        }
        last = entry;
        component += strlen(component) + 1;
    }
    return status;
}

// encipher input under key and usage into output, which may be input. output
// begins with an XoKerbRc4Header with a random confounder, and *output_length
// gets the bytes of both. nothing reads arena. it returns 0
NTSTATUS xo_kerb_rc4_hmac_encrypt(XoKerbArena *arena, const BYTE *key,
                                  DWORD key_length, DWORD usage,
                                  const BYTE *input, DWORD input_length,
                                  BYTE *output, DWORD *output_length)
{
    BYTE rc4[XC_RC4_STATE_SIZE];
    BYTE cipher_key[KERB_KEY_SIZE];
    BYTE usage_key[KERB_KEY_SIZE];
    XoKerbRc4Header *header = (XoKerbRc4Header *)output;
    xo_kerb_hmac_md5(key, key_length, &usage, sizeof(usage), 0, 0, usage_key);
    memmove(output + sizeof(*header), input, input_length);
    *output_length = sizeof(*header) + input_length;
    // @hack redundant: the HMAC overwrites the zeroed checksum
    memset(header->checksum, 0, sizeof(header->checksum));
    XNetRandom(header->confounder, sizeof(header->confounder));
    xo_kerb_hmac_md5(usage_key, sizeof(usage_key), header->confounder,
                     *output_length - sizeof(header->checksum), 0, 0,
                     header->checksum);
    xo_kerb_hmac_md5(usage_key, sizeof(usage_key), header->checksum,
                     sizeof(header->checksum), 0, 0, cipher_key);
    XcRC4Key(rc4, sizeof(cipher_key), cipher_key);
    XcRC4Crypt(rc4, *output_length - sizeof(header->checksum),
               header->confounder);
    return STATUS_SUCCESS;
}

// make checksum the MD5 checksum of body's encoding, in the arena. it returns
// 0, or STATUS_INSUFFICIENT_RESOURCES where the arena has no room or the
// body doesn't encode
NTSTATUS xo_kerb_body_checksum(XoKerbArena *arena, KrbKdcReqBody *body,
                               KrbTypedOctets *checksum)
{
    XoAsn1OctetString encoded = {0, 0};
    NTSTATUS status = STATUS_SUCCESS;
    XnMd5Context md5;
    memset(checksum, 0, sizeof(*checksum));
    checksum->value.value = (BYTE *)xo_kerb_alloc(arena, sizeof(md5.digest));
    if (checksum->value.value == 0) {
        status = STATUS_INSUFFICIENT_RESOURCES;
    } else {
        checksum->value.length = sizeof(md5.digest);
        checksum->type = KERB_CHECKSUM_MD5;
        xo_kerb_mark(arena);
        if (xo_kerb_encode(arena, body, KRB_PDU_KDC_REQ_BODY, &encoded.length,
                           &encoded.value) != 0) {
            status = STATUS_INSUFFICIENT_RESOURCES;
        } else {
            xnet_md5_init(&md5);
            xnet_md5_update(&md5, encoded.value, encoded.length);
            xnet_md5_final(&md5);
            memcpy(checksum->value.value, md5.digest, sizeof(md5.digest));
        }
        xo_kerb_release(arena);
    }
    return status;
}

// decipher pa_data, a PA_MACHINE_ACCOUNT datum, into ticket's machine_account,
// trying the key of each of ticket's nonces in turn. it returns 0,
// STATUS_LOGON_FAILURE where none gives a whole XoMachineAccount, or
// xo_kerb_decode's failure
NTSTATUS xo_kerb_read_pa_machine_account(XoKerbArena *arena,
                                         const KrbPaData *pa_data,
                                         const KrbTypedOctets *key,
                                         XoAccountTicket *ticket)
{
    NTSTATUS status;
    KrbEncryptedData *encrypted = 0;
    XoKerbFrame frame;
    frame.begin(arena);
    DWORD i;
    DWORD length;
    BYTE nonce_key[KERB_KEY_SIZE];
    status = xo_kerb_decode(arena, pa_data->value.value, pa_data->value.length,
                            KRB_PDU_ENCRYPTED_DATA, (void **)&encrypted);
    if (status == 0) {
        if (encrypted->cipher.length !=
            sizeof(XoKerbRc4Header) + sizeof(XoMachineAccount)) {
            status = STATUS_LOGON_FAILURE;
            goto done;
        }
        for (i = 0; i < ticket->nonce_count; i++) {
            KrbTypedOctets nonce_octets = {KERB_ETYPE_RC4_HMAC_NT,
                                           sizeof(nonce_key), nonce_key};
            xo_kerb_nonce_key(arena, key, ticket->nonces[i], nonce_key);
            if (xo_kerb_decrypt(arena, encrypted, &nonce_octets,
                                KEY_USAGE_MACHINE_ACCOUNT, &length,
                                (BYTE *)ticket->machine_account) == 0) {
                if (length != sizeof(XoMachineAccount)) {
                    status = STATUS_LOGON_FAILURE;
                    goto done;
                }
                break;
            }
        }
        // @hack redundant: status already holds STATUS_SUCCESS on the else path
        if (i == ticket->nonce_count) {
            status = STATUS_LOGON_FAILURE;
        } else {
            status = STATUS_SUCCESS;
        }
    }
done:
    frame.release();
    return status;
}

// decipher pa_data, a PA_SERVICE_REPLY datum, into reply, as
// xo_kerb_read_pa_machine_account does its datum
NTSTATUS xo_kerb_read_pa_services(XoKerbArena *arena, const KrbPaData *pa_data,
                                  const KrbTypedOctets *key,
                                  XoServiceTicket *ticket,
                                  XoKerbServiceReply *reply)
{
    NTSTATUS status;
    KrbEncryptedData *encrypted = 0;
    XoKerbFrame frame;
    frame.begin(arena);
    DWORD i;
    DWORD length;
    BYTE nonce_key[KERB_KEY_SIZE];
    status = xo_kerb_decode(arena, pa_data->value.value, pa_data->value.length,
                            KRB_PDU_ENCRYPTED_DATA, (void **)&encrypted);
    if (status == 0) {
        if (encrypted->cipher.length !=
            sizeof(XoKerbRc4Header) + sizeof(XoKerbServiceReply)) {
            status = STATUS_LOGON_FAILURE;
            goto done;
        }
        for (i = 0; i < ticket->nonce_count; i++) {
            KrbTypedOctets nonce_octets = {KERB_ETYPE_RC4_HMAC_NT,
                                           sizeof(nonce_key), nonce_key};
            xo_kerb_nonce_key(arena, key, ticket->nonces[i], nonce_key);
            if (xo_kerb_decrypt(arena, encrypted, &nonce_octets,
                                KEY_USAGE_SERVICE_REPLY, &length,
                                (BYTE *)reply) == 0) {
                if (length != sizeof(XoKerbServiceReply)) {
                    status = STATUS_LOGON_FAILURE;
                    goto done;
                }
                break;
            }
        }
        // @hack redundant: status already holds STATUS_SUCCESS on the else path
        if (i == ticket->nonce_count) {
            status = STATUS_LOGON_FAILURE;
        } else {
            status = STATUS_SUCCESS;
        }
    }
done:
    frame.release();
    return status;
}

// put a PA_PAC_REQUEST_EX datum last in list. with include it asks for the
// PAC's sections 13 and 14, and else for no PAC. it returns 0, or
// STATUS_INSUFFICIENT_RESOURCES where the arena has no room
NTSTATUS xo_kerb_add_pac_request(XoKerbArena *arena, BOOL include,
                                 KrbPaDataList **list)
{
    NTSTATUS status = STATUS_SUCCESS;
    KrbPaPacRequest request;
    KrbIntList sections[2];
    KrbPaDataList *node =
        (KrbPaDataList *)xo_kerb_alloc(arena, sizeof(KrbPaDataList));
    if (node == 0) {
        status = STATUS_INSUFFICIENT_RESOURCES;
        goto done;
    }
    memset(&request, 0, sizeof(request));
    // @hack redundant: include_pac is set to FALSE, which the memset has
    // already stored. the test needs only its true branch
    if (include) {
        request.sections = &sections[0];
        request.include_pac = TRUE;
        request.bit_mask = KRB_PA_PAC_REQUEST_SECTIONS_PRESENT;
        sections[0].next = &sections[1];
        sections[0].value = 13;
        sections[1].next = 0;
        sections[1].value = 14;
    } else {
        request.include_pac = FALSE;
    }
    if (xo_kerb_encode(arena, &request, KRB_PDU_PA_PAC_REQUEST,
                       &node->value.value.length,
                       &node->value.value.value) != 0) {
        status = STATUS_INSUFFICIENT_RESOURCES;
        goto done;
    }
    node->value.type = PA_PAC_REQUEST_EX;
    if (*list != 0) {
        KrbPaDataList *last = *list;
        while (last->next != 0) {
            last = last->next;
        }
        last->next = node;
    } else {
        *list = node;
    }
    node->next = 0;
done:
    return status;
}

// put a PA_CHAINED_TICKET datum first in list: chained's ticket, as a list
// of one ticket. it returns 0, or STATUS_INSUFFICIENT_RESOURCES where the
// arena has no room or a coding fails
NTSTATUS xo_kerb_add_pa_chained_ticket(XoKerbArena *arena,
                                       XoAccountTicket *chained,
                                       KrbPaDataList **list)
{
    NTSTATUS status = STATUS_SUCCESS;
    KrbTicketList *entry;
    KrbPaDataList *node =
        (KrbPaDataList *)xo_kerb_alloc(arena, sizeof(KrbPaDataList));
    if (node == 0) {
        status = STATUS_INSUFFICIENT_RESOURCES;
        goto done;
    }
    XoKerbFrame frame;
    frame.begin(arena);
    KrbTicket *decoded = 0;
    if (xo_kerb_decode(arena, chained->ticket, chained->ticket_length,
                       KRB_PDU_TICKET, (void **)&decoded) != 0) {
        goto failed;
    }
    entry = (KrbTicketList *)xo_kerb_alloc(arena, sizeof(KrbTicketList));
    if (entry == 0) {
        goto failed;
    }
    entry->value = *decoded;
    entry->next = 0;
    if (xo_kerb_encode(arena, &entry, KRB_PDU_TICKETS,
                       &node->value.value.length,
                       &node->value.value.value) != 0) {
        goto failed;
    }
    DWORD length = node->value.value.length;
    BYTE *temporary =
        arena->scratch_size >= length ? 0 : (BYTE *)_alloca(length);
    frame.keep(
        &node->value.value.value, length,
        xo_kerb_save_bytes(arena, &node->value.value.value, length, temporary));
    frame.release();
    node->value.type = PA_CHAINED_TICKET;
    node->next = *list;
    *list = node;
    goto done;
failed:
    status = STATUS_INSUFFICIENT_RESOURCES;
    frame.discard();
done:
    return status;
}

NTSTATUS CXo::kerb_ap_reply_verify(XoServiceTicket *ticket,
                                   const LARGE_INTEGER *times, DWORD count,
                                   BYTE *subkey, DWORD subkey_length,
                                   const BYTE *reply, DWORD reply_length)
{
    NTSTATUS status;
    KrbApRep *decoded = 0;
    KrbEncApRepPart *part = 0;
    BYTE *space = (BYTE *)_alloca(ARENA_SIZE);
    XoKerbArena arena;
    xo_kerb_arena_init(&arena, space, ARENA_SIZE, 0, 0, this);
    if (xo_kerb_decode(&arena, reply, reply_length, KRB_PDU_AP_REP,
                       (void **)&decoded) != 0) {
        goto undecoded;
    }
    if (decoded->pvno != KERBEROS_VERSION || decoded->msg_type != KRB_AP_REP) {
        goto failed;
    }
    {
        KrbTypedOctets key = {KERB_ETYPE_RC4_HMAC_NT,
                              sizeof(ticket->session_key), ticket->session_key};
        status = xo_kerb_decrypt(
            &arena, &decoded->enc_part, &key, KEY_USAGE_AP_REP_PART,
            &decoded->enc_part.cipher.length, decoded->enc_part.cipher.value);
        if (status != 0) {
            // @hack redundant: xo_kerb_decrypt never returns KRB_ERR_GENERIC,
            // so this always sets STATUS_LOGON_FAILURE
            status = status == KRB_ERR_GENERIC ? STATUS_INSUFFICIENT_RESOURCES
                                               : STATUS_LOGON_FAILURE;
            goto done;
        }
    }
    if (xo_kerb_decode(&arena, decoded->enc_part.cipher.value,
                       decoded->enc_part.cipher.length, KRB_PDU_ENC_AP_REP_PART,
                       (void **)&part) != 0) {
        goto undecoded;
    }
    DWORD i;
    for (i = 0; i < count; i++) {
        XoAsn1GeneralizedTime time;
        long microseconds;
        xo_kerb_time_from_large_integer(&time, &microseconds, times);
        times++;
        if (microseconds == part->cusec &&
            memcmp(&time, &part->ctime, sizeof(time)) == 0) {
            break;
        }
    }
    if (i == count || (part->o[0] & KRB_ENC_AP_REP_PART_SUBKEY_PRESENT) == 0 ||
        part->subkey.type != XNET_AP_TYPE ||
        part->subkey.value.length != subkey_length) {
        goto failed;
    }
    memcpy(subkey, part->subkey.value.value, subkey_length);
    status = STATUS_SUCCESS;
    goto done;
failed:
    status = STATUS_LOGON_FAILURE;
    goto done;
undecoded:
    status = STATUS_INSUFFICIENT_RESOURCES;
done:
    return status;
}

// decipher encrypted in the arena, and decode it as kind pdu, an EncASRepPart
// or an EncTGSRepPart, into *data. an EncASRepPart that fails to decode is
// tried as an EncTGSRepPart. it returns 0, or the failure with *data null.
// KRB_ERR_GENERIC also says the arena has no room
NTSTATUS xo_kerb_decrypt_and_decode(XoKerbArena *arena,
                                    const KrbEncryptedData *encrypted,
                                    const KrbTypedOctets *key, int pdu,
                                    void **data)
{
    *data = 0;
    BYTE *buffer = (BYTE *)xo_kerb_alloc(arena, encrypted->cipher.length);
    if (buffer == 0) {
        return KRB_ERR_GENERIC;
    }
    DWORD length = encrypted->cipher.length;
    // @hack redundant: no caller passes KRB_PDU_AS_REP, so the test always
    // selects KEY_USAGE_TGS_REP_PART
    NTSTATUS status = xo_kerb_decrypt(
        arena, encrypted, key,
        pdu == KRB_PDU_AS_REP ? KEY_USAGE_AS_REP_PART : KEY_USAGE_TGS_REP_PART,
        &length, buffer);
    if (status == 0) {
        status = xo_kerb_decode(arena, buffer, length, pdu, data);
        if (status != 0 && pdu == KRB_PDU_ENC_AS_REP_PART) {
            status = xo_kerb_decode(arena, buffer, length,
                                    KRB_PDU_ENC_TGS_REP_PART, data);
        }
    }
    // @hack redundant: test and clear *data on failure instead of returning
    // status directly. no failure leaves *data set
    if (status != 0 && *data != 0) {
        *data = 0;
    }
    return status;
}

// encipher input_length bytes of input under key and usage into encrypted's
// cipher, whose value the caller has allocated with room for an
// XoKerbRc4Header too. nothing reads key_type. it returns 0
NTSTATUS xo_kerb_encrypt(XoKerbArena *arena, KrbEncryptedData *encrypted,
                         DWORD input_length, const BYTE *input, DWORD key_type,
                         DWORD usage, const KrbTypedOctets *key)
{
    NTSTATUS status = STATUS_SUCCESS;
    encrypted->etype = KERB_ETYPE_RC4_HMAC_NT;
    if (xo_kerb_rc4_hmac_encrypt(arena, key->value.value, key->value.length,
                                 usage, input, input_length,
                                 encrypted->cipher.value,
                                 &encrypted->cipher.length) < 0) {
        status = KRB_ERR_GENERIC;
    }
    return status;
}

// put a PA_ENC_TIMESTAMP datum of time, enciphered under key, first in
// list. it returns 0, KDC_ERROR_STATUS | KRB_ERR_GENERIC where the arena has
// no room for the cipher, or STATUS_INSUFFICIENT_RESOURCES where anything
// else fails
NTSTATUS xo_kerb_add_pa_timestamp(XoKerbArena *arena, const KrbTypedOctets *key,
                                  const LARGE_INTEGER *time,
                                  KrbPaDataList **list)
{
    KrbPaEncTsEnc timestamp = {0};
    KrbEncryptedData encrypted;
    memset(&encrypted, 0, sizeof(encrypted));
    NTSTATUS status = STATUS_SUCCESS;
    BYTE *encoded = 0;
    DWORD length = 0;
    KrbPaDataList *node =
        (KrbPaDataList *)xo_kerb_alloc(arena, sizeof(KrbPaDataList));
    if (node == 0) {
        status = STATUS_INSUFFICIENT_RESOURCES;
        goto done;
    }
    XoKerbFrame frame;
    frame.begin(arena);
    xo_kerb_time_from_large_integer(&timestamp.patimestamp, &timestamp.pausec,
                                    time);
    timestamp.bit_mask = KRB_PA_ENC_TS_ENC_PAUSEC_PRESENT;
    if (xo_kerb_encode(arena, &timestamp, KRB_PDU_PA_ENC_TS_ENC, &length,
                       &encoded) != 0) {
        goto failed;
    }
    encrypted.cipher.length = sizeof(XoKerbRc4Header) + length;
    encrypted.cipher.value =
        (BYTE *)xo_kerb_alloc(arena, encrypted.cipher.length);
    if (encrypted.cipher.value == 0) {
        status = KDC_ERROR_STATUS | KRB_ERR_GENERIC;
        goto discard;
    }
    if (xo_kerb_encrypt(arena, &encrypted, length, encoded, key->type,
                        KEY_USAGE_PA_ENC_TIMESTAMP, key) != 0) {
        goto failed;
    }
    if (xo_kerb_encode(arena, &encrypted, KRB_PDU_ENCRYPTED_DATA,
                       &node->value.value.length,
                       &node->value.value.value) != 0) {
        goto failed;
    }
    DWORD size = node->value.value.length;
    BYTE *temporary = arena->scratch_size >= size ? 0 : (BYTE *)_alloca(size);
    frame.keep(
        &node->value.value.value, size,
        xo_kerb_save_bytes(arena, &node->value.value.value, size, temporary));
    frame.release();
    node->value.type = PA_ENC_TIMESTAMP;
    node->next = *list;
    *list = node;
    goto done;
failed:
    status = STATUS_INSUFFICIENT_RESOURCES;
discard:
    frame.discard();
done:
    return status;
}

// put a PA_SERVICE_REQUEST datum first in list: the services of ticket, for
// the title and account_ticket's users, enciphered under the key of nonce. it
// returns what xo_kerb_add_pa_timestamp does
NTSTATUS xo_kerb_add_pa_services(XoKerbArena *arena, const KrbTypedOctets *key,
                                 XoAccountTicket *account_ticket, DWORD nonce,
                                 XoServiceTicket *ticket, KrbPaDataList **list)
{
    NTSTATUS status = STATUS_SUCCESS;
    KrbEncryptedData encrypted;
    memset(&encrypted, 0, sizeof(encrypted));
    XoKerbServiceRequest *request =
        (XoKerbServiceRequest *)_alloca(sizeof(XoKerbServiceRequest));
    // @hack redundant: the request zeroed, which its stores below fill whole
    memset(request, 0, sizeof(*request));
    KrbPaDataList *node =
        (KrbPaDataList *)xo_kerb_alloc(arena, sizeof(KrbPaDataList));
    if (node == 0) {
        status = STATUS_INSUFFICIENT_RESOURCES;
        goto done;
    }
    XoKerbFrame frame;
    frame.begin(arena);
    {
        CXo *xo = arena->xo;
        request->version = SERVICE_REQUEST_VERSION;
        request->size = sizeof(*request);
        request->client_version = xo_kerb_client_version;
        request->title = xo->title_id;
        request->title_version = xo->title_version;
        request->region = xo->game_region;
        for (DWORD i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
            request->users[i] = account_ticket->users[i];
        }
        memcpy(request->services, &ticket->service_ids,
               sizeof(request->services));
        request->service_count = ticket->service_count;
        BYTE nonce_key[KERB_KEY_SIZE];
        xo_kerb_nonce_key(arena, key, nonce, nonce_key);
        KrbTypedOctets nonce_octets = {KERB_ETYPE_RC4_HMAC_NT,
                                       sizeof(nonce_key), nonce_key};
        encrypted.cipher.length = sizeof(XoKerbRc4Header) + sizeof(*request);
        encrypted.cipher.value =
            (BYTE *)xo_kerb_alloc(arena, encrypted.cipher.length);
        if (encrypted.cipher.value == 0) {
            status = KDC_ERROR_STATUS | KRB_ERR_GENERIC;
            goto discard;
        }
        if (xo_kerb_encrypt(arena, &encrypted, sizeof(*request),
                            (BYTE *)request, KERB_ETYPE_RC4_HMAC_NT,
                            KEY_USAGE_SERVICE_REQUEST, &nonce_octets) != 0) {
            goto failed;
        }
        if (xo_kerb_encode(arena, &encrypted, KRB_PDU_ENCRYPTED_DATA,
                           &node->value.value.length,
                           &node->value.value.value) != 0) {
            goto failed;
        }
    }
    DWORD length = node->value.value.length;
    BYTE *temporary =
        arena->scratch_size >= length ? 0 : (BYTE *)_alloca(length);
    frame.keep(
        &node->value.value.value, length,
        xo_kerb_save_bytes(arena, &node->value.value.value, length, temporary));
    frame.release();
    node->value.type = PA_SERVICE_REQUEST;
    node->next = *list;
    *list = node;
    goto done;
failed:
    status = STATUS_INSUFFICIENT_RESOURCES;
discard:
    frame.discard();
done:
    return status;
}

NTSTATUS CXo::kerb_as_request_build(BOOL default_realm, XONLINE_USER *user,
                                    BYTE *buffer, DWORD *length,
                                    XoAccountTicket *ticket)
{
    BYTE *space = (BYTE *)_alloca(ARENA_SIZE);
    XoKerbArena arena;
    xo_kerb_arena_init(&arena, space, ARENA_SIZE, buffer, *length, this);
    KrbKdcReq request;
    memset(&request, 0, sizeof(request));
    KrbTypedOctets account_key = {KERB_ETYPE_RC4_HMAC_NT, sizeof(user->key),
                                  user->key};
    // @hack redundant: set request.padata to null again instead of relying on
    // memset alone
    request.padata = 0;
    if (ticket->chained != 0) {
        xo_kerb_chained_key(&account_key, ticket->chained, ticket->request_key);
        if (xo_kerb_add_pa_chained_ticket(&arena, ticket->chained,
                                          &request.padata) < 0) {
            return STATUS_INSUFFICIENT_RESOURCES;
        }
    } else {
        memcpy(ticket->request_key, account_key.value.value,
               sizeof(ticket->request_key));
    }
    KrbTypedOctets request_key = {KERB_ETYPE_RC4_HMAC_NT,
                                  sizeof(ticket->request_key),
                                  ticket->request_key};
    NTSTATUS status = xo_kerb_add_pac_request(&arena, TRUE, &request.padata);
    if (status < 0) {
        return status;
    }
    LARGE_INTEGER time;
    xo_kerb_unique_time(&time);
    status =
        xo_kerb_add_pa_timestamp(&arena, &request_key, &time, &request.padata);
    if (status < 0) {
        return status;
    }
    // @bug logic: for AS requests, xo_kerb_add_pa_client_version signs the
    // client version datum before XNetRandom sets the nonce. TGS requests set
    // the nonce first. all AS requests for an account carry the same datum
    // because each signs it with the key for nonce 0
    status = xo_kerb_add_pa_client_version(
        &arena, &account_key, request.req_body.nonce, &request.padata);
    if (status < 0) {
        return status;
    }
    status = xo_kerb_add_pa_gamertag(&arena, user->szGamertag, &account_key,
                                     &request.padata);
    if (status < 0) {
        return status;
    }
    if (ticket->pa_data_length != 0) {
        status = xo_kerb_add_pa_server_data(&arena, ticket->pa_data_length,
                                            ticket->pa_data, &request.padata);
        if (status < 0) {
            return status;
        }
    }
    if (request.padata != 0) {
        request.o[0] |= KRB_KDC_REQ_PADATA_PRESENT;
    }
    DWORD options = xo_kerb_flags_to_bits(KDC_OPT_CANONICALIZE);
    request.req_body.kdc_options.length = OPTIONS_BITS;
    request.req_body.kdc_options.value = (BYTE *)&options;
    XNetRandom((BYTE *)&request.req_body.nonce, sizeof(request.req_body.nonce));
    xo_kerb_time_from_large_integer(&request.req_body.till, 0,
                                    &xo_kerb_max_time);
    char name[64];
    if (user->domain[0] != 0) {
        if (xo_snprintf(name, sizeof(name), CLIENT_NAME_FORMAT_TEXT,
                        user->szGamertag, user->domain) < 0) {
            return STATUS_INSUFFICIENT_RESOURCES;
        }
    } else {
        lstrcpynA(name, user->szGamertag, sizeof(name));
    }
    char *space_in_name;
    while ((space_in_name = strchr(name, ' ')) != 0) {
        *space_in_name = '_';
    }
    if (xo_kerb_build_name(&arena, &request.req_body.cname,
                           KRB_NT_ENTERPRISE_PRINCIPAL, name, 0) != 0) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    request.req_body.o[0] |= KRB_KDC_REQ_BODY_CNAME_PRESENT;
    char *realm = default_realm ? DEFAULT_REALM_TEXT : user->kerberosRealm;
    lstrcpynA(ticket->request_realm, realm, sizeof(ticket->request_realm));
    if (xo_kerb_build_name(&arena, &request.req_body.sname, KRB_NT_SRV_INST,
                           TGS_NAME_TEXT, realm) != 0) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    request.req_body.o[0] |= KRB_KDC_REQ_BODY_SNAME_PRESENT;
    request.req_body.realm = user->kerberosRealm;
    XoAsn1OctetString encoded = {*length, buffer};
    request.pvno = KERBEROS_VERSION;
    request.msg_type = KRB_AS_REQ;
    request.req_body.etype = &xo_kerb_encryption_types;
    if (xo_kerb_encode(&arena, &request, KRB_PDU_AS_REQ, &encoded.length,
                       &encoded.value) != 0) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    *length = encoded.length;
    DWORD count = 0;
    if (ticket->chained != 0) {
        ticket->machine_id = ticket->chained->machine_id;
        for (DWORD i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
            if (ticket->chained->users[i] != 0) {
                ticket->users[count++] = ticket->chained->users[i];
            }
        }
    }
    if (!default_realm) {
        ticket->users[count] = user->xuid.qwUserID;
    }
    ticket->nonces[ticket->nonce_count++] = request.req_body.nonce;
    memcpy(ticket->key, user->key, sizeof(ticket->key));
    return STATUS_SUCCESS;
}

// the heap tag of an XoMachineAccount
#define MACHINE_ACCOUNT_TAG 0x2010

NTSTATUS CXo::kerb_as_reply_read(const BYTE *buffer, DWORD length,
                                 XoAccountTicket *ticket)
{
    NTSTATUS status = STATUS_SUCCESS;
    KrbKdcRep *reply = 0;
    KrbEncKdcRepPart *part = 0;
    KrbError *error = 0;
    BYTE *encoded;
    BYTE *space = (BYTE *)_alloca(ARENA_SIZE);
    XoKerbArena arena;
    xo_kerb_arena_init(&arena, space, ARENA_SIZE, 0, 0, this);
    if (xo_kerb_decode(&arena, buffer, length, KRB_PDU_AS_REP,
                       (void **)&reply) != 0) {
        if (xo_kerb_decode(&arena, buffer, length, KRB_PDU_ERROR,
                           (void **)&error) != 0) {
            status = STATUS_LOGON_FAILURE;
            goto done;
        }
        DWORD code = error->error_code;
        status = KDC_ERROR_STATUS | code;
        // an error answers this exchange if its e-text is in ticket's nonces
        DWORD i = ticket->nonce_count;
        if ((error->o[0] & KRB_ERROR_E_TEXT_PRESENT) &&
            error->e_text.length == sizeof(DWORD) && error->e_text.value != 0) {
            for (i = 0; i < ticket->nonce_count; i++) {
                if (memcmp(&ticket->nonces[i], error->e_text.value,
                           sizeof(DWORD)) == 0) {
                    break;
                }
            }
        }
        if (i == ticket->nonce_count) {
            status = STATUS_LOGON_FAILURE;
            goto done;
        }
        if ((error->o[0] & KRB_ERROR_E_DATA_PRESENT) &&
            error->e_data.length != 0 && error->e_data.value != 0 &&
            error->e_data.length <= sizeof(ticket->pa_data)) {
            ticket->pa_data_length = error->e_data.length;
            memcpy(ticket->pa_data, error->e_data.value, error->e_data.length);
        }
        if (code == KRB_AP_ERR_SKEW) {
            LARGE_INTEGER time;
            xo_kerb_time_to_large_integer(&time, &error->stime, error->susec);
            xo_kerb_system_time_set(time);
            xnet_keyex_clock_reset();
            xnet_settings_save_lease(TRUE, FALSE);
        }
        goto done;
    }
    {
        KrbTypedOctets key = {KERB_ETYPE_RC4_HMAC_NT,
                              sizeof(ticket->request_key), ticket->request_key};
        if (reply->o[0] & KRB_KDC_REP_PADATA_PRESENT) {
            // @hack redundant: a frame of the arena around code that leaves
            // nothing allocated in it
            xo_kerb_mark(&arena);
            KrbPaData *pa_data =
                xo_kerb_find_pa_data(PA_MACHINE_ACCOUNT, reply->padata);
            if (pa_data != 0) {
                // @bug memory: the block is stored over ticket's last one
                // without freeing it. a read that fails after this keeps its
                // block, and the AS tasks read their next reply into the same
                // ticket. where that carries the datum too, the first block
                // is lost
                ticket->machine_account = (XoMachineAccount *)heap_alloc(
                    sizeof(XoMachineAccount), MACHINE_ACCOUNT_TAG);
                if (ticket->machine_account == 0) {
                    status = STATUS_INSUFFICIENT_RESOURCES;
                    goto release;
                }
                NTSTATUS result = xo_kerb_read_pa_machine_account(
                    &arena, pa_data, &key, ticket);
                if (result != 0) {
                    // @bug logic: if decoding the datum fails with
                    // KRB_ERR_GENERIC, the reply handler returns that status
                    // without reading a ticket or session key.
                    // KRB_ERR_GENERIC is greater than 0, so the AS tasks take
                    // it for success. the machine account task then saves the
                    // unwritten machine_account field of ticket as the
                    // console's machine account
                    status = result;
                    goto release;
                }
            }
            xo_kerb_release(&arena);
        }
        xo_kerb_mark(&arena);
        ticket->ticket_length = 0;
        encoded = 0;
        if (xo_kerb_encode(&arena, &reply->ticket, KRB_PDU_TICKET,
                           &ticket->ticket_length, &encoded) != 0) {
            status = STATUS_INSUFFICIENT_RESOURCES;
            goto release;
        }
        if (ticket->ticket_length > sizeof(ticket->ticket)) {
            xo_kerb_release(&arena);
            status = STATUS_LOGON_FAILURE;
            goto done;
        }
        memcpy(ticket->ticket, encoded, ticket->ticket_length);
        xo_kerb_release(&arena);
        if (xo_kerb_decrypt_and_decode(&arena, &reply->enc_part, &key,
                                       KRB_PDU_ENC_AS_REP_PART,
                                       (void **)&part) != 0) {
            status = STATUS_LOGON_FAILURE;
            goto done;
        }
        DWORD i;
        for (i = 0; i < ticket->nonce_count; i++) {
            if (ticket->nonces[i] == part->nonce) {
                break;
            }
        }
        if (i == ticket->nonce_count ||
            part->key.type != KERB_ETYPE_RC4_HMAC_NT ||
            part->key.value.length != sizeof(ticket->session_key)) {
            status = STATUS_LOGON_FAILURE;
            goto done;
        }
        memcpy(ticket->session_key, part->key.value.value,
               sizeof(ticket->session_key));
        if (xo_kerb_name_to_string(&reply->cname, sizeof(ticket->name),
                                   ticket->name) != 0) {
            status = STATUS_LOGON_FAILURE;
            goto done;
        }
        if (strlen(reply->crealm) > sizeof(ticket->realm) - 1) {
            status = STATUS_LOGON_FAILURE;
            goto done;
        }
        lstrcpynA(ticket->realm, reply->crealm, sizeof(ticket->realm));
        xo_kerb_time_to_large_integer(&ticket->end_time, &part->endtime, 0);
        xo_kerb_time_to_large_integer(&ticket->start_time, &part->starttime, 0);
        goto done;
    }
release:
    xo_kerb_release(&arena);
done:
    return status;
}

NTSTATUS CXo::kerb_tgs_reply_read(XoAccountTicket *account_ticket,
                                  const BYTE *buffer, DWORD length,
                                  XoServiceTicket *ticket)
{
    XoKerbFrame frame;
    NTSTATUS status = STATUS_SUCCESS;
    KrbKdcRep *reply = 0;
    KrbEncKdcRepPart *part = 0;
    BYTE *encoded;
    BYTE *space = (BYTE *)_alloca(TGS_ARENA_SIZE);
    XoKerbArena arena;
    xo_kerb_arena_init(&arena, space, TGS_ARENA_SIZE, 0, 0, this);
    if (xo_kerb_decode(&arena, buffer, length, KRB_PDU_TGS_REP,
                       (void **)&reply) != 0) {
        KrbError *error = 0;
        if (xo_kerb_decode(&arena, buffer, length, KRB_PDU_ERROR,
                           (void **)&error) != 0) {
            status = STATUS_LOGON_FAILURE;
            goto done;
        }
        status = KDC_ERROR_STATUS | error->error_code;
        // an error answers this exchange if its e-text is in ticket's nonces
        DWORD i = ticket->nonce_count;
        if ((error->o[0] & KRB_ERROR_E_TEXT_PRESENT) &&
            error->e_text.length == sizeof(DWORD) && error->e_text.value != 0) {
            for (i = 0; i < ticket->nonce_count; i++) {
                if (memcmp(&ticket->nonces[i], error->e_text.value,
                           sizeof(DWORD)) == 0) {
                    break;
                }
            }
        }
        if (i == ticket->nonce_count) {
            status = STATUS_LOGON_FAILURE;
            goto done;
        }
        if (error->error_code == KRB_AP_ERR_SKEW) {
            LARGE_INTEGER time;
            xo_kerb_time_to_large_integer(&time, &error->stime, error->susec);
            xo_kerb_system_time_set(time);
            xnet_keyex_clock_reset();
            xnet_settings_save_lease(TRUE, FALSE);
        }
        goto done;
    }
    {
        KrbTypedOctets key = {KERB_ETYPE_RC4_HMAC_NT,
                              sizeof(account_ticket->session_key),
                              account_ticket->session_key};
        KrbPaData *pa_data =
            xo_kerb_find_pa_data(PA_SERVICE_REPLY, reply->padata);
        if (pa_data == 0) {
            status = STATUS_LOGON_FAILURE;
            goto done;
        }
        XoKerbServiceReply *services =
            (XoKerbServiceReply *)_alloca(sizeof(XoKerbServiceReply));
        NTSTATUS result =
            xo_kerb_read_pa_services(&arena, pa_data, &key, ticket, services);
        if (result != 0) {
            // @bug logic: if decoding the datum fails with KRB_ERR_GENERIC, the
            // reply handler returns that status without reading a ticket or
            // session key. the read leaves ticket->result unchanged.
            // KRB_ERR_GENERIC is greater than 0, so the service ticket task
            // takes the reply for success unless ticket->result already
            // indicates failure
            status = result;
            goto done;
        }
        ticket->result = services->result;
        if (services->result >= 0) {
            ticket->service_ip = services->service_ip;
            if (ticket->service_count <= XO_KERB_NORMAL_SERVICES) {
                for (DWORD i = 0; i < ticket->service_count; i++) {
                    for (DWORD j = 0; j < ticket->service_count; j++) {
                        if (ticket->service_ids.services[i] ==
                            services->services.normal[j].id) {
                            ticket->service_results.normal.results[i] =
                                services->services.normal[j].result;
                            ticket->service_results.normal.ports[i] =
                                services->services.normal[j].port;
                            break;
                        }
                    }
                }
            } else {
                for (DWORD i = 0; i < XO_KERB_NORMAL_SERVICES; i++) {
                    if (ticket->service_ids.extended.compact[i] != 0) {
                        for (DWORD j = 0; j < XO_KERB_NORMAL_SERVICES; j++) {
                            if (ticket->service_ids.extended.compact[i] ==
                                services->services.extended.compact[j].id) {
                                ticket->service_results.extended.compact[i] =
                                    services->services.extended.compact[j]
                                        .result;
                                ticket->compact_ports[i] =
                                    services->services.extended.compact[j].port;
                                break;
                            }
                        }
                    }
                }
                for (DWORD i = 0; i < XO_KERB_EXTRA_SERVICES; i++) {
                    if (ticket->service_ids.extended.extra[i] != 0) {
                        for (DWORD j = 0; j < XO_KERB_EXTRA_SERVICES; j++) {
                            if (ticket->service_ids.extended.extra[i] ==
                                services->services.extended.extra[j].id) {
                                ticket->service_results.extended.extra[i] =
                                    services->services.extended.extra[j].result;
                                ticket->extra_ports[i] =
                                    services->services.extended.extra[j].port;
                                break;
                            }
                        }
                    }
                }
            }
            for (DWORD i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
                ticket->user_flags[i] = services->user_flags[i];
                ticket->user_results[i] = services->user_results[i];
            }
            ticket->rate_limit = services->rate_limit;
        }
        frame.begin(&arena);
        ticket->ticket_length = 0;
        encoded = 0;
        if (xo_kerb_encode(&arena, &reply->ticket, KRB_PDU_TICKET,
                           &ticket->ticket_length, &encoded) != 0) {
            status = STATUS_INSUFFICIENT_RESOURCES;
            goto discard;
        }
        if (ticket->ticket_length > sizeof(ticket->ticket)) {
            frame.discard();
            status = STATUS_LOGON_FAILURE;
            goto done;
        }
        memcpy(ticket->ticket, encoded, ticket->ticket_length);
        frame.release();
        if (xo_kerb_decrypt_and_decode(&arena, &reply->enc_part, &key,
                                       KRB_PDU_ENC_TGS_REP_PART,
                                       (void **)&part) != 0) {
            status = STATUS_LOGON_FAILURE;
            goto done;
        }
        DWORD i;
        for (i = 0; i < ticket->nonce_count; i++) {
            if (ticket->nonces[i] == part->nonce) {
                break;
            }
        }
        if (i == ticket->nonce_count ||
            part->key.type != KERB_ETYPE_RC4_HMAC_NT ||
            part->key.value.length != sizeof(ticket->session_key)) {
            status = STATUS_LOGON_FAILURE;
            goto done;
        }
        memcpy(ticket->session_key, part->key.value.value,
               sizeof(ticket->session_key));
        if (xo_kerb_name_to_string(&reply->cname, sizeof(ticket->client_name),
                                   ticket->client_name) != 0) {
            status = STATUS_LOGON_FAILURE;
            goto done;
        }
        if (strlen(reply->crealm) > sizeof(ticket->client_realm) - 1) {
            status = STATUS_LOGON_FAILURE;
            goto done;
        }
        lstrcpynA(ticket->client_realm, reply->crealm,
                  sizeof(ticket->client_realm));
        xo_kerb_time_to_large_integer(&ticket->end_time, &part->endtime, 0);
        xo_kerb_time_to_large_integer(&ticket->start_time, &part->starttime, 0);
        goto done;
    }
discard:
    frame.discard();
done:
    return status;
}

// make encrypted the authenticator of name, of realm, at time, enciphered
// under key. name is text as xo_kerb_name_to_string writes it. the
// authenticator carries sequence_number, and checksum where that is not null.
// for_tgs says it goes in a TGS request, not an AP one. nothing reads
// key_type. it returns 0, or the first failure
NTSTATUS
xo_kerb_build_authenticator(XoKerbArena *arena, const KrbTypedOctets *key,
                            DWORD key_type, DWORD sequence_number,
                            const LARGE_INTEGER *time, char *name, char *realm,
                            const KrbTypedOctets *checksum, BOOLEAN for_tgs,
                            KrbEncryptedData *encrypted)
{
    KrbAuthenticator authenticator;
    encrypted->cipher.value = 0;
    memset(&authenticator, 0, sizeof(authenticator));
    authenticator.crealm = realm;
    authenticator.vno = KERBEROS_VERSION;
    NTSTATUS status =
        xo_kerb_name_from_string(arena, name, &authenticator.cname);
    if (status != 0) {
        return status;
    }
    xo_kerb_time_from_large_integer(&authenticator.ctime, &authenticator.cusec,
                                    time);
    authenticator.o[0] |= KRB_AUTHENTICATOR_SEQ_NUMBER_PRESENT;
    authenticator.seq_number = sequence_number;
    if (checksum != 0) {
        authenticator.cksum = *checksum;
        authenticator.o[0] |= KRB_AUTHENTICATOR_CKSUM_PRESENT;
    }
    DWORD length = 0;
    BYTE *encoded = 0;
    status = xo_kerb_encode(arena, &authenticator, KRB_PDU_AUTHENTICATOR,
                            &length, &encoded);
    if (status != 0) {
        return status;
    }
    status = xo_kerb_prepare_cipher(arena, encrypted, length);
    if (status == 0) {
        status = xo_kerb_encrypt(arena, encrypted, length, encoded, key_type,
                                 for_tgs ? KEY_USAGE_TGS_REQ_AUTHENTICATOR
                                         : KEY_USAGE_AP_REQ_AUTHENTICATOR,
                                 key);
    }
    return status;
}

// encode an AP request for ticket, with options, into *buffer and *length as
// xo_kerb_encode does. xo_kerb_build_authenticator makes its authenticator of
// the other arguments. it returns 0, or the first failure
NTSTATUS xo_kerb_build_ap_request(XoKerbArena *arena, char *name, char *realm,
                                  const KrbTypedOctets *key,
                                  DWORD sequence_number, LARGE_INTEGER *time,
                                  const KrbTicket *ticket, DWORD options,
                                  KrbTypedOctets *checksum, BOOLEAN for_tgs,
                                  DWORD *length, BYTE **buffer)
{
    XoKerbFrame frame;
    BOOL into_arena = *buffer == 0;
    KrbApReq request;
    memset(&request, 0, sizeof(request));
    request.pvno = KERBEROS_VERSION;
    request.msg_type = KRB_AP_REQ;
    DWORD bits = xo_kerb_flags_to_bits(options);
    request.ap_options.length = OPTIONS_BITS;
    request.ap_options.value = (BYTE *)&bits;
    request.ticket = *ticket;
    frame.begin(arena);
    NTSTATUS status = xo_kerb_build_authenticator(
        arena, key, key->type, sequence_number, time, name, realm, checksum,
        for_tgs, &request.authenticator);
    if (status != 0) {
        goto failed;
    }
    status = xo_kerb_encode(arena, &request, KRB_PDU_AP_REQ, length, buffer);
    if (status != 0) {
        goto failed;
    }
    if (into_arena) {
        DWORD size = *length;
        BYTE *temporary =
            arena->scratch_size >= size ? 0 : (BYTE *)_alloca(size);
        frame.keep(buffer, size,
                   xo_kerb_save_bytes(arena, buffer, size, temporary));
    }
    frame.release();
    goto done;
failed:
    frame.discard();
done:
    return status;
}

NTSTATUS CXo::kerb_tgs_request_build(XoAccountTicket *account_ticket,
                                     BYTE *buffer, DWORD *length,
                                     XoServiceTicket *ticket)
{
    KrbTypedOctets checksum;
    KrbTypedOctets key;
    XoKerbFrame frame;
    NTSTATUS status = STATUS_SUCCESS;
    KrbTicket *decoded = 0;
    XoKerbArena arena;
    BYTE *space = (BYTE *)_alloca(TGS_ARENA_SIZE);

    xo_kerb_arena_init(&arena, space, TGS_ARENA_SIZE, buffer, *length, this);
    KrbPaDataList authentication;
    memset(&authentication, 0, sizeof(authentication));
    // @hack redundant: checksum, which xo_kerb_body_checksum zeroes first
    memset(&checksum, 0, sizeof(checksum));
    KrbKdcReq request;
    memset(&request, 0, sizeof(request));
    memcpy(ticket->request_realm, account_ticket->request_realm,
           sizeof(ticket->request_realm));
    xo_kerb_time_from_large_integer(&request.req_body.till, 0,
                                    &xo_kerb_max_time);
    // @hack redundant: rtime set, which the encoder leaves out without
    // KRB_KDC_REQ_BODY_RTIME_PRESENT
    xo_kerb_time_from_large_integer(&request.req_body.rtime, 0,
                                    &xo_kerb_max_time);
    XNetRandom((BYTE *)&request.req_body.nonce, sizeof(request.req_body.nonce));
    request.req_body.etype = &xo_kerb_encryption_types;
    DWORD options;
    DWORD service;
    if (ticket->service_count <= XO_KERB_NORMAL_SERVICES) {
        service = ticket->service_ids.services[0];
    } else if (ticket->service_ids.extended.compact[0] != 0) {
        service = ticket->service_ids.extended.compact[0];
    } else {
        service = ticket->service_ids.extended.extra[0];
    }
    char instance[16];
    if (xo_snprintf(instance, sizeof(instance), SERVICE_INSTANCE_FORMAT_TEXT,
                    service) < 0) {
        goto failed;
    }
    if (xo_kerb_build_name(&arena, &request.req_body.sname, KRB_NT_SRV_INST,
                           SERVICE_NAME_TEXT, instance) != 0) {
        goto failed;
    }
    request.req_body.o[0] |= KRB_KDC_REQ_BODY_SNAME_PRESENT;
    options = xo_kerb_flags_to_bits(KDC_OPT_CANONICALIZE);
    request.req_body.kdc_options.length = OPTIONS_BITS;
    request.req_body.kdc_options.value = (BYTE *)&options;
    request.req_body.realm = ticket->request_realm;
    key.type = KERB_ETYPE_RC4_HMAC_NT;
    key.value.length = sizeof(account_ticket->session_key);
    key.value.value = account_ticket->session_key;
    frame.begin(&arena);
    status = xo_kerb_body_checksum(&arena, &request.req_body, &checksum);
    if (status < 0) {
        goto checksum_failed;
    }
    if (xo_kerb_decode(&arena, account_ticket->ticket,
                       account_ticket->ticket_length, KRB_PDU_TICKET,
                       (void **)&decoded) != 0) {
        status = STATUS_INSUFFICIENT_RESOURCES;
        goto decode_failed;
    }
    xo_kerb_unique_time(&ticket->times[ticket->nonce_count]);
    if (xo_kerb_build_ap_request(
            &arena, account_ticket->name, account_ticket->realm, &key,
            request.req_body.nonce, &ticket->times[ticket->nonce_count],
            decoded, 0, &checksum, TRUE, &authentication.value.value.length,
            &authentication.value.value.value) != 0) {
        status = STATUS_INSUFFICIENT_RESOURCES;
        frame.discard();
        goto done;
    }
    {
        BYTE *temporary;
        if (arena.scratch_size >= authentication.value.value.length) {
            temporary = 0;
        } else {
            temporary = (BYTE *)_alloca(authentication.value.value.length);
        }
        DWORD size = authentication.value.value.length;
        frame.keep(&authentication.value.value.value, size,
                   xo_kerb_save_bytes(&arena, &authentication.value.value.value,
                                      size, temporary));
    }
    frame.release();
    authentication.next = 0;
    request.o[0] |= KRB_KDC_REQ_PADATA_PRESENT;
    request.padata = &authentication;
    authentication.value.type = PA_TGS_REQ;
    status = xo_kerb_add_pac_request(&arena, FALSE, &request.padata);
    if (status < 0) {
        goto done;
    }
    status = xo_kerb_add_pa_client_version(&arena, &key, request.req_body.nonce,
                                           &request.padata);
    if (status < 0) {
        goto done;
    }
    if (xo_kerb_add_pa_services(&arena, &key, account_ticket,
                                request.req_body.nonce, ticket,
                                &request.padata) < 0) {
        goto failed;
    }
    XoAsn1OctetString output;
    output.length = *length;
    output.value = buffer;
    request.pvno = KERBEROS_VERSION;
    request.msg_type = KRB_TGS_REQ;
    if (xo_kerb_encode(&arena, &request, KRB_PDU_TGS_REQ, &output.length,
                       &output.value) != 0) {
        goto failed;
    }
    *length = output.length;
    ticket->nonces[ticket->nonce_count++] = request.req_body.nonce;
    status = STATUS_SUCCESS;
    goto done;
failed:
    status = STATUS_INSUFFICIENT_RESOURCES;
    goto done;
checksum_failed:
    frame.discard();
    goto done;
decode_failed:
    frame.discard();
done:
    return status;
}

NTSTATUS CXo::kerb_ap_request_build(XoServiceTicket *ticket,
                                    LARGE_INTEGER *time, BYTE *checksum,
                                    DWORD checksum_length, BYTE *buffer,
                                    DWORD *length)
{
    NTSTATUS status = STATUS_SUCCESS;
    KrbTicket *decoded = 0;
    BYTE *space = (BYTE *)_alloca(ARENA_SIZE);
    // @hack spelling: use break to leave a do while (0) loop instead of
    // returning directly
    do {
        XoKerbArena arena;
        xo_kerb_arena_init(&arena, space, ARENA_SIZE, buffer, *length, this);
        xo_kerb_unique_time(time);
        KrbTypedOctets key = {KERB_ETYPE_RC4_HMAC_NT,
                              sizeof(ticket->session_key), ticket->session_key};
        if (xo_kerb_decode(&arena, ticket->ticket, ticket->ticket_length,
                           KRB_PDU_TICKET, (void **)&decoded) != 0) {
            status = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }
        KrbTypedOctets xnet_checksum;
        // @hack redundant: xnet_checksum zeroed, which the stores below fill
        memset(&xnet_checksum, 0, sizeof(xnet_checksum));
        xnet_checksum.type = XNET_AP_TYPE;
        xnet_checksum.value.value = checksum;
        xnet_checksum.value.length = checksum_length;
        DWORD size = *length;
        BYTE *request = buffer;
        if (xo_kerb_build_ap_request(
                &arena, ticket->client_name, ticket->client_realm, &key, 0,
                time, decoded, AP_OPTS_MUTUAL_REQUIRED, &xnet_checksum, FALSE,
                &size, &request) != 0) {
            status = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }
        *length = size;
    } while (0);
    return status;
}
