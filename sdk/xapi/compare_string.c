// wide string comparison using a table of character weights

#include <winbase.h>
#include <winerror.h>
#include <winnls.h>
#include <winnt.h>
#include "xboxkrnl/types.h"
#include "xapi/compare_string/text.inc"

// a weight's kind, above its low 16 bits. a word sort passes over a character
// with WEIGHT_WORD_SKIP, but no weight of XapiSortWeights has it
#define WEIGHT_WORD_SKIP 0x10000
#define WEIGHT_SYMBOL 0x20000
#define WEIGHT_LOWER_CASE 0x80000
#define WEIGHT_CAPITAL 0x100000

// word sort uses these flags to index XapiSortResults. they track which strings
// skipped a character and which skip came first. for simultaneous skips, the
// smaller weight wins
#define SKIPPED_A 0x1
#define SKIPPED_B 0x2
#define SKIPPED_A_FIRST 0x4
#define SKIPPED_B_FIRST 0x8

// the CSTR_ result of each state, for strings that don't differ otherwise
unsigned long XapiSortResults[12] = {
#include "xapi/compare_string/XapiSortResults.inc"
};

// nothing reads this copy of XapiAlternateTitleDriveW
STRING XapiAlternateTitleDriveWCopy = {
    sizeof(ALTERNATE_TITLE_DATA_DRIVE_TEXT) - 1,
    sizeof(ALTERNATE_TITLE_DATA_DRIVE_TEXT), ALTERNATE_TITLE_DATA_DRIVE_TEXT};

// the character's low byte selects its kind and sort order within that kind
unsigned long XapiSortWeights[256] = {
#include "xapi/compare_string/XapiSortWeights.inc"
};

// nothing reads this copy of XapiSortResults
unsigned long XapiSortResultsCopy[12] = {
#include "xapi/compare_string/XapiSortResultsCopy.inc"
};

int __stdcall CompareStringW(unsigned long flags, const WCHAR *a, int a_length,
                             const WCHAR *b, int b_length)
{
    unsigned long state = 0;
    BOOL word_sort = !(flags & SORT_STRINGSORT);
    unsigned long ignore_case = flags & NORM_IGNORECASE;
    unsigned long ignore_symbols = flags & NORM_IGNORESYMBOLS;
    unsigned long weight_a;
    unsigned long weight_b;
    WCHAR byte_a;
    WCHAR byte_b;

    if (!a || !b || a_length < -1 || b_length < -1) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    // @hack spelling: test a_length before the do loop. after each skip of b,
    // use goto to reach the end of the loop body. a while loop with continue
    // could replace both
    if (a_length == 0) {
        goto done;
    }
    do {
        if (b_length == 0) {
            break;
        }
        if (*a == 0) {
            if (*b == 0) {
                return XapiSortResults[state];
            }
            return CSTR_LESS_THAN;
        }
        if (*b == 0) {
            return CSTR_GREATER_THAN;
        }
        byte_a = (unsigned char)*a;
        byte_b = (unsigned char)*b;
        weight_a = XapiSortWeights[byte_a];
        weight_b = XapiSortWeights[byte_b];
        if (word_sort) {
            if (weight_a & WEIGHT_WORD_SKIP) {
                if (weight_b & WEIGHT_WORD_SKIP) {
                    if (weight_a < weight_b) {
                        state = SKIPPED_A_FIRST | SKIPPED_A | SKIPPED_B;
                    } else if (weight_a > weight_b) {
                        state = SKIPPED_B_FIRST | SKIPPED_A | SKIPPED_B;
                    }
                    a++;
                    a_length--;
                    b++;
                    b_length--;
                    goto advanced_b;
                }
                if (state == 0) {
                    state = SKIPPED_A_FIRST;
                }
                state |= SKIPPED_A;
                a++;
                a_length--;
                continue;
            }
            if (weight_b & WEIGHT_WORD_SKIP) {
                if (state == 0) {
                    state = SKIPPED_B_FIRST;
                }
                state |= SKIPPED_B;
                b++;
                b_length--;
                goto advanced_b;
            }
        }
        if (ignore_symbols) {
            if (weight_a & WEIGHT_SYMBOL) {
                a++;
                a_length--;
                continue;
            }
            if (weight_b & WEIGHT_SYMBOL) {
                b++;
                b_length--;
                goto advanced_b;
            }
        }
        // a capital is weighed as the small letter 0x20 above it
        if (ignore_case) {
            if (weight_a & WEIGHT_CAPITAL) {
                weight_a = (byte_a + ('a' - 'A')) | WEIGHT_LOWER_CASE;
            }
            if (weight_b & WEIGHT_CAPITAL) {
                weight_b = (byte_b + ('a' - 'A')) | WEIGHT_LOWER_CASE;
            }
        }
        if (weight_a < weight_b) {
            return CSTR_LESS_THAN;
        }
        if (weight_a > weight_b) {
            return CSTR_GREATER_THAN;
        }
        a++;
        a_length--;
        b++;
        b_length--;
    advanced_b:;
    } while (a_length != 0);
done:
    if (a_length == 0 && b_length == 0) {
        return XapiSortResults[state];
    }
    // @bug logic: the string whose count runs out first is the greater, though
    // one that ends in a null first is the less. lstrcmpW, the game's one
    // caller, gives no counts
    return a_length == 0 ? CSTR_GREATER_THAN : CSTR_LESS_THAN;
}
