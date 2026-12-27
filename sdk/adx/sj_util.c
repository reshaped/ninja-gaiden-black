// stream joint chunk operations

#include <sj.h>
#include <string.h>
#include "adx/sj.h"
#include "adx/sj_util/text.inc"

// a tagged block, as <sj.h> lays it out for SJ_SearchTag
#define TAG_LEN 7
#define LENGTH_AT 8 // the length's first digit
#define LENGTH_DIGITS 7
#define BLOCK_HEADER_SIZE 16

char sj_hex_digits[] = HEX_DIGITS_TEXT; // nothing reads it

// a character's value as a hexadecimal digit, or 0 if it is none. nothing tests
// that the characters of a block's length are from 0 to 111
int sj_hex_digit_values[112] = {
#include "adx/sj_util/sj_hex_digit_values.inc"
};

void SJ_SplitChunk(SJCK *ck, int nbyte, SJCK *ck1, SJCK *ck2)
{
    *ck1 = *ck;
    ck2->len = ck1->len;
    if (ck1->len > nbyte) {
        ck1->len = nbyte;
    }
    ck2->len -= ck1->len;
    if (ck2->len == 0) {
        ck2->data = 0;
    } else {
        ck2->data = ck1->data + ck1->len;
    }
}

int sj_read_hex7(const char *text)
{
    int value = 0;
    int i;
    for (i = 0; i < LENGTH_DIGITS; i++) {
        value = value * 16 + sj_hex_digit_values[text[i]];
    }
    return value;
}

char *SJ_SearchTag(SJCK *ck, const char *tag, const char *end_tag, SJCK *found)
{
    char *p;
    char *end;
    found->data = 0;
    found->len = 0;
    p = (char *)ck->data;
    end = p + ck->len;
    while (p < end) {
        if (strncmp(p, tag, TAG_LEN) == 0) {
            found->data = (unsigned char *)p + BLOCK_HEADER_SIZE;
            found->len = sj_read_hex7(p + LENGTH_AT);
            break;
        }
        if (end_tag != 0 && strncmp(p, end_tag, TAG_LEN) == 0) {
            return 0;
        }
        {
            const char *digits = p + LENGTH_AT;
            int second = digits[1];
            int length = 0;
            int i;
            for (i = 0; i < 1; i++) {
                length = sj_hex_digit_values[digits[i]];
            }
            length = length * 16 + sj_hex_digit_values[second];
            length = length * 16 + sj_hex_digit_values[digits[2]];
            length = length * 16 + sj_hex_digit_values[digits[3]];
            length = length * 16 + sj_hex_digit_values[digits[4]];
            length = length * 16 + sj_hex_digit_values[digits[5]];
            length = length * 16 + sj_hex_digit_values[digits[6]];
            p += length + BLOCK_HEADER_SIZE;
        }
    }
    if (p < end) {
        return p;
    }
    return 0;
}
