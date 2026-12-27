// the decimal digits of a number, and how far a value stands outside a range

#include "ui/number.h"

unsigned short number_digits_split(unsigned short *digits, unsigned int value,
                                   unsigned char count)
{
    unsigned short length = 0;
    int found = 0;
    if (!digits) {
        return 0;
    }
    if (count > NUMBER_DIGITS) {
        return 0;
    }
    unsigned int power = 1;
    unsigned int most = 9;
    for (int i = 0; i < count - 1; i++) {
        power *= 10;
        most += power * 9;
    }
    if (value > most) {
        value = most;
    }
    int i = count - 1;
    // @hack redundant: i tested before the loop that tests it again
    if (i >= 0) {
        // @hack redundant: counting down n gives the same length as i + 1
        for (short n = i + 1; i >= 0; i--, n--) {
            digits[i] = value / power;
            value -= digits[i] * power;
            power /= 10;
            // @hack redundant: a test of length could replace found
            if (!found && (digits[i] > 0 || i == 0)) {
                length = n;
                found = 1;
            }
        }
    }
    return length;
}

float range_fade(short value, short start, short end, short span)
{
    float result;
    if (value > start && value < end) {
        result = 1.0F;
    } else {
        float fade;
        if (value <= start) {
            fade = (float)(start - value) / span;
        } else {
            fade = (float)(value - end) / span;
        }
        if (fade > 1.0F) {
            fade = 1.0F;
        } else if (fade < 0.0F) {
            fade = 0.0F;
        }
        result = 1.0F - fade;
    }
    return result;
}
