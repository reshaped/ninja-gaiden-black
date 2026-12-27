// the ASN.1 coders for Kerberos messages. a module holds the encode and decode
// functions for each kind of value. each encoder or decoder works on one buffer
// with the functions of one module
#ifndef XONLINE_ASN1_H
#define XONLINE_ASN1_H

#include <windef.h>

#define ASN1_THIS_VERSION 0x10000 // the version for ASN1_CreateModule

// the encoding rules, as bits of a module's rule. a rule with any packed bit
// is packed. by the basic rules, a constructed value has its length before it
// or two zeros after it. the rule picks the one an encode writes, and a decode
// takes either
#define ASN1_PER_RULE 0x3 // any of the packed rules
#define ASN1_BER_RULE 0x700 // any of the basic rules
#define ASN1_BER_RULE_CER 0x200 // an encode writes the two zeros
#define ASN1_BER_RULE_DER 0x400 // an encode writes the length

// the flags of an encode or a decode. a call with none of them starts over at
// the start of the coder's buffer. a module's flags can hold ASN1_FLAG_APPEND
// and ASN1_FLAG_ALLOCATE for every call
#define ASN1_FLAG_APPEND 0x1 // go on from where the last call ended
#define ASN1_FLAG_REWIND 0x4 // start over, even with ASN1_FLAG_APPEND
#define ASN1_FLAG_SET_BUFFER 0x8 // take the call's buffer
#define ASN1_FLAG_ALLOCATE 0x10 // encode into a new buffer of the heap's
#define ASN1FLAGS_NOASSERT 0x1000 // a module's flag, which nothing tests

// how a call went: an error is below 0, and a warning above
#define ASN1_SUCCESS 0
#define ASN1_ERR_EOD (-1002) // the data ended inside a value
// the data breaks the rules, or a module's function failed and set no error
#define ASN1_ERR_CORRUPT (-1003)
#define ASN1_ERR_LARGE (-1004) // a value, buffer or depth past its limit
#define ASN1_ERR_MEMORY (-1006) // the heap has no room
#define ASN1_ERR_OVERFLOW (-1007) // the caller's buffer is too small
#define ASN1_ERR_BADPDU (-1008) // the module can't code the kind
#define ASN1_ERR_BADARGS (-1009)
#define ASN1_ERR_BADTAG (-1011) // a tag not expected, or too long
#define ASN1_ERR_RULE (-1013) // the rule is neither packed nor basic
#define ASN1_WRN_NOEOD 1002 // a decode left data unread

// the coders take a tag with its class in the top 2 bits and its number
// in the low 29. the bit between marks a constructed value
#define ASN1_TAG_CONSTRUCTED 0x20000000

// the universal tags of ASN.1's own types
#define BOOLEAN_TAG 0x1
#define INTEGER_TAG 0x2
#define BIT_STRING_TAG 0x3
#define OCTET_STRING_TAG 0x4
#define SEQUENCE_TAG 0x10
#define GENERALIZED_TIME_TAG 0x18
#define GENERAL_STRING_TAG 0x1b

// the block from base to end that coders allocate from, upward from next.
// no coder gives memory back
typedef struct XoAsn1Heap {
    BYTE *base;
    BYTE *end;
    BYTE *next;
} XoAsn1Heap;

typedef struct XoAsn1Encoder XoAsn1Encoder;
typedef struct XoAsn1Decoder XoAsn1Decoder;

// an encoder and a decoder as a module's functions take them
typedef XoAsn1Encoder *ASN1encoding_t;
typedef XoAsn1Decoder *ASN1decoding_t;

// a module's arrays hold its functions as XoAsn1Function. each is really one
// of the four types below, by the module's rule and by whether it encodes or
// decodes. it returns 0 for a failure. tag replaces the value's default tag,
// unless it is 0
typedef int(__stdcall *XoAsn1Function)(void);
typedef int(__stdcall *XoAsn1BerEncodeFunction)(XoAsn1Encoder *encoder,
                                                DWORD tag, void *value);
typedef int(__stdcall *XoAsn1PerEncodeFunction)(XoAsn1Encoder *encoder,
                                                void *value);
typedef int(__stdcall *XoAsn1BerDecodeFunction)(XoAsn1Decoder *decoder,
                                                DWORD tag, void *value);
typedef int(__stdcall *XoAsn1PerDecodeFunction)(XoAsn1Decoder *decoder,
                                                void *value);
typedef void(__stdcall *XoAsn1FreeFunction)(void *value);

// a module of count kinds of value. each array has an entry for each kind
typedef struct XoAsn1Module {
    DWORD name;
    DWORD rule; // ASN1_PER_RULE or ASN1_BER_RULE bits
    DWORD flags; // the flags its coders start with
    DWORD count;
    // an entry is null where a value has nothing to free
    const XoAsn1FreeFunction *free_functions;
    const DWORD *sizes; // the bytes of a decoded value
    const XoAsn1Function *encoders;
    const XoAsn1Function *decoders;
} XoAsn1Module;

