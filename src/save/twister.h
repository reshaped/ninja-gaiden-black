// the Mersenne Twister, MT19937, which draws a save file's key and the mask
// laid over its contents
#ifndef SAVE_TWISTER_H
#define SAVE_TWISTER_H

#define TWISTER_WORDS 624

struct Twister {
    unsigned long state[TWISTER_WORDS];
    int left; // the words not yet drawn, plus 1
    unsigned long *next; // the next word to draw, while left is above 1
};

void twister_seed(Twister *twister, unsigned long seed);
// make the next TWISTER_WORDS words, as twister_next does when it runs out
void twister_refill(Twister *twister);

#define TEMPERING_SHIFT_U 11
#define TEMPERING_SHIFT_S 7
#define TEMPERING_SHIFT_T 15
#define TEMPERING_SHIFT_L 18
#define TEMPERING_MASK_B 0x9d2c5680UL
#define TEMPERING_MASK_C 0xefc60000UL
// draw the next word
inline unsigned long twister_next(Twister *twister)
{
    if (--twister->left == 0) {
        twister_refill(twister);
    }
    unsigned long y = *twister->next++;
    y ^= y >> TEMPERING_SHIFT_U;
    y ^= (y << TEMPERING_SHIFT_S) & TEMPERING_MASK_B;
    y ^= (y << TEMPERING_SHIFT_T) & TEMPERING_MASK_C;
    y ^= y >> TEMPERING_SHIFT_L;
    return y;
}

#endif
