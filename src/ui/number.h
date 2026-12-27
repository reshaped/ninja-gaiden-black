// the decimal digits of a number, and how far a value stands outside a range
#ifndef UI_NUMBER_H
#define UI_NUMBER_H

#define NUMBER_DIGITS 9 // the most digits a number is split into

// write count decimal digits, units first. fill with nines on overflow. return
// the number of digits without leading zeros. if count exceeds NUMBER_DIGITS,
// return 0 without writing
unsigned short number_digits_split(unsigned short *digits, unsigned int value,
                                   unsigned char count);
// 1 for a value from start to end. outside them it falls to 0 over a distance
// of span, which must be above 0
float range_fade(short value, short start, short end, short span);

#endif
