// SUDPS block lookup and flags

#include <stdlib.h>
#include <string.h>
#include "sofdec/sud.h"
#include "sofdec/sud/text.inc"

// after the SUDPS tag, a two-digit number precedes the flag bytes. a set flag
// contains its letter
#define SUDPS_TAG_SIZE 8
#define NUMBER_SIZE 2
#define NUMBER_OFFSET 0x10
#define FLAG_D_OFFSET 0x12
#define FLAG_C_OFFSET 0x13
#define FLAG_I_OFFSET 0x14

const char *sud_version = NULL; // nothing reads it

int sud_init_count = 0; // 1 once sud_init has run

int sud_has_flag_d(unsigned char *sudps, int size)
{
    if (sudps == NULL || size < 0) {
        return 0;
    }
    return strncmp((char *)sudps + FLAG_D_OFFSET, FLAG_D_TEXT, 1) == 0;
}

int sud_has_flag_c(unsigned char *sudps, int size)
{
    if (sudps == NULL || size < 0) {
        return 0;
    }
    return strncmp((char *)sudps + FLAG_C_OFFSET, FLAG_C_TEXT, 1) == 0;
}

int sud_has_flag_i(unsigned char *sudps, int size)
{
    char number[NUMBER_SIZE];
    if (sudps == NULL || size < 0) {
        return 0;
    }
    memcpy(number, sudps + NUMBER_OFFSET, sizeof(number));
    // @bug memory: atoi reads past the two unterminated digits. they occupy the
    // low half of the sudps argument slot, followed by the upper pointer bytes
    // and then size. a trailing run of digits containing a nonzero digit can
    // make 00 pass the check
    //
    // @hack type: the test compares an unsigned conversion of atoi(number)
    // against 1
    if ((unsigned int)atoi(number) < 1) {
        return 0;
    }
    return strncmp((char *)sudps + FLAG_I_OFFSET, FLAG_I_TEXT, 1) == 0;
}

void sud_init(void)
{
    if (sud_init_count < 1) {
        sud_version = SUD_VERSION_TEXT;
        sud_init_count++;
    }
}

void sud_find_sudps(unsigned char *data, int size, unsigned char **sudps,
                    int *sudps_size)
{
    // @hack redundant: at and i advance together, keeping at equal to data + i
    unsigned char *at = data;
    int i;
    *sudps = NULL;
    *sudps_size = 0;
    if (data == NULL || size <= 0) {
        return;
    }
    // @bug memory: comparing a tag near the end can read up to seven bytes past
    // the buffer. any matching tag counts as a full block even if the remaining
    // bytes are missing
    for (i = 0; i < size; i++, at++) {
        // @hack redundant: both comparisons test the first byte
        if (memcmp(at, SUDPS_TAG_START_TEXT, 1) == 0 &&
            memcmp(at, SUDPS_TAG_TEXT, SUDPS_TAG_SIZE) == 0) {
            int found_size;
            int pass;
            // @hack spelling: a single loop iteration tests at for null. it
            // always sets found_size to SUD_SUDPS_SIZE
            for (pass = 0; pass < 1; pass++) {
                found_size = at != NULL ? SUD_SUDPS_SIZE : 0;
            }
            *sudps = at;
            *sudps_size = found_size;
        }
    }
}
