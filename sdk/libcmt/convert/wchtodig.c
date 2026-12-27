#include "libcmt/convert/fltintrn.h"

// zero starts a range of ten digit code points. return -1 for ch below the
// range or the digit value for ch inside it. test ranges in ascending order
#define DIGIT_RANGE_TEST(zero)                                                 \
    if (ch < zero)                                                             \
        return -1;                                                             \
    if (ch < zero + 10)                                                        \
        return ch - zero;

#define FULLWIDTH_ZERO 0xff10 // highest zero code point tested

int _wchartodigit(wchar_t ch)
{
    DIGIT_RANGE_TEST(0x0030) // ASCII
    if (ch < FULLWIDTH_ZERO) {
        DIGIT_RANGE_TEST(0x0660) // Arabic-Indic
        DIGIT_RANGE_TEST(0x06f0) // extended Arabic-Indic
        DIGIT_RANGE_TEST(0x0966) // Devanagari
        DIGIT_RANGE_TEST(0x09e6) // Bengali
        DIGIT_RANGE_TEST(0x0a66) // Gurmukhi
        DIGIT_RANGE_TEST(0x0ae6) // Gujarati
        DIGIT_RANGE_TEST(0x0b66) // Oriya
        DIGIT_RANGE_TEST(0x0c66) // Telugu
        DIGIT_RANGE_TEST(0x0ce6) // Kannada
        DIGIT_RANGE_TEST(0x0d66) // Malayalam
        DIGIT_RANGE_TEST(0x0e50) // Thai
        DIGIT_RANGE_TEST(0x0ed0) // Lao
        DIGIT_RANGE_TEST(0x0f20) // Tibetan
        DIGIT_RANGE_TEST(0x1040) // Myanmar
        DIGIT_RANGE_TEST(0x17e0) // Khmer
        DIGIT_RANGE_TEST(0x1810) // Mongolian
        return -1;
    }
    if (ch < FULLWIDTH_ZERO + 10) {
        return ch - FULLWIDTH_ZERO;
    }
    return -1;
}
