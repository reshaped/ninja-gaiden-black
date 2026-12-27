// __strgtold12 parses text into a long double before conversion to float or
// double

#include "libcmt/convert/fltintrn.h"

// store the mantissa most significant word first. the 64 mantissa bits of a
// long double come before 16 extra bits. bit 0 is the leading one
#define INTRNMAN_LEN 3

// the sign bit of a double's or a float's highest 32 bits
#define FORMAT_SIGN 0x80000000

// a binary format. inf_exp and denormal_exp are powers of two, unbiased
typedef struct {
    int inf_exp; // the least exponent too large for a number
    int denormal_exp; // the greatest exponent of a denormal
    int precision; // the bits of the mantissa, with the leading one
    int exp_width; // the bits of the exponent
    int format_width; // the bits of the format, 64 or 32
    int bias; // what the format adds to an exponent to store it
} FpFormatDescriptor;

FpFormatDescriptor DoubleFormat = {
#include "libcmt/convert/intrncvt/DoubleFormat.inc"
};

FpFormatDescriptor FloatFormat = {
#include "libcmt/convert/intrncvt/FloatFormat.inc"
};

// return 1 where every bit of man after bit nbit is 0, else 0
int _ZeroTail(unsigned long *man, int nbit)
{
    int word = nbit / 32;
    int bit = 31 - nbit % 32;
    unsigned long mask = ~((unsigned long)-1 << bit);

    if (man[word] & mask) {
        return 0;
    }

    for (word++; word < INTRNMAN_LEN; word++) {
        if (man[word]) {
            return 0;
        }
    }

    return 1;
}

// add 1 at bit nbit of man, and return the carry out of bit 0
int _IncMan(unsigned long *man, int nbit)
{
    int word = nbit / 32;
    int bit = 31 - nbit % 32;
    unsigned long one = (unsigned long)1 << bit;
    int carry;

    carry = __addl(man[word], one, man + word);

    for (word--; word >= 0 && carry; word--) {
        carry = __addl(man[word], 1, man + word);
    }

    return carry;
}

// round man to its first precision bits, and return the carry out of bit 0
int _RoundMan(unsigned long *man, int precision)
{
    int i, round_bit, word, bit;
    unsigned long round_mask;
    int last_bit;
    int carry = 0;

    last_bit = precision - 1;
    round_bit = last_bit + 1;

    word = round_bit / 32;
    bit = 31 - round_bit % 32;
    round_mask = (unsigned long)1 << bit;

    // @bug arithmetic: a tie is cut toward 0, not rounded to even. 2 to the 53
    // plus 3 is stored as 2 to the 53 plus 2, not plus 4
    if ((man[word] & round_mask) && !_ZeroTail(man, round_bit)) {
        carry = _IncMan(man, last_bit);
    }

    // this keeps the bit that decided the rounding. the caller shifts it out
    man[word] &= (unsigned long)-1 << bit;

    for (i = word + 1; i < INTRNMAN_LEN; i++) {
        man[i] = 0;
    }

    return carry;
}

void _CopyMan(unsigned long *dest, unsigned long *src)
{
    unsigned long *p, *q;
    int i;

    p = src;
    q = dest;

    for (i = 0; i < INTRNMAN_LEN; i++) {
        *q++ = *p++;
    }
}

int _IsZeroMan(unsigned long *man)
{
    int i;

    for (i = 0; i < INTRNMAN_LEN; i++) {
        if (man[i]) {
            return 0;
        }
    }

    return 1;
}

static void put_zero_man(unsigned long *man)
{
    int i;

    for (i = 0; i < INTRNMAN_LEN; i++) {
        man[i] = 0;
    }
}

// shift man right by n bits
void _ShrMan(unsigned long *man, int n)
{
    int words = n / 32;
    int bits = n % 32;
    unsigned long mask = ~((unsigned long)-1 << bits);
    int carry_from_left = 0;
    // @hack type: carry_to_right is a volatile int rather than a plain int
    volatile int carry_to_right;
    int i;

    for (i = 0; i < INTRNMAN_LEN; i++) {
        carry_to_right = man[i] & mask;
        man[i] = man[i] >> bits | carry_from_left;
        carry_from_left = carry_to_right << (32 - bits);
    }

    for (i = INTRNMAN_LEN - 1; i >= 0; i--) {
        if (i >= words) {
            man[i] = man[i - words];
        } else {
            man[i] = 0;
        }
    }
}

