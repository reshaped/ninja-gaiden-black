// ASN.1 runtime: modules, encoders and decoders, the memory they allocate, and
// coders for ASN.1 types under the basic rules. for the packed rules, this file
// holds only the end of a coding

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windef.h>
#include <winnt.h>
#include "xonline/asn1.h"
#include "xonline/section.h"
#include "xonline/msasn1/text.inc"
#include "xonline/msasn1/values.inc"

#define ASN1_ALIGN(size) (((size) + 3) & ~3)

// the bits of a tag's first byte
#define TAG_CLASS 0xc0
#define TAG_CONSTRUCTED 0x20
#define TAG_LONG 0x1f // the number, or this for one in the bytes after

// the bits of each byte after it, holding the number's next 7 from the top
#define MORE_BYTES 0x80
#define NUMBER_BITS 0x7f

// a coder's tag: the first byte's top 3 bits, moved up, over the number
#define TAG_SHIFT 24
#define TAG_NUMBER 0x1fffffff

// a length's first byte is the length itself, below LENGTH_LONG, or
// LENGTH_LONG plus the count of the bytes after it that hold the length
#define LENGTH_LONG 0x80
#define LENGTH_INDEFINITE 0x80 // two zeros end the contents
#define LENGTH_BYTES_MOST 4

#define MINUTES_PER_HOUR 60

// the greatest depth of a parent that ASN1_CreateDecoder takes
DWORD asn1_max_depth = ASN1_MAX_DEPTH_INITIAL;

// the largest buffer, in bytes, that ASN1_CreateDecoder and ASN1_Decode take
DWORD asn1_max_size = ASN1_MAX_SIZE_INITIAL;

// the masks of a byte's top bits, by how many
extern const BYTE asn1_top_bits[9] = {
#include "xonline/msasn1/asn1_top_bits.inc"
};

// the same, for the bits a bit string uses of its last byte
extern const BYTE asn1_last_byte_masks[8] = {
#include "xonline/msasn1/asn1_last_byte_masks.inc"
};

// the bits above a signed integer of each count of bytes from 1, which a
// negative one sets
extern const DWORD asn1_sign_bits[4] = {
#include "xonline/msasn1/asn1_sign_bits.inc"
};

// the least tag number that takes each count of bytes from 2, the tag's first
// byte among them
#define TAG_LIMIT_COUNT 5
extern const DWORD asn1_tag_limits[TAG_LIMIT_COUNT] = {
#include "xonline/msasn1/asn1_tag_limits.inc"
};

// the least length that takes each count of bytes from 2
#define LENGTH_LIMIT_COUNT 4
extern const DWORD asn1_length_limits[LENGTH_LIMIT_COUNT] = {
#include "xonline/msasn1/asn1_length_limits.inc"
};

// the least unsigned integer that takes each count of bytes from 2. one with
// its top bit set takes a zero byte before it
#define UNSIGNED_LIMIT_COUNT 4
extern const DWORD asn1_unsigned_limits[UNSIGNED_LIMIT_COUNT] = {
#include "xonline/msasn1/asn1_unsigned_limits.inc"
};

// the masks of a byte's bottom bits, by how many
extern const BYTE asn1_bottom_bits[9] = {
#include "xonline/msasn1/asn1_bottom_bits.inc"
};

// nothing in the game reads these three: the masks of a byte without its top
// bits, and of a DWORD without its bottom bits, by how many, and the count of
// the bits set in each byte
extern const BYTE asn1_bits_below_top[9] = {
#include "xonline/msasn1/asn1_bits_below_top.inc"
};

extern const DWORD asn1_bits_above_bottom[33] = {
#include "xonline/msasn1/asn1_bits_above_bottom.inc"
};

extern const BYTE asn1_bit_counts[256] = {
#include "xonline/msasn1/asn1_bit_counts.inc"
};

// return a block of size bytes rounded up to 4, or null if heap has no room
// @hack spelling: next advances before the bounds test and moves back if the
// block does not fit. testing before the advance needs no restore
__forceinline BYTE *asn1_heap_alloc(XoAsn1Heap *heap, DWORD size)
{
    BYTE *block = heap->next;
    heap->next += ASN1_ALIGN(size);
    if (heap->next > heap->end) {
        heap->next = block;
        block = 0;
    }
    return block;
}

// return asn1_heap_alloc's block, with size bytes copied from old. where old
// is shorter, the rest is what follows it in the heap
__forceinline BYTE *asn1_heap_copy(XoAsn1Heap *heap, const void *old,
                                   DWORD size)
{
    BYTE *block = heap->next;
    size = ASN1_ALIGN(size);
    heap->next += size;
    if (heap->next > heap->end) {
        heap->next = block;
        block = 0;
    } else {
        memcpy(block, old, size);
    }
    return block;
}

// grow old from old_size to new_size bytes. return old, or a larger copy if old
// is not the last block in heap. return null if heap has no room
// @hack spelling: the resize moves next before checking space and restores it
// on failure. checking first leaves next untouched when the block does not fit
__forceinline BYTE *asn1_heap_realloc(XoAsn1Heap *heap, BYTE *old,
                                      DWORD old_size, DWORD new_size)
{
    old_size = ASN1_ALIGN(old_size);
    if (heap->next == old + old_size) {
        BYTE *next = heap->next;
        heap->next = next + (ASN1_ALIGN(new_size) - old_size);
        if (heap->next > heap->end) {
            heap->next = next;
            return 0;
        }
        return old;
    }
    return asn1_heap_copy(heap, old, new_size);
}

