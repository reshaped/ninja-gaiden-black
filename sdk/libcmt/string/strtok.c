#include <limits.h>
#include <string.h>
#include "libcmt/mtdll.h"

#define BYTE_SET_SIZE ((UCHAR_MAX + 1) / 8)
#define BYTE_SET_HAS(set, c) ((set)[(c) >> 3] & (1 << ((c) & 7)))

char *strtok(char *string, const char *delimiters)
{
    unsigned char *at;
    unsigned char *token;
    const unsigned char *delimiter = (const unsigned char *)delimiters;
    unsigned char delimiter_set[BYTE_SET_SIZE];
    int i;
    struct _tiddata *thread = _getptd();

    for (i = 0; i < BYTE_SET_SIZE; i++) {
        delimiter_set[i] = 0;
    }

    // @hack redundant: the loop includes the terminating null of delimiters in
    // delimiter_set. strtok checks the end of the input string separately
    do {
        delimiter_set[*delimiter >> 3] |= 1 << (*delimiter & 7);
    } while (*delimiter++);

    if (string) {
        at = (unsigned char *)string;
    } else {
        at = thread->token;
    }

    while (BYTE_SET_HAS(delimiter_set, *at) && *at) {
        at++;
    }

    token = at;

    for (; *at; at++) {
        if (BYTE_SET_HAS(delimiter_set, *at)) {
            *at++ = '\0';
            break;
        }
    }

    thread->token = at;

    if (token == at) {
        return NULL;
    }

    return (char *)token;
}