// store *pld12 at d in format, rounded to its precision
INTRNCVT_STATUS _ld12cvt(_LDBL12 *pld12, void *d, FpFormatDescriptor *format)
{
    unsigned long man[INTRNMAN_LEN];
    unsigned long saved_man[INTRNMAN_LEN];
    unsigned long high_word;
    unsigned int biased_exp;
    int exp_shift;
    int exponent, sign;
    INTRNCVT_STATUS status;

    exponent = (LD12_SIGN_EXPONENT(pld12) & LD_MAXEXP) - LD_BIAS;
    sign = LD12_SIGN_EXPONENT(pld12) & LD_SIGN;

    man[0] = LD12_MANTISSA_HIGH(pld12);
    man[1] = LD12_MANTISSA_LOW(pld12);
    man[2] = LD12_EXTRA(pld12) << 16;

    // zero or a subnormal long double too small for either output format
    if (exponent == -LD_BIAS) {
        biased_exp = 0;

        if (_IsZeroMan(man)) {
            status = INTRNCVT_OK;
        } else {
            put_zero_man(man);
            status = INTRNCVT_UNDERFLOW;
        }
    } else {
        _CopyMan(saved_man, man);

        if (_RoundMan(man, format->precision)) {
            exponent++;
        }

        if (exponent < format->denormal_exp - format->precision) {
            // below a quarter of the smallest denormal
            put_zero_man(man);
            biased_exp = 0;
            status = INTRNCVT_UNDERFLOW;
        } else if (exponent <= format->denormal_exp) {
            // @bug arithmetic: a carry in the first rounding raised exponent.
            // restoring the original mantissa now shifts it one bit too little,
            // doubling the rounded power of two. if that power is half the
            // smallest normal, a second carry discards the leading bit and
            // yields zero
            int shift = format->denormal_exp - exponent;

            _CopyMan(man, saved_man);
            _ShrMan(man, shift);
            // @bug arithmetic: rounding keeps one extra bit that the shift
            // discards. 3e-324 becomes zero even though the nearest double is
            // 2^(-1074)
            _RoundMan(man, format->precision);
            _ShrMan(man, format->exp_width + 1);

            biased_exp = 0;
            status = INTRNCVT_UNDERFLOW;
        } else if (exponent >= format->inf_exp) {
            put_zero_man(man);
            // @hack redundant: the leading bit, which the shift moves onto a
            // bit that biased_exp sets
            man[0] |= LD_LEADING_BIT;
            _ShrMan(man, format->exp_width);

            biased_exp = format->inf_exp + format->bias;
            status = INTRNCVT_OVERFLOW;
        } else {
            biased_exp = exponent + format->bias;

            // a normal number's leading bit isn't stored
            man[0] &= ~LD_LEADING_BIT;
            _ShrMan(man, format->exp_width);

            status = INTRNCVT_OK;
        }
    }

    exp_shift = 32 - format->exp_width - 1;
    high_word = man[0] | biased_exp << exp_shift | (sign ? FORMAT_SIGN : 0);

    if (format->format_width == 64) {
        *((unsigned long *)d + 1) = high_word;
        *(unsigned long *)d = man[1];
    } else if (format->format_width == 32) {
        *(unsigned long *)d = high_word;
    }

    return status;
}

INTRNCVT_STATUS _ld12tod(_LDBL12 *pld12, _CRT_DOUBLE *d)
{
    return _ld12cvt(pld12, d, &DoubleFormat);
}

INTRNCVT_STATUS _ld12tof(_LDBL12 *pld12, _CRT_FLOAT *f)
{
    return _ld12cvt(pld12, f, &FloatFormat);
}

INTRNCVT_STATUS _atodbl(_CRT_DOUBLE *d, char *str)
{
    const char *end;
    _LDBL12 ld12;

    __strgtold12(&ld12, &end, str, 0, 0, 0, 0);
    return _ld12tod(&ld12, d);
}

INTRNCVT_STATUS _atoflt(_CRT_FLOAT *f, char *str)
{
    const char *end;
    _LDBL12 ld12;

    __strgtold12(&ld12, &end, str, 0, 0, 0, 0);
    return _ld12tof(&ld12, f);
}
