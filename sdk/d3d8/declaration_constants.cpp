// commands to load constants from a vertex shader declaration

#include <string.h>
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/vertex_shader.h"

// the constants one NV097_SET_TRANSFORM_CONSTANT command takes at most
#define TRANSFORM_CONSTANTS_MOST 8
// no byte-sized address can equal this sentinel plus one, so the first token
// always sends its address
#define NO_LAST_ADDRESS 0xdeadbeef

// a constants token is followed by the words of its constants. its address
// is sent unless it is one past the address of the token before
unsigned int __stdcall
declaration_constants_write(const unsigned int *declaration, unsigned int *put)
{
    unsigned int last_address = NO_LAST_ADDRESS;
    unsigned int words = 0;
    unsigned int token = *declaration++;
    while (token != DECLARATION_END) {
        if ((token & DECLARATION_TOKEN_KIND) == DECLARATION_TOKEN_CONSTANTS) {
            unsigned int count = DECLARATION_CONSTANT_COUNT(token);
            unsigned int address = DECLARATION_CONSTANT_ADDRESS(token);
            // @bug logic: the code omits the load address when a token address
            // is one past the previous token address, but the chip load address
            // has advanced by the number of constants in that previous token.
            // after a token with zero or multiple constants, the next token
            // loads its constants at the wrong address
            if (address != last_address + 1) {
                if (put) {
                    put[0] = PUSH_COMMAND(NV097_SET_TRANSFORM_CONSTANT_LOAD, 1);
                    put[1] = address;
                    put += 2;
                }
                words += 2;
            }
            last_address = address;
            do {
                unsigned int n = count;
                if (n >= TRANSFORM_CONSTANTS_MOST) {
                    n = TRANSFORM_CONSTANTS_MOST;
                }
                if (put) {
                    *put++ = PUSH_COMMAND(0, n * VERTEX_CONSTANT_WORDS) +
                             NV097_SET_TRANSFORM_CONSTANT;
                    memcpy(put, declaration,
                           n * VERTEX_CONSTANT_WORDS * sizeof(unsigned int));
                    put += n * VERTEX_CONSTANT_WORDS;
                }
                declaration += n * VERTEX_CONSTANT_WORDS;
                words += 1 + n * VERTEX_CONSTANT_WORDS;
                count -= n;
            } while (count);
        }
        token = *declaration++;
    }
    return words;
}