struct XoAsn1Encoder {
    XoAsn1Heap *heap;
    DWORD signature; // the bytes ENCD
    DWORD version;
    XoAsn1Module *module;
    BYTE *buffer;
    DWORD size;
    DWORD length; // the bytes written, set as an encode succeeds
    int error; // ASN1_SUCCESS or an ASN1_ERR_ error
    DWORD bit; // the bits used of the byte at position
    BYTE *position; // the next byte to code
    // the bytes skipped at an allocated buffer's start. nothing sets it
    DWORD header_size;
    DWORD rule;
    DWORD flags; // ASN1_FLAG_ bits
    XoAsn1Encoder *parent; // the encoder it was made inside, or itself
    XoAsn1Encoder *child; // the last made inside it, null once one closes
};

// its fields are as an encoder's
struct XoAsn1Decoder {
    XoAsn1Heap *heap;
    DWORD signature; // the bytes DECD
    DWORD version;
    XoAsn1Module *module;
    BYTE *buffer;
    DWORD size;
    DWORD length; // the bytes read, set as a decode succeeds
    int error; // ASN1_SUCCESS, ASN1_WRN_NOEOD or an ASN1_ERR_ error
    DWORD bit;
    BYTE *position;
    DWORD rule;
    DWORD flags;
    XoAsn1Decoder *parent;
    XoAsn1Decoder *child;
    DWORD depth; // the decoders it lies inside
    BOOL use_block; // allocate from block, not heap. nothing sets it
    // nothing sets these two, so ASN1_Decode always clears use_block
    BYTE *unk_40;
    DWORD unk_44;
    BYTE *block;
    DWORD block_left; // bytes
    DWORD allocated; // the bytes this decode allocated. nothing reads it
};

// length bits, from the top bit of value[0]
typedef struct XoAsn1BitString {
    DWORD length;
    BYTE *value;
} XoAsn1BitString;

typedef struct XoAsn1OctetString {
    DWORD length; // bytes
    BYTE *value;
} XoAsn1OctetString;

// length characters. a decoded string has a zero after them, or a null value
// where it is empty
typedef struct XoAsn1CharString {
    DWORD length;
    char *value;
} XoAsn1CharString;

typedef struct XoAsn1GeneralizedTime {
    WORD year;
    BYTE month;
    BYTE day;
    BYTE hour;
    BYTE minute;
    BYTE second;
    WORD millisecond;
    BYTE universal; // nonzero for a time in UTC
    short difference; // the minutes a time not in UTC is ahead of it
} XoAsn1GeneralizedTime;