extern "C" {

void asn1_decoder_align(XoAsn1Decoder *decoder)
{
    if (decoder->bit != 0) {
        decoder->bit = 0;
        decoder->position++;
    }
}

void asn1_encoder_align(XoAsn1Encoder *encoder)
{
    if (encoder->bit != 0) {
        encoder->position++;
        encoder->bit = 0;
    }
}

void ASN1_CloseEncoder(XoAsn1Encoder *encoder)
{
    if (encoder != 0 && encoder != encoder->parent) {
        encoder->parent->child = 0;
    }
}

void ASN1_CloseEncoder2(XoAsn1Encoder *encoder)
{
    if (encoder != 0) {
        ASN1_CloseEncoder(encoder);
    }
}

void ASN1_CloseDecoder(XoAsn1Decoder *decoder)
{
    if (decoder != 0 && decoder != decoder->parent) {
        decoder->parent->child = 0;
    }
}

// free what value holds, decoded as kind, where the module has a function
void ASN1_FreeDecoded(XoAsn1Decoder *decoder, void *value, DWORD kind)
{
    // @hack redundant: kind != -1, which the test of module->count covers
    if (decoder != 0 && value != 0 && kind != -1) {
        XoAsn1Module *module = decoder->module;
        if (kind < module->count) {
            XoAsn1FreeFunction free_value = module->free_functions[kind];
            if (free_value != 0) {
                free_value(value);
            }
        }
    }
}

XoAsn1Module *ASN1_CreateModule(XoAsn1Module *module, DWORD version, DWORD rule,
                                DWORD flags, DWORD count,
                                const XoAsn1Function *encoders,
                                const XoAsn1Function *decoders,
                                const XoAsn1FreeFunction *free_functions,
                                const DWORD *sizes, DWORD name)
{
    module->name = name;
    module->rule = rule;
    module->flags = flags;
    module->count = count;
    module->free_functions = free_functions;
    module->sizes = sizes;
    if (rule & ASN1_PER_RULE) {
        module->encoders = encoders;
        module->decoders = decoders;
    } else if (rule & ASN1_BER_RULE) {
        module->encoders = encoders;
        module->decoders = decoders;
    }
    return module;
}

// return how many bytes value takes. limits[i] is the least that takes i + 2
DWORD asn1_count_bytes(DWORD value, const DWORD *limits, DWORD count)
{
    for (DWORD i = 0; i < count; i++) {
        if (value < limits[i]) {
            return i + 1;
        }
    }
    return count + 1;
}

// write length in the count bytes it takes by asn1_length_limits. the caller
// has made the room
void asn1_encoder_put_length(XoAsn1Encoder *encoder, DWORD length, DWORD count)
{
    if (count > 1) {
        *encoder->position++ = (BYTE)(LENGTH_LONG + count - 1);
    }
    switch (count) {
    case 5:
        *encoder->position++ = (BYTE)(length >> 24);
    case 4:
        *encoder->position++ = (BYTE)(length >> 16);
    case 3:
        *encoder->position++ = (BYTE)(length >> 8);
    }
    *encoder->position++ = (BYTE)length;
}

// copy count bits, from source_bit bits past the top of *source to
// destination_bit bits past the top of *destination. the bits it fills in the
// first byte must be clear
void asn1_copy_bits(BYTE *destination, DWORD destination_bit,
                    const BYTE *source, DWORD source_bit, DWORD count)
{
    if (count == 0) {
        return;
    }
    if (destination_bit >= 8) {
        destination += destination_bit >> 3;
        destination_bit &= 7;
    }
    if (source_bit >= 8) {
        source += source_bit >> 3;
        source_bit &= 7;
    }
    if (destination_bit != 0) {
        DWORD free_bits = 8 - destination_bit;
        if (count >= free_bits) {
            if (source_bit < destination_bit) {
                *destination++ |= (*source >> (destination_bit - source_bit)) &
                                  asn1_bottom_bits[free_bits];
                count -= free_bits;
                source_bit += free_bits;
            } else if (source_bit == destination_bit) {
                *destination++ |= *source++ & asn1_bottom_bits[free_bits];
                count -= free_bits;
                source_bit = 0;
            } else {
                *destination++ |=
                    ((*source & asn1_bottom_bits[8 - source_bit])
                     << (source_bit - destination_bit)) |
                    (source[1] >> (8 - source_bit + destination_bit));
                source++;
                count -= free_bits;
                source_bit -= destination_bit;
            }
        } else {
            if (source_bit <= destination_bit) {
                *destination |= ((*source >> (8 - count - source_bit)) &
                                 asn1_bottom_bits[count])
                                << (free_bits - count);
            } else {
                // @bug logic: where count is less than 8 - source_bit, the bits
                // past count are copied too. the one caller passes a source_bit
                // of 0, and never gets here
                *destination |= (*source & asn1_bottom_bits[8 - source_bit])
                                << (source_bit - destination_bit);
                if (count > 8 - source_bit) {
                    *destination |= (source[1] >> (16 - count - source_bit))
                                    << (free_bits - count);
                }
            }
            return;
        }
    }
    if (count >= 8) {
        if (source_bit == 0) {
            DWORD bytes = count >> 3;
            memcpy(destination, source, bytes);
            destination += bytes;
            source += bytes;
            count &= 7;
        } else {
            DWORD shift = 8 - source_bit;
            do {
                count -= 8;
                *destination++ = (*source << source_bit) | (source[1] >> shift);
                source++;
            } while (count >= 8);
        }
    }
    if (count != 0) {
        *destination = (*source << source_bit) & asn1_top_bits[count];
        if (source_bit + count > 8) {
            *destination |=
                (source[1] & asn1_top_bits[source_bit + count - 8]) >>
                (8 - source_bit);
        }
    }
}

int asn1_string_length(const char *text)
{
    if (text == 0) {
        return 0;
    }
    return strlen(text);
}

// set error in encoder and in each that it lies inside, and return error
int ASN1EncSetError(XoAsn1Encoder *encoder, int error)
{
    while (encoder != 0) {
        encoder->error = error;
        if (encoder == encoder->parent) {
            break;
        }
        encoder = encoder->parent;
    }
    return error;
}

int ASN1DecSetError(XoAsn1Decoder *decoder, int error)
{
    while (decoder != 0) {
        decoder->error = error;
        if (decoder == decoder->parent) {
            break;
        }
        decoder = decoder->parent;
    }
    return error;
}

BOOL asn1_is_digit(char c)
{
    return c >= '0' && c <= '9';
}

// return the number that the first count characters of text make, or those
// before its end. nothing checks that they are digits
int asn1_parse_digits(const char *text, DWORD count)
{
    int value = 0;
    // @hack redundant: p copies text before the walk. the loop can advance
    // text itself
    const char *p = text;
    while (count-- != 0) {
        if (*p == 0) {
            break;
        }
        value = value * 10 + *p - '0';
        p++;
    }
    return value;
}

// the characters of the date and the time to the second
#define DATE_TIME_LENGTH 14

// write time into text as generalized time, using only the digits needed for
// the second fraction and zone difference. return FALSE if text or time is null
BOOL asn1_format_generalized_time(char *text, const XoAsn1GeneralizedTime *time)
{
    if (text == 0 || time == 0) {
        return FALSE;
    }
    sprintf(text, DATE_TIME_FORMAT_TEXT, time->year, time->month, time->day,
            time->hour, time->minute, time->second);
    if (time->millisecond != 0) {
        if (time->millisecond % 100 == 0) {
            sprintf(text + DATE_TIME_LENGTH, TENTHS_FORMAT_TEXT,
                    time->millisecond / 100);
        } else if (time->millisecond % 10 == 0) {
            sprintf(text + DATE_TIME_LENGTH, HUNDREDTHS_FORMAT_TEXT,
                    time->millisecond / 10);
        } else {
            sprintf(text + DATE_TIME_LENGTH, MILLISECONDS_FORMAT_TEXT,
                    time->millisecond);
        }
    }
    if (time->universal) {
        strcpy(text + asn1_string_length(text), "Z");
    } else if (time->difference > 0) {
        if (time->difference % MINUTES_PER_HOUR != 0) {
            sprintf(text + asn1_string_length(text),
                    AHEAD_HOURS_MINUTES_FORMAT_TEXT,
                    time->difference / MINUTES_PER_HOUR * 100 +
                        time->difference % MINUTES_PER_HOUR);
        } else {
            sprintf(text + asn1_string_length(text), AHEAD_HOURS_FORMAT_TEXT,
                    time->difference / MINUTES_PER_HOUR);
        }
    } else if (time->difference < 0) {
        if (time->difference % MINUTES_PER_HOUR != 0) {
            sprintf(text + asn1_string_length(text),
                    BEHIND_HOURS_MINUTES_FORMAT_TEXT,
                    -(time->difference / MINUTES_PER_HOUR * 100 +
                      time->difference % MINUTES_PER_HOUR));
        } else {
            sprintf(text + asn1_string_length(text), BEHIND_HOURS_FORMAT_TEXT,
                    time->difference / -MINUTES_PER_HOUR);
        }
    }
    return TRUE;
}

// return the fraction whose digits text begins with, in parts of scale, a
// power of 10. finer digits are dropped. *end gets where the digits end
DWORD __fastcall asn1_parse_fraction(const char *text, DWORD scale,
                                     const char **end)
{
    DWORD value = 0;
    while (asn1_is_digit(*text)) {
        if (scale != 1) {
            scale /= 10;
            value = value * 10 + *text - '0';
        }
        text++;
    }
    *end = text;
    return value * scale;
}

#define SECONDS_PER_MINUTE 60
#define MILLISECONDS_PER_SECOND 1000
// the characters of the date and the hour, which every time has
#define DATE_HOUR_LENGTH 10
// the parts a fraction of an hour and of a minute are read in
#define HOUR_PARTS 10000000
#define MINUTE_PARTS 100000
// a zone's hours and minutes are read as a fraction of ZONE_PARTS, so that
// its hours alone take the top two of its four digits
#define ZONE_PARTS 10000

// read a generalized time's text into time. it returns FALSE for a text
// shorter than the date and hour, or with more after its zone. nothing checks
// that the date and time are digits
BOOL asn1_parse_generalized_time(XoAsn1GeneralizedTime *time, const char *text)
{
    if (time == 0 || text == 0) {
        return FALSE;
    }
    // @hack spelling: zero the fields out of declaration order
    DWORD difference = 0;
    DWORD universal = 0;
    DWORD minute = 0;
    DWORD second = 0;
    DWORD millisecond = 0;
    if (asn1_string_length(text) < DATE_HOUR_LENGTH) {
        return FALSE;
    }
    DWORD year = asn1_parse_digits(text, 4);
    DWORD month = asn1_parse_digits(text + 4, 2);
    DWORD day = asn1_parse_digits(text + 6, 2);
    DWORD hour = asn1_parse_digits(text + 8, 2);
    const char *p = text + DATE_HOUR_LENGTH;
    if (*p == '.' || *p == ',') {
        DWORD fraction =
            asn1_parse_fraction(p + 1, HOUR_PARTS, &p) * MINUTES_PER_HOUR;
        minute = fraction / HOUR_PARTS;
        fraction = fraction % HOUR_PARTS * SECONDS_PER_MINUTE;
        second = fraction / HOUR_PARTS;
        millisecond =
            fraction % HOUR_PARTS / (HOUR_PARTS / MILLISECONDS_PER_SECOND);
    } else if (asn1_is_digit(*p)) {
        // @bug memory: the step over two digits, here and at the seconds,
        // passes the end of a text that has only one
        minute = asn1_parse_digits(p, 2);
        p += 2;
        if (*p == '.' || *p == ',') {
            DWORD fraction = asn1_parse_fraction(p + 1, MINUTE_PARTS, &p) *
                             SECONDS_PER_MINUTE;
            second = fraction / MINUTE_PARTS;
            millisecond = fraction % MINUTE_PARTS /
                          (MINUTE_PARTS / MILLISECONDS_PER_SECOND);
        } else if (asn1_is_digit(*p)) {
            second = asn1_parse_digits(p, 2);
            p += 2;
            if (*p == '.' || *p == ',') {
                millisecond =
                    asn1_parse_fraction(p + 1, MILLISECONDS_PER_SECOND, &p);
            }
        }
    }
    if (*p == 'Z') {
        universal = 1;
        p++;
    } else if (*p == '+') {
        DWORD zone = asn1_parse_fraction(p + 1, ZONE_PARTS, &p);
        difference = zone / 100 * MINUTES_PER_HOUR + zone % 100;
    } else if (*p == '-') {
        DWORD zone = asn1_parse_fraction(p + 1, ZONE_PARTS, &p);
        difference = -(zone / 100 * MINUTES_PER_HOUR + zone % 100);
    }
    if (*p != 0) {
        return FALSE;
    }
    time->year = (WORD)year;
    time->month = (BYTE)month;
    time->day = (BYTE)day;
    time->hour = (BYTE)hour;
    time->minute = (BYTE)minute;
    time->second = (BYTE)second;
    time->millisecond = (WORD)millisecond;
    time->universal = (BYTE)universal;
    time->difference = (short)difference;
    return TRUE;
}

// return whether decoder has count bits left to read. it sets ASN1_ERR_EOD
// where it hasn't, or ASN1_ERR_LARGE where their end would wrap
BOOL asn1_per_decoder_check(XoAsn1Decoder *decoder, DWORD count)
{
    // @hack type: both pointers widen to ULONGLONG before subtraction.
    // subtracting first needs only one widening cast
    if ((((ULONGLONG)decoder->position - (ULONGLONG)decoder->buffer) * 8 +
         decoder->bit + count) >>
        32) {
        ASN1DecSetError(decoder, ASN1_ERR_LARGE);
    } else if ((decoder->position - decoder->buffer) * 8 + decoder->bit +
                   count <=
               decoder->size * 8) {
        return TRUE;
    } else {
        ASN1DecSetError(decoder, ASN1_ERR_EOD);
    }
    return FALSE;
}

// end a packed decode at a whole byte. an empty value is coded as a 0 byte
BOOL ASN1PERDecFlush(XoAsn1Decoder *decoder)
{
    asn1_decoder_align(decoder);
    if (decoder->buffer == decoder->position) {
        if (!asn1_per_decoder_check(decoder, 8)) {
            return FALSE;
        }
        if (*decoder->position == 0) {
            decoder->position++;
        } else {
            ASN1DecSetError(decoder, ASN1_ERR_CORRUPT);
            return FALSE;
        }
    }
    decoder->length = decoder->position - decoder->buffer;
    if (decoder->length < decoder->size) {
        ASN1DecSetError(decoder, ASN1_WRN_NOEOD);
    }
    return TRUE;
}

#define BUFFER_LEAST 0x80 // the least an encoder's own buffer starts with
#define PER_GROWTH_LEAST 0x80 // the least it grows by, packed
#define BER_GROWTH_MOST 0x100 // the most it grows by, basic

// make room in encoder for count bytes more. it may move the buffer. it
// returns FALSE, with ASN1_ERR_OVERFLOW or ASN1_ERR_MEMORY set, where the
// caller's buffer or the heap is too small
BOOL asn1_encoder_make_room(XoAsn1Encoder *encoder, DWORD count)
{
    if (count != 0) {
        BYTE *buffer = encoder->buffer;
        if (buffer != 0) {
            if (encoder->size - (encoder->bit != 0) -
                    (encoder->position - buffer) <
                count) {
                if (encoder->flags & ASN1_FLAG_SET_BUFFER) {
                    ASN1EncSetError(encoder, ASN1_ERR_OVERFLOW);
                    return FALSE;
                }
                DWORD size = encoder->size;
                if (encoder->rule & ASN1_PER_RULE) {
                    encoder->size += __max(count, PER_GROWTH_LEAST);
                } else {
                    // @bug memory: the buffer grows by BER_GROWTH_MOST at
                    // most, where a ticket can need more. its bytes are then
                    // written past the buffer's end. after that the test above
                    // wraps, and never finds the buffer short again
                    encoder->size += __min(__max(count, size), BER_GROWTH_MOST);
                }
                encoder->buffer = asn1_heap_realloc(
                    encoder->heap, encoder->buffer, size, encoder->size);
                if (encoder->buffer == 0) {
                    ASN1EncSetError(encoder, ASN1_ERR_MEMORY);
                    return FALSE;
                }
                encoder->position += encoder->buffer - buffer;
            }
        } else {
            encoder->size = __max(count + encoder->header_size, BUFFER_LEAST);
            encoder->buffer = asn1_heap_alloc(encoder->heap, encoder->size);
            if (encoder->buffer != 0) {
                encoder->position = encoder->buffer + encoder->header_size;
                return TRUE;
            }
            encoder->position = 0;
            ASN1EncSetError(encoder, ASN1_ERR_MEMORY);
            return FALSE;
        }
    }
    return TRUE;
}

#define ASN1_DECODER_SIGNATURE 0x44434544

int ASN1_CreateDecoder(XoAsn1Heap *heap, XoAsn1Module *module,
                       XoAsn1Decoder **result, BYTE *buffer, DWORD size,
                       XoAsn1Decoder *parent)
{
    if ((parent != 0 && parent->depth > asn1_max_depth) ||
        (buffer != 0 && size > asn1_max_size)) {
        return ASN1_ERR_LARGE;
    }
    if (module != 0 && result != 0) {
        *result = 0;
        XoAsn1Decoder *decoder =
            (XoAsn1Decoder *)asn1_heap_alloc(heap, sizeof(XoAsn1Decoder));
        if (decoder != 0) {
            memset(decoder, 0, sizeof(XoAsn1Decoder));
            // @hack redundant: error cleared again after the memset
            decoder->error = ASN1_SUCCESS;
            decoder->heap = heap;
            decoder->signature = ASN1_DECODER_SIGNATURE;
            decoder->flags = module->flags;
            decoder->module = module;
            if (buffer != 0) {
                decoder->flags |= ASN1_FLAG_SET_BUFFER;
                // @hack spelling: decoder->position gets buffer before
                // decoder->buffer does. ASN1_CreateEncoder sets buffer first,
                // and this code can follow that order
                decoder->position = buffer;
                decoder->buffer = buffer;
                decoder->size = size;
            }
            if (parent != 0) {
                decoder->parent = parent;
                decoder->rule = parent->rule;
                decoder->depth = parent->depth + 1;
            } else {
                decoder->parent = decoder;
                decoder->rule = module->rule;
            }
            // @hack redundant: a second if tests parent again. one parent arm
            // can hold this work
            if (parent != 0) {
                parent->child = decoder;
            }
            *result = decoder;
            return ASN1_SUCCESS;
        }
        return ASN1_ERR_MEMORY;
    }
    return ASN1_ERR_BADARGS;
}

// end a decode by the basic rules
BOOL ASN1BERDecFlush(XoAsn1Decoder *decoder)
{
    decoder->length = decoder->position - decoder->buffer;
    if (decoder->length < decoder->size) {
        ASN1DecSetError(decoder, ASN1_WRN_NOEOD);
    }
    return TRUE;
}

// whether decoder has count bytes left to read. it sets ASN1_ERR_EOD if not
BOOL asn1_decoder_check(XoAsn1Decoder *decoder, DWORD count)
{
    BYTE *end = decoder->position + count;
    if (end >= decoder->position && end <= decoder->buffer + decoder->size) {
        return TRUE;
    }
    ASN1DecSetError(decoder, ASN1_ERR_EOD);
    return FALSE;
}

// open the contents at decoder's position. they are length bytes, or run to
// two zeros where indefinite is set. *inner gets the decoder to read them
// with: decoder itself, or where indefinite is set a new one inside it. *end
// gets their end, or null where indefinite is set. it returns FALSE, with no
// error set, where it can't make the new one
BOOL asn1_ber_open(XoAsn1Decoder *decoder, DWORD length, BOOL indefinite,
                   XoAsn1Decoder **inner, BYTE **end)
{
    if (inner != 0) {
        *inner = decoder;
    }
    if (end != 0 && !indefinite) {
        *end = decoder->position + length;
        return TRUE;
    }
    if (ASN1_CreateDecoder(
            decoder->heap, decoder->module, inner, decoder->position,
            indefinite ? decoder->size - (decoder->position - decoder->buffer)
                       : length,
            decoder) >= 0) {
        *end = indefinite ? 0 : (*inner)->buffer + (*inner)->size;
        return TRUE;
    }
    return FALSE;
}

// read a tag, and fail unless it is the one in expected. with constructed not
// null, either form of it passes, and *constructed gets which it was. the
// caller then leaves ASN1_TAG_CONSTRUCTED out of expected
BOOL ASN1BERDecTag(XoAsn1Decoder *decoder, DWORD expected, BOOL *constructed)
{
    if (asn1_decoder_check(decoder, 1)) {
        DWORD byte = *decoder->position;
        DWORD class_form = byte & (TAG_CLASS | TAG_CONSTRUCTED);
        DWORD number = byte & TAG_LONG;
        decoder->position++;
        if (number == TAG_LONG) {
            number = 0;
            do {
                if (!asn1_decoder_check(decoder, 1)) {
                    return FALSE;
                }
                byte = *decoder->position++;
                // @bug logic: the test for bits past 29 comes before each
                // shift, and never after the last. a number of five bytes or
                // more can put bits in the class and form, and pass as
                // another tag
                if (number & ~TAG_NUMBER) {
                    ASN1DecSetError(decoder, ASN1_ERR_BADTAG);
                    return FALSE;
                }
                number = (number << 7) | (byte & NUMBER_BITS);
            } while (byte & MORE_BYTES);
        }
        if (constructed != 0) {
            *constructed = class_form & TAG_CONSTRUCTED;
            class_form &= ~TAG_CONSTRUCTED;
        }
        if (expected == ((class_form << TAG_SHIFT) | number)) {
            return TRUE;
        }
        ASN1DecSetError(decoder, ASN1_ERR_BADTAG);
    }
    return FALSE;
}

// read the length of contents, which must lie within the data. *indefinite
// gets whether two zeros end them instead, with *length 0. a null indefinite
// refuses such contents
BOOL ASN1BERDecLength(XoAsn1Decoder *decoder, DWORD *length, BOOL *indefinite)
{
    if (indefinite != 0) {
        *indefinite = FALSE;
    }
    if (!asn1_decoder_check(decoder, 1)) {
        return FALSE;
    }
    DWORD byte = *decoder->position++;
    if (byte < LENGTH_LONG) {
        *length = byte;
    } else if (byte == LENGTH_INDEFINITE) {
        *length = 0;
        if (indefinite == 0) {
            ASN1DecSetError(decoder, ASN1_ERR_CORRUPT);
            return FALSE;
        }
        *indefinite = TRUE;
    } else if (byte <= LENGTH_LONG + LENGTH_BYTES_MOST) {
        DWORD count = byte - LENGTH_LONG;
        if (!asn1_decoder_check(decoder, count)) {
            return FALSE;
        }
        DWORD value = 0;
        switch (count) {
        case 4:
            value = *decoder->position++ << 24;
        case 3:
            value |= *decoder->position++ << 16;
        case 2:
            value |= *decoder->position++ << 8;
        case 1:
            value |= *decoder->position++;
        }
        *length = value;
    } else {
        ASN1DecSetError(decoder, ASN1_ERR_CORRUPT);
        return FALSE;
    }
    if (indefinite != 0 && *indefinite) {
        return TRUE;
    }
    return asn1_decoder_check(decoder, *length);
}

BOOL ASN1BERDecExplicitTag(XoAsn1Decoder *decoder, DWORD tag,
                           XoAsn1Decoder **inner, BYTE **end)
{
    if (inner != 0) {
        *inner = decoder;
    }
    DWORD length;
    BOOL indefinite;
    if (!ASN1BERDecTag(decoder, tag | ASN1_TAG_CONSTRUCTED, 0) ||
        !ASN1BERDecLength(decoder, &length, &indefinite)) {
        return FALSE;
    }
    if (inner == 0) {
        *end = indefinite ? 0 : decoder->position + length;
        return TRUE;
    }
    return asn1_ber_open(decoder, length, indefinite, inner, end);
}

BOOL ASN1BERDecPeekTag(XoAsn1Decoder *decoder, DWORD *tag)
{
    *tag = 0;
    BYTE *start = decoder->position;
    if (decoder->position + 1 <= decoder->buffer + decoder->size) {
        DWORD byte = *decoder->position++;
        DWORD tag_class = byte & TAG_CLASS;
        DWORD number = byte & TAG_LONG;
        if (number == TAG_LONG) {
            number = 0;
            do {
                // @bug logic: a long tag that the data's end cuts off leaves
                // position at the end, with no error set. a caller takes the
                // value as absent, and can then take the contents as ended
                if (decoder->position + 1 > decoder->buffer + decoder->size) {
                    return FALSE;
                }
                byte = *decoder->position++;
                // @bug logic: the test comes before the shift, as
                // ASN1BERDecTag's does, and *tag can get another tag
                if (number & ~TAG_NUMBER) {
                    ASN1DecSetError(decoder, ASN1_ERR_BADTAG);
                    return FALSE;
                }
                number = (number << 7) | (byte & NUMBER_BITS);
            } while (byte & MORE_BYTES);
        }
        *tag = (tag_class << TAG_SHIFT) | number;
        decoder->position = start;
        return TRUE;
    }
    return FALSE;
}

BOOL ASN1BERDecU32Val(XoAsn1Decoder *decoder, DWORD tag, DWORD *value)
{
    DWORD length;
    if (ASN1BERDecTag(decoder, tag, 0) &&
        ASN1BERDecLength(decoder, &length, 0)) {
        if (length >= 1) {
            switch (length) {
            case 1:
                *value = *decoder->position;
                decoder->position++;
                break;
            case 2:
                *value = (decoder->position[0] << 8) | decoder->position[1];
                decoder->position += 2;
                break;
            case 3:
                *value = (decoder->position[0] << 16) |
                         (decoder->position[1] << 8) | decoder->position[2];
                decoder->position += 3;
                break;
            case 4:
                *value = (decoder->position[0] << 24) |
                         (decoder->position[1] << 16) |
                         (decoder->position[2] << 8) | decoder->position[3];
                decoder->position += 4;
                break;
            case 5:
                if (decoder->position[0] == 0) {
                    *value = (decoder->position[1] << 24) |
                             (decoder->position[2] << 16) |
                             (decoder->position[3] << 8) | decoder->position[4];
                    decoder->position += 5;
                    break;
                }
            default:
                ASN1DecSetError(decoder, ASN1_ERR_LARGE);
                return FALSE;
            }
            return TRUE;
        }
        ASN1DecSetError(decoder, ASN1_ERR_CORRUPT);
    }
    return FALSE;
}

BOOL ASN1BERDecEndOfContents(XoAsn1Decoder *decoder, XoAsn1Decoder *inner,
                             BYTE *end)
{
    int error = ASN1_ERR_CORRUPT;
    if (inner == 0) {
        inner = decoder;
    }
    if (end != 0) {
        if (inner->position == end) {
            decoder->position = end;
            error = ASN1_SUCCESS;
        }
    } else if (asn1_decoder_check(inner, 2)) {
        if (inner->position[0] == 0 && inner->position[1] == 0) {
            inner->position += 2;
            if (inner != decoder) {
                decoder->position = inner->position;
            }
            error = ASN1_SUCCESS;
        }
    } else {
        error = ASN1_ERR_EOD;
    }
    // @hack redundant: tests inner != 0 as well as inner != decoder, which can
    // stand alone
    if (inner != 0 && inner != decoder) {
        ASN1_CloseDecoder(inner);
    }
    if (error == ASN1_SUCCESS) {
        return TRUE;
    }
    ASN1DecSetError(decoder, error);
    return FALSE;
}

BOOL ASN1BERDecNotEndOfContents(XoAsn1Decoder *decoder, BYTE *end)
{
    if (end != 0) {
        return decoder->position < end;
    }
    return asn1_decoder_check(decoder, 2) &&
           (decoder->position[0] != 0 || decoder->position[1] != 0);
}

void *asn1_decoder_alloc(XoAsn1Decoder *decoder, DWORD size)
{
    DWORD requested = size;
    BYTE *block = 0;
    size = ASN1_ALIGN(size);
    decoder->allocated += size;
    if (decoder->use_block) {
        if (decoder->block_left >= size) {
            block = decoder->block;
            decoder->block += size;
            decoder->block_left -= size;
        }
    } else if (requested > size) {
        // @hack redundant: the requested > size arm sets block to 0 when it
        // already holds 0. guarding the allocation with requested <= size
        // removes that arm
        block = 0;
    } else {
        block = asn1_heap_alloc(decoder->heap, size);
    }
    if (block == 0) {
        ASN1DecSetError(decoder, ASN1_ERR_MEMORY);
    }
    return block;
}

// return a new block of size bytes, filled from old where that is not null.
// old stays allocated
void *asn1_decoder_realloc(XoAsn1Decoder *decoder, void *old, DWORD size)
{
    DWORD requested = size;
    BYTE *block = 0;
    size = ASN1_ALIGN(size);
    decoder->allocated += size;
    if (decoder->use_block) {
        if (old == 0) {
            block = (BYTE *)asn1_decoder_alloc(decoder, requested);
        }
    } else if (requested <= size) {
        if (old != 0) {
            block = asn1_heap_copy(decoder->heap, old, size);
        } else {
            block = asn1_heap_alloc(decoder->heap, size);
        }
    }
    if (block == 0) {
        ASN1DecSetError(decoder, ASN1_ERR_MEMORY);
    }
    return block;
}

// end a packed encode at a whole byte. an empty value is coded as a 0 byte
BOOL ASN1PEREncFlush(XoAsn1Encoder *encoder)
{
    asn1_encoder_align(encoder);
    if (encoder->buffer != 0) {
        if (encoder->buffer == encoder->position) {
            *encoder->position++ = 0;
        }
        encoder->length = encoder->position - encoder->buffer;
        return TRUE;
    }
    return asn1_encoder_make_room(encoder, 1);
}

#define ASN1_ENCODER_SIGNATURE 0x44434e45

int ASN1_CreateEncoder(XoAsn1Heap *heap, XoAsn1Module *module,
                       XoAsn1Encoder **result, BYTE *buffer, DWORD size,
                       XoAsn1Encoder *parent)
{
    if (module != 0 && result != 0) {
        *result = 0;
        XoAsn1Encoder *encoder =
            (XoAsn1Encoder *)asn1_heap_alloc(heap, sizeof(XoAsn1Encoder));
        if (encoder != 0) {
            memset(encoder, 0, sizeof(XoAsn1Encoder));
            // @hack redundant: error cleared again after the memset
            encoder->error = ASN1_SUCCESS;
            encoder->heap = heap;
            encoder->signature = ASN1_ENCODER_SIGNATURE;
            encoder->flags = module->flags;
            encoder->module = module;
            if (buffer != 0 && size != 0) {
                encoder->flags |= ASN1_FLAG_SET_BUFFER;
                encoder->buffer = buffer;
                encoder->position = buffer;
                encoder->size = size;
            }
            if (parent != 0) {
                encoder->parent = parent;
                encoder->rule = parent->rule;
            } else {
                encoder->parent = encoder;
                encoder->rule = module->rule;
            }
            if (!(encoder->flags & ASN1_FLAG_SET_BUFFER) && parent != 0) {
                if (encoder->rule & ASN1_PER_RULE) {
                    if (!asn1_encoder_make_room(encoder, 1)) {
                        goto out_of_memory;
                    }
                } else if (encoder->rule & ASN1_BER_RULE) {
                    if (!asn1_encoder_make_room(encoder, 1)) {
                        goto out_of_memory;
                    }
                } else {
                    goto bad_rule;
                }
                *encoder->buffer = 0;
            }
            if (parent != 0) {
                parent->child = encoder;
            }
            *result = encoder;
            return ASN1_SUCCESS;
        bad_rule:
            return ASN1_ERR_RULE;
        }
    out_of_memory:
        return ASN1_ERR_MEMORY;
    }
    return ASN1_ERR_BADARGS;
}

int ASN1_Decode(XoAsn1Decoder *decoder, void **value, DWORD kind, DWORD flags,
                BYTE *buffer, DWORD size)
{
    int error;
    if (decoder != 0 && value != 0) {
        // @hack spelling: break exits the do while (0) block in place of a goto
        do {
            ASN1DecSetError(decoder, ASN1_SUCCESS);
            *value = 0;
            if (flags & ASN1_FLAG_SET_BUFFER) {
                if (buffer == 0 || size == 0) {
                    error = ASN1DecSetError(decoder, ASN1_ERR_BADARGS);
                    break;
                }
                decoder->buffer = buffer;
                decoder->size = size;
                decoder->position = decoder->buffer;
                decoder->length = 0;
                decoder->bit = 0;
            } else if ((flags & ASN1_FLAG_REWIND) ||
                       !((decoder->flags | flags) & ASN1_FLAG_APPEND)) {
                decoder->position = decoder->buffer;
                decoder->length = 0;
                decoder->bit = 0;
            }
            if (decoder->size > asn1_max_size) {
                error = ASN1DecSetError(decoder, ASN1_ERR_LARGE);
            } else if (kind < decoder->module->count) {
                decoder->allocated = 0;
                if (decoder->unk_40 == 0 || decoder->unk_44 == 0) {
                    decoder->use_block = FALSE;
                }
                // @hack redundant: object_size copies sizes[kind]
                DWORD object_size = decoder->module->sizes[kind];
                *value = asn1_decoder_alloc(decoder, object_size);
                if (*value != 0) {
                    if (decoder->rule & ASN1_PER_RULE) {
                        XoAsn1PerDecodeFunction decode =
                            (XoAsn1PerDecodeFunction)
                                decoder->module->decoders[kind];
                        if (decode == 0) {
                            error = ASN1DecSetError(decoder, ASN1_ERR_BADPDU);
                            break;
                        }
                        if (decode(decoder, *value)) {
                            ASN1PERDecFlush(decoder);
                        } else if (decoder->parent->error >= 0) {
                            ASN1DecSetError(decoder, ASN1_ERR_CORRUPT);
                        }
                    } else if (decoder->rule & ASN1_BER_RULE) {
                        XoAsn1BerDecodeFunction decode =
                            (XoAsn1BerDecodeFunction)
                                decoder->module->decoders[kind];
                        if (decode == 0) {
                            error = ASN1DecSetError(decoder, ASN1_ERR_BADPDU);
                            break;
                        }
                        if (decode(decoder, 0, *value)) {
                            ASN1BERDecFlush(decoder);
                        } else if (decoder->parent->error >= 0) {
                            ASN1DecSetError(decoder, ASN1_ERR_CORRUPT);
                        }
                    } else {
                        error = ASN1DecSetError(decoder, ASN1_ERR_RULE);
                        break;
                    }
                    if (decoder->parent->error < 0) {
                        // the children go with the heap. each is made its own
                        // parent, so its close does nothing
                        XoAsn1Decoder *child = decoder->child;
                        while (child != 0) {
                            XoAsn1Decoder *next = child->child;
                            child->parent = child;
                            ASN1_CloseDecoder(child);
                            child = next;
                        }
                        decoder->child = 0;
                    }
                    error = decoder->parent->error;
                    break;
                }
                error = ASN1_ERR_MEMORY;
            } else {
                error = ASN1DecSetError(decoder, ASN1_ERR_BADPDU);
            }
        } while (0);
    } else {
        error = ASN1_ERR_BADARGS;
    }
    if (error < 0 && value != 0) {
        ASN1_FreeDecoded(decoder, *value, kind);
        *value = 0;
    }
    return error;
}

// read a bit string into value, joining the parts of a constructed one. with
// no_copy, value points into the buffer instead. a constructed one then fails
// where anything follows its first part that has any bits
BOOL asn1_ber_decode_bits(XoAsn1Decoder *decoder, DWORD tag,
                          XoAsn1BitString *value, BOOL no_copy)
{
    BOOL constructed;
    DWORD length;
    BOOL indefinite;
    XoAsn1BitString part;
    if (ASN1BERDecTag(decoder, tag, &constructed) &&
        ASN1BERDecLength(decoder, &length, &indefinite)) {
        if (constructed) {
            XoAsn1Decoder *inner;
            BYTE *end;
            value->length = 0;
            value->value = 0;
            if (asn1_ber_open(decoder, length, indefinite, &inner, &end)) {
                while (ASN1BERDecNotEndOfContents(inner, end)) {
                    if (asn1_ber_decode_bits(inner, BIT_STRING_TAG, &part,
                                             no_copy) &&
                        part.length != 0) {
                        if (no_copy) {
                            value->length = part.length;
                            value->value = part.value;
                            break;
                        }
                        value->value = (BYTE *)asn1_decoder_realloc(
                            inner, value->value,
                            (value->length + part.length + 7) >> 3);
                        if (value->value == 0) {
                            return FALSE;
                        }
                        asn1_copy_bits(value->value, value->length, part.value,
                                       0, part.length);
                        value->length += part.length;
                        if (value->length & 7) {
                            value->value[value->length >> 3] &=
                                asn1_last_byte_masks[value->length & 7];
                        }
                    }
                }
                return ASN1BERDecEndOfContents(decoder, inner, end);
            }
        } else if (length == 0) {
            // @hack spelling: lengths 0 and 1 have separate arms. a single arm
            // could step past length bytes for both
            value->length = 0;
            value->value = 0;
            return TRUE;
        } else if (length == 1) {
            value->length = 0;
            value->value = 0;
            decoder->position++;
            return TRUE;
        } else if (*decoder->position < 8) {
            // the first byte counts the bits the last one leaves unused
            length--;
            value->length = length * 8 - *decoder->position;
            decoder->position++;
            if (no_copy) {
                value->value = decoder->position;
                decoder->position += length;
                return TRUE;
            }
            // @hack redundant: value->length != 0, as it is 1 or more here
            if (value->length != 0) {
                value->value = (BYTE *)asn1_decoder_alloc(
                    decoder, (value->length + 7) >> 3);
                if (value->value != 0) {
                    memcpy(value->value, decoder->position, length);
                    if (value->length & 7) {
                        value->value[length - 1] &=
                            asn1_last_byte_masks[value->length & 7];
                    }
                    decoder->position += length;
                    return TRUE;
                }
            } else {
                value->value = 0;
                return TRUE;
            }
        } else {
            ASN1DecSetError(decoder, ASN1_ERR_CORRUPT);
        }
    }
    return FALSE;
}

BOOL ASN1BERDecBitString(XoAsn1Decoder *decoder, DWORD tag,
                         XoAsn1BitString *value)
{
    return asn1_ber_decode_bits(decoder, tag, value, FALSE);
}

BOOL ASN1BERDecCharString(XoAsn1Decoder *decoder, DWORD tag,
                          XoAsn1CharString *value)
{
    BOOL constructed;
    DWORD length;
    BOOL indefinite;
    XoAsn1CharString part;
    if (ASN1BERDecTag(decoder, tag, &constructed) &&
        ASN1BERDecLength(decoder, &length, &indefinite)) {
        if (constructed) {
            XoAsn1Decoder *inner;
            BYTE *end;
            value->length = 0;
            value->value = 0;
            if (asn1_ber_open(decoder, length, indefinite, &inner, &end)) {
                while (ASN1BERDecNotEndOfContents(inner, end)) {
                    if (!ASN1BERDecCharString(inner, OCTET_STRING_TAG, &part)) {
                        return FALSE;
                    }
                    if (part.length != 0) {
                        value->value = (char *)asn1_decoder_realloc(
                            inner, value->value,
                            value->length + part.length + 1);
                        if (value->value == 0) {
                            return FALSE;
                        }
                        memcpy(value->value + value->length, part.value,
                               part.length);
                        value->length += part.length;
                        value->value[value->length] = 0;
                    }
                }
                return ASN1BERDecEndOfContents(decoder, inner, end);
            }
        } else {
            value->length = length;
            if (length != 0) {
                value->value = (char *)asn1_decoder_alloc(decoder, length + 1);
                if (value->value == 0) {
                    return FALSE;
                }
                memcpy(value->value, decoder->position, length);
                decoder->position += length;
                value->value[length] = 0;
            } else {
                value->value = 0;
            }
            return TRUE;
        }
    }
    return FALSE;
}

#define SIGN_BIT 0x80 // of an integer's first byte

BOOL ASN1BERDecS32Val(XoAsn1Decoder *decoder, DWORD tag, long *value)
{
    DWORD length;
    if (ASN1BERDecTag(decoder, tag, 0) &&
        ASN1BERDecLength(decoder, &length, 0)) {
        BYTE *p = decoder->position;
        // @bug memory: the sign is read before length is tested. where an
        // integer of no bytes ends the data, the read is past its end
        DWORD sign = p[0] & SIGN_BIT;
        switch (length) {
        case 1:
            *value = p[0];
            decoder->position++;
            break;
        case 2:
            *value = (p[0] << 8) | p[1];
            decoder->position += 2;
            break;
        case 3:
            *value = (p[0] << 16) | (p[1] << 8) | p[2];
            decoder->position += 3;
            break;
        case 4:
            *value = (p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
            decoder->position += 4;
            break;
        default:
            ASN1DecSetError(decoder,
                            length < 1 ? ASN1_ERR_CORRUPT : ASN1_ERR_LARGE);
            return FALSE;
        }
        if (sign != 0) {
            *value |= asn1_sign_bits[length - 1];
        }
        return TRUE;
    }
    return FALSE;
}

BOOL ASN1BERDecZeroCharString(XoAsn1Decoder *decoder, DWORD tag, char **value)
{
    char *part = 0;
    BOOL constructed;
    DWORD length;
    BOOL indefinite;
    if (!ASN1BERDecTag(decoder, tag, &constructed) ||
        !ASN1BERDecLength(decoder, &length, &indefinite)) {
        return FALSE;
    }
    if (constructed) {
        XoAsn1Decoder *inner;
        BYTE *end;
        *value = 0;
        if (!asn1_ber_open(decoder, length, indefinite, &inner, &end)) {
            return FALSE;
        }
        while (ASN1BERDecNotEndOfContents(inner, end)) {
            if (!ASN1BERDecZeroCharString(inner, OCTET_STRING_TAG, &part)) {
                return FALSE;
            }
            DWORD have = asn1_string_length(*value);
            DWORD add = asn1_string_length(part);
            if (add != 0) {
                *value =
                    (char *)asn1_decoder_realloc(inner, *value, have + add + 1);
                if (*value == 0) {
                    return FALSE;
                }
                memcpy(*value + have, part, add + 1);
            }
        }
        return ASN1BERDecEndOfContents(decoder, inner, end);
    }
    *value = (char *)asn1_decoder_alloc(decoder, length + 1);
    if (*value == 0) {
        return FALSE;
    }
    memcpy(*value, decoder->position, length);
    (*value)[length] = 0;
    decoder->position += length;
    return TRUE;
}

// end an encode by the basic rules, as ASN1PEREncFlush does by the packed
BOOL ASN1BEREncFlush(XoAsn1Encoder *encoder)
{
    if (encoder->buffer != 0) {
        if (encoder->buffer == encoder->position) {
            *encoder->position++ = 0;
        }
        encoder->length = encoder->position - encoder->buffer;
        return TRUE;
    }
    return asn1_encoder_make_room(encoder, 1);
}

BOOL ASN1BEREncTag(XoAsn1Encoder *encoder, DWORD tag)
{
    DWORD class_form = (tag >> TAG_SHIFT) & (TAG_CLASS | TAG_CONSTRUCTED);
    DWORD number = tag & TAG_NUMBER;
    DWORD count = asn1_count_bytes(number, asn1_tag_limits, TAG_LIMIT_COUNT);
    if (asn1_encoder_make_room(encoder, count)) {
        if (count == 1) {
            // @hack type: class_form and number each get a BYTE cast. one cast
            // can cover class_form | number
            *encoder->position++ = (BYTE)class_form | (BYTE)number;
        } else {
            *encoder->position++ = (BYTE)(class_form | TAG_LONG);
            switch (count) {
            case 6:
                *encoder->position++ = (BYTE)((number >> 28) | MORE_BYTES);
            case 5:
                *encoder->position++ = (BYTE)((number >> 21) | MORE_BYTES);
            case 4:
                *encoder->position++ = (BYTE)((number >> 14) | MORE_BYTES);
            case 3:
                *encoder->position++ = (BYTE)((number >> 7) | MORE_BYTES);
            case 2:
                *encoder->position++ = (BYTE)(number & NUMBER_BITS);
            }
        }
        return TRUE;
    }
    return FALSE;
}

// write length, and make room for it and for that many bytes of contents
BOOL ASN1BEREncLength(XoAsn1Encoder *encoder, DWORD length)
{
    DWORD count =
        asn1_count_bytes(length, asn1_length_limits, LENGTH_LIMIT_COUNT);
    if (asn1_encoder_make_room(encoder, count + length)) {
        asn1_encoder_put_length(encoder, length, count);
        return TRUE;
    }
    return FALSE;
}

BOOL ASN1BEREncOctetString(XoAsn1Encoder *encoder, DWORD tag, DWORD length,
                           const void *value)
{
    if (!ASN1BEREncTag(encoder, tag) || !ASN1BEREncLength(encoder, length)) {
        return FALSE;
    }
    memcpy(encoder->position, value, length);
    encoder->position += length;
    return TRUE;
}

#define BOOLEAN_TRUE 0xff // the contents of a TRUE value

BOOL ASN1BEREncBool(XoAsn1Encoder *encoder, DWORD tag, unsigned char value)
{
    if (!ASN1BEREncTag(encoder, tag) || !ASN1BEREncLength(encoder, 1)) {
        return FALSE;
    }
    *encoder->position++ = value ? BOOLEAN_TRUE : 0;
    return TRUE;
}

BOOL ASN1BEREncU32(XoAsn1Encoder *encoder, DWORD tag, DWORD value)
{
    if (ASN1BEREncTag(encoder, tag)) {
        DWORD count =
            asn1_count_bytes(value, asn1_unsigned_limits, UNSIGNED_LIMIT_COUNT);
        if (ASN1BEREncLength(encoder, count)) {
            switch (count) {
            case 5:
                *encoder->position++ = 0;
            case 4:
                *encoder->position++ = (BYTE)(value >> 24);
            case 3:
                *encoder->position++ = (BYTE)(value >> 16);
            case 2:
                *encoder->position++ = (BYTE)(value >> 8);
            case 1:
                *encoder->position++ = (BYTE)value;
            }
            return TRUE;
        }
    }
    return FALSE;
}

// read an octet string into value, as asn1_ber_decode_bits reads a bit string,
// but always leave one that isn't constructed in the buffer. a string of more
// than depth levels, its own among them, sets ASN1_ERR_CORRUPT and returns
// -1
int asn1_ber_decode_octets_to_depth(XoAsn1Decoder *decoder, DWORD tag,
                                    XoAsn1OctetString *value, BOOL no_copy,
                                    int depth)
{
    BOOL constructed;
    DWORD length;
    BOOL indefinite;
    if (depth-- == 0) {
        ASN1DecSetError(decoder, ASN1_ERR_CORRUPT);
        return -1;
    }
    if (ASN1BERDecTag(decoder, tag, &constructed) &&
        ASN1BERDecLength(decoder, &length, &indefinite)) {
        if (!constructed) {
            value->length = length;
            // @hack spelling: both branches point into the buffer. no_copy ||
            // length != 0 covers both
            if (no_copy) {
                value->value = decoder->position;
                decoder->position += length;
                return TRUE;
            }
            if (length != 0) {
                value->value = decoder->position;
                decoder->position += length;
                return TRUE;
            }
            value->value = 0;
            return TRUE;
        } else {
            XoAsn1Decoder *inner;
            BYTE *end;
            value->length = 0;
            value->value = 0;
            if (asn1_ber_open(decoder, length, indefinite, &inner, &end)) {
                while (ASN1BERDecNotEndOfContents(inner, end)) {
                    XoAsn1OctetString part;
                    // @hack redundant: part, which the call writes first
                    part.length = 0;
                    part.value = 0;
                    int result = asn1_ber_decode_octets_to_depth(
                        inner, OCTET_STRING_TAG, &part, no_copy, depth);
                    if (result == -1) {
                        return -1;
                    }
                    if (result != 0 && part.length != 0) {
                        if (no_copy) {
                            value->length = part.length;
                            value->value = part.value;
                            break;
                        }
                        value->value = (BYTE *)asn1_decoder_realloc(
                            inner, value->value, value->length + part.length);
                        if (value->value == 0) {
                            return FALSE;
                        }
                        memcpy(value->value + value->length, part.value,
                               part.length);
                        value->length += part.length;
                    }
                }
                return ASN1BERDecEndOfContents(decoder, inner, end);
            }
        }
    }
    return FALSE;
}

// the levels an octet string may have: its own, and its parts'
#define OCTET_STRING_DEPTH 2

BOOL asn1_ber_decode_octets(XoAsn1Decoder *decoder, DWORD tag,
                            XoAsn1OctetString *value, BOOL no_copy)
{
    int result = asn1_ber_decode_octets_to_depth(decoder, tag, value, no_copy,
                                                 OCTET_STRING_DEPTH);
    if (result == -1) {
        result = FALSE;
    }
    return result;
}

BOOL ASN1BERDecOctetString(XoAsn1Decoder *decoder, DWORD tag,
                           XoAsn1OctetString *value)
{
    return asn1_ber_decode_octets(decoder, tag, value, FALSE);
}

BOOL ASN1BEREncExplicitTag(XoAsn1Encoder *encoder, DWORD tag, DWORD *mark)
{
    if (ASN1BEREncTag(encoder, tag | ASN1_TAG_CONSTRUCTED) &&
        asn1_encoder_make_room(encoder, 1)) {
        if (encoder->rule != ASN1_BER_RULE_CER) {
            *mark = encoder->position - encoder->buffer;
            encoder->position++;
        } else {
            *encoder->position++ = LENGTH_INDEFINITE;
            *mark = 0;
        }
        return TRUE;
    }
    return FALSE;
}

BOOL ASN1BEREncEndOfContents(XoAsn1Encoder *encoder, DWORD mark)
{
    if (encoder->rule != ASN1_BER_RULE_CER) {
        // the length goes in the byte that ASN1BEREncExplicitTag kept for it.
        // a longer one moves the contents along
        BYTE *start = encoder->buffer + mark;
        DWORD length = encoder->position - start - 1;
        DWORD count =
            asn1_count_bytes(length, asn1_length_limits, LENGTH_LIMIT_COUNT);
        if (count == 1) {
            *start = (BYTE)length;
            return TRUE;
        }
        if (asn1_encoder_make_room(encoder, count - 1)) {
            // the buffer may have moved
            start = encoder->buffer + mark;
            memmove(start + count, start + 1, length);
            encoder->position = start;
            asn1_encoder_put_length(encoder, length, count);
            encoder->position += length;
            return TRUE;
        }
    } else if (asn1_encoder_make_room(encoder, 2)) {
        *encoder->position++ = 0;
        *encoder->position++ = 0;
        return TRUE;
    }
    return FALSE;
}

void *ASN1DecAlloc(XoAsn1Decoder *decoder, DWORD size)
{
    return asn1_decoder_alloc(decoder, size);
}

int ASN1_Encode(XoAsn1Encoder *encoder, void *value, DWORD kind, DWORD flags,
                BYTE *buffer, DWORD size)
{
    if (encoder != 0) {
        ASN1EncSetError(encoder, ASN1_SUCCESS);
        if (flags & ASN1_FLAG_SET_BUFFER) {
            encoder->flags |= ASN1_FLAG_SET_BUFFER;
            encoder->buffer = buffer;
            encoder->position = buffer;
            encoder->size = size;
            encoder->length = 0;
            encoder->bit = 0;
        } else if ((encoder->flags | flags) & ASN1_FLAG_ALLOCATE) {
            encoder->flags &= ~ASN1_FLAG_SET_BUFFER;
            encoder->buffer = 0;
            encoder->position = 0;
            encoder->size = 0;
            encoder->length = 0;
            encoder->bit = 0;
        } else if ((flags & ASN1_FLAG_REWIND) ||
                   !((encoder->flags | flags) & ASN1_FLAG_APPEND)) {
            encoder->position = encoder->buffer;
            encoder->length = 0;
            encoder->bit = 0;
        }
        if (kind < encoder->module->count) {
            if (encoder->rule & ASN1_PER_RULE) {
                XoAsn1PerEncodeFunction encode =
                    (XoAsn1PerEncodeFunction)encoder->module->encoders[kind];
                if (encode == 0) {
                    return ASN1EncSetError(encoder, ASN1_ERR_BADPDU);
                }
                if (encode(encoder, value)) {
                    ASN1PEREncFlush(encoder);
                } else if (encoder->parent->error >= 0) {
                    ASN1EncSetError(encoder, ASN1_ERR_CORRUPT);
                }
            } else if (encoder->rule & ASN1_BER_RULE) {
                XoAsn1BerEncodeFunction encode =
                    (XoAsn1BerEncodeFunction)encoder->module->encoders[kind];
                if (encode == 0) {
                    return ASN1EncSetError(encoder, ASN1_ERR_BADPDU);
                }
                if (encode(encoder, 0, value)) {
                    ASN1BEREncFlush(encoder);
                } else if (encoder->parent->error >= 0) {
                    ASN1EncSetError(encoder, ASN1_ERR_CORRUPT);
                }
            } else {
                return ASN1EncSetError(encoder, ASN1_ERR_RULE);
            }
            if (encoder->parent->error < 0) {
                if ((encoder->flags | flags) & ASN1_FLAG_ALLOCATE) {
                    // @hack spelling: these clears use their own field order,
                    // though they could follow the ALLOCATE arm above
                    encoder->buffer = 0;
                    encoder->position = 0;
                    encoder->bit = 0;
                    encoder->length = 0;
                    encoder->size = 0;
                }
                // as in ASN1_Decode, each close does nothing
                XoAsn1Encoder *child = encoder->child;
                while (child != 0) {
                    XoAsn1Encoder *next = child->child;
                    child->parent = child;
                    ASN1_CloseEncoder2(child);
                    child = next;
                }
                encoder->child = 0;
            }
            return encoder->parent->error;
        }
        return ASN1EncSetError(encoder, ASN1_ERR_BADPDU);
    }
    return ASN1_ERR_BADARGS;
}

BOOL ASN1BERDecGeneralizedTime(XoAsn1Decoder *decoder, DWORD tag,
                               XoAsn1GeneralizedTime *time)
{
    // @hack redundant: text cleared, which the call writes before any read
    char *text = 0;
    if (ASN1BERDecZeroCharString(decoder, tag, &text)) {
        if (asn1_parse_generalized_time(time, text)) {
            return TRUE;
        }
        ASN1DecSetError(decoder, ASN1_ERR_CORRUPT);
    }
    return FALSE;
}

// the most characters in one part of a string. a longer one takes several
#define STRING_PART_MOST 1000

BOOL ASN1BEREncCharString(XoAsn1Encoder *encoder, DWORD tag, DWORD length,
                          const char *text)
{
    DWORD mark;
    if (length <= STRING_PART_MOST) {
        if (ASN1BEREncTag(encoder, tag) && ASN1BEREncLength(encoder, length)) {
            memcpy(encoder->position, text, length);
            encoder->position += length;
            return TRUE;
        }
    } else if (ASN1BEREncExplicitTag(encoder, tag, &mark)) {
        while (length != 0) {
            DWORD part = length > STRING_PART_MOST ? STRING_PART_MOST : length;
            if (!ASN1BEREncTag(encoder, OCTET_STRING_TAG) ||
                !ASN1BEREncLength(encoder, part)) {
                return FALSE;
            }
            memcpy(encoder->position, text, part);
            text += part;
            encoder->position += part;
            length -= part;
        }
        return ASN1BEREncEndOfContents(encoder, mark);
    }
    return FALSE;
}

BOOL ASN1BEREncBitString(XoAsn1Encoder *encoder, DWORD tag, DWORD count,
                         const BYTE *value)
{
    DWORD length = (count + 7) >> 3;
    if (!ASN1BEREncTag(encoder, tag) ||
        !ASN1BEREncLength(encoder, length + 1)) {
        return FALSE;
    }
    // the first byte counts the last one's unused bits, which are cleared
    DWORD unused = 7 - ((count - 1) & 7);
    *encoder->position++ = (BYTE)unused;
    memcpy(encoder->position, value, length);
    encoder->position += length;
    if (unused != 0) {
        encoder->position[-1] &= asn1_last_byte_masks[8 - unused];
    }
    return TRUE;
}

#define TIME_TEXT_SIZE 32

BOOL ASN1BEREncGeneralizedTime(XoAsn1Encoder *encoder, DWORD tag,
                               const XoAsn1GeneralizedTime *time)
{
    char text[TIME_TEXT_SIZE];
    text[0] = 0;
    asn1_format_generalized_time(text, time);
    return ASN1BEREncCharString(encoder, tag, asn1_string_length(text), text);
}

BOOL ASN1BEREncS32(XoAsn1Encoder *encoder, DWORD tag, long value)
{
    if (ASN1BEREncTag(encoder, tag)) {
        if (value >= -0x8000 && value < 0x8000) {
            if (value >= -0x80 && value < 0x80) {
                if (ASN1BEREncLength(encoder, 1)) {
                    *encoder->position++ = (BYTE)value;
                    return TRUE;
                }
            } else if (ASN1BEREncLength(encoder, 2)) {
                *encoder->position++ = (BYTE)(value >> 8);
                *encoder->position++ = (BYTE)value;
                return TRUE;
            }
        } else if (value >= -0x800000 && value < 0x800000) {
            if (ASN1BEREncLength(encoder, 3)) {
                *encoder->position++ = (BYTE)(value >> 16);
                *encoder->position++ = (BYTE)(value >> 8);
                *encoder->position++ = (BYTE)value;
                return TRUE;
            }
        } else if (ASN1BEREncLength(encoder, 4)) {
            *encoder->position++ = (BYTE)(value >> 24);
            *encoder->position++ = (BYTE)(value >> 16);
            *encoder->position++ = (BYTE)(value >> 8);
            *encoder->position++ = (BYTE)value;
            return TRUE;
        }
    }
    return FALSE;
}
}
