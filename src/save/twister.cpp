// the Mersenne Twister, as Matsumoto and Nishimura's reference code has it

#include "save/twister.h"

#define SEED_MULTIPLIER 1812433253UL
// on refill, mix each word with the word this many positions ahead
#define TWISTER_MIDDLE 397
#define MATRIX_A 0x9908b0dfUL
#define UPPER_MASK 0x80000000UL
#define LOWER_MASK 0x7fffffffUL
static inline unsigned long twist(unsigned long u, unsigned long v)
{
    unsigned long bits = (u & UPPER_MASK) | (v & LOWER_MASK);
    return (bits >> 1) ^ (v & 1UL ? MATRIX_A : 0UL);
}

void twister_seed(Twister *twister, unsigned long seed)
{
    twister->state[0] = seed;
    for (int i = 1; i < TWISTER_WORDS; i++) {
        twister->state[i] = SEED_MULTIPLIER * (twister->state[i - 1] ^
                                               (twister->state[i - 1] >> 30)) +
                            i;
    }
    twister->left = 1;
}

void twister_refill(Twister *twister)
{
    unsigned long *word = twister->state;

    twister->left = TWISTER_WORDS;
    twister->next = twister->state;

    for (int i = TWISTER_WORDS - TWISTER_MIDDLE + 1; --i; word++) {
        *word = word[TWISTER_MIDDLE] ^ twist(word[0], word[1]);
    }
    // the word TWISTER_MIDDLE positions ahead wraps to the start of state. this
    // refill already updated that word
    for (int i = TWISTER_MIDDLE; --i; word++) {
        *word = word[TWISTER_MIDDLE - TWISTER_WORDS] ^ twist(word[0], word[1]);
    }
    *word = word[TWISTER_MIDDLE - TWISTER_WORDS] ^
            twist(word[0], twister->state[0]);
}