#ifdef __cplusplus
extern "C" {
#endif

// fill module and return it. the arrays must outlast it. version is ignored
XoAsn1Module *__stdcall ASN1_CreateModule(
    XoAsn1Module *module, DWORD version, DWORD rule, DWORD flags, DWORD count,
    const XoAsn1Function *encoders, const XoAsn1Function *decoders,
    const XoAsn1FreeFunction *free_functions, const DWORD *sizes, DWORD name);

// make a coder of module's values in heap, and put it in *result. a coder
// for contents inside another's takes that one as parent, and follows its
// rule. each returns ASN1_SUCCESS or an error. *result holds a coder only
// after ASN1_SUCCESS

// a null buffer or a size of 0 has the encoder allocate its own. by a shipped
// bug, a string of 255 bytes or more can be written past that buffer's end
int __stdcall ASN1_CreateEncoder(XoAsn1Heap *heap, XoAsn1Module *module,
                                 XoAsn1Encoder **result, BYTE *buffer,
                                 DWORD size, XoAsn1Encoder *parent);
// a decoder made with a null buffer needs one from ASN1_Decode
int __stdcall ASN1_CreateDecoder(XoAsn1Heap *heap, XoAsn1Module *module,
                                 XoAsn1Decoder **result, BYTE *buffer,
                                 DWORD size, XoAsn1Decoder *parent);

// detach a coder from its parent, freeing nothing. a null coder is ignored
void __stdcall ASN1_CloseEncoder(XoAsn1Encoder *encoder);
void __stdcall ASN1_CloseDecoder(XoAsn1Decoder *decoder);

// encode value. kind is its index in the module's arrays, and flags are
// ASN1_FLAG_ bits. only ASN1_FLAG_SET_BUFFER reads buffer and size. it
// returns ASN1_SUCCESS, with encoder->length bytes at encoder->buffer, or an
// error
int __stdcall ASN1_Encode(XoAsn1Encoder *encoder, void *value, DWORD kind,
                          DWORD flags, BYTE *buffer, DWORD size);
// decode a value of kind into the decoder's heap, and point *value at it.
// its octet strings can point into the buffer, which must then outlast it.
// flags, buffer and size are as ASN1_Encode takes them. it returns
// ASN1_SUCCESS, ASN1_WRN_NOEOD where data is left, or an error, which leaves
// *value null
int __stdcall ASN1_Decode(XoAsn1Decoder *decoder, void **value, DWORD kind,
                          DWORD flags, BYTE *buffer, DWORD size);

// the basic rules' coders of one value each, for a module's functions. each
// returns TRUE, or FALSE for a failure. the module's function should then
// return 0, and ASN1_Encode or ASN1_Decode returns the error

// begin a constructed value of tag. ASN1BEREncEndOfContents ends it by *mark
BOOL __stdcall ASN1BEREncExplicitTag(XoAsn1Encoder *encoder, DWORD tag,
                                     DWORD *mark);
BOOL __stdcall ASN1BEREncEndOfContents(XoAsn1Encoder *encoder, DWORD mark);
BOOL __stdcall ASN1BEREncBool(XoAsn1Encoder *encoder, DWORD tag,
                              unsigned char value);
BOOL __stdcall ASN1BEREncS32(XoAsn1Encoder *encoder, DWORD tag, long value);
BOOL __stdcall ASN1BEREncU32(XoAsn1Encoder *encoder, DWORD tag, DWORD value);
BOOL __stdcall ASN1BEREncOctetString(XoAsn1Encoder *encoder, DWORD tag,
                                     DWORD length, const void *value);
// count bits of value, from the top bit of its first byte
BOOL __stdcall ASN1BEREncBitString(XoAsn1Encoder *encoder, DWORD tag,
                                   DWORD count, const BYTE *value);
BOOL __stdcall ASN1BEREncGeneralizedTime(XoAsn1Encoder *encoder, DWORD tag,
                                         const XoAsn1GeneralizedTime *time);

// begin a constructed value of tag. its contents are read with *inner until
// ASN1BERDecNotEndOfContents returns FALSE for *end. a null inner has them
// read with decoder itself
BOOL __stdcall ASN1BERDecExplicitTag(XoAsn1Decoder *decoder, DWORD tag,
                                     XoAsn1Decoder **inner, BYTE **end);
// end the value that ASN1BERDecExplicitTag began, and close inner. it fails
// where contents are left, or where the data ran out inside them
BOOL __stdcall ASN1BERDecEndOfContents(XoAsn1Decoder *decoder,
                                       XoAsn1Decoder *inner, BYTE *end);
// return whether contents are left before end. FALSE can also mean that the
// data ran out, so ASN1BERDecEndOfContents must follow
BOOL __stdcall ASN1BERDecNotEndOfContents(XoAsn1Decoder *decoder, BYTE *end);
// read the next tag into *tag, without ASN1_TAG_CONSTRUCTED, and leave the
// decoder at it. a failure leaves *tag 0, so a caller can take an optional
// value as absent. by a shipped bug, a long tag that the data's end cuts off
// leaves the decoder at that end, with no error set
BOOL __stdcall ASN1BERDecPeekTag(XoAsn1Decoder *decoder, DWORD *tag);
BOOL __stdcall ASN1BERDecS32Val(XoAsn1Decoder *decoder, DWORD tag, long *value);
BOOL __stdcall ASN1BERDecU32Val(XoAsn1Decoder *decoder, DWORD tag,
                                DWORD *value);
// the strings are read into the decoder's heap, but an octet string in one
// part is left in the buffer. an empty string gives a null value
BOOL __stdcall ASN1BERDecOctetString(XoAsn1Decoder *decoder, DWORD tag,
                                     XoAsn1OctetString *value);
BOOL __stdcall ASN1BERDecBitString(XoAsn1Decoder *decoder, DWORD tag,
                                   XoAsn1BitString *value);
BOOL __stdcall ASN1BERDecCharString(XoAsn1Decoder *decoder, DWORD tag,
                                    XoAsn1CharString *value);
// read a string into *value, with a zero after it. a string made of parts
// gives null where every part is empty
BOOL __stdcall ASN1BERDecZeroCharString(XoAsn1Decoder *decoder, DWORD tag,
                                        char **value);
BOOL __stdcall ASN1BERDecGeneralizedTime(XoAsn1Decoder *decoder, DWORD tag,
                                         XoAsn1GeneralizedTime *time);

// return size bytes of the decoder's heap. where it has no room, it returns
// null and sets ASN1_ERR_MEMORY
void *__stdcall ASN1DecAlloc(XoAsn1Decoder *decoder, DWORD size);

#ifdef __cplusplus
}
#endif

#endif
