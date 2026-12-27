#include <string.h>
#include "game/boot.h"
#include "text/texts.h"

char text_section_buffers[TEXT_SECTION_SLOTS][TEXT_SECTION_BYTES];

char *text_section_copy(unsigned char slot, const char *text)
{
    unsigned int section = language;
    unsigned int sections = 1;
    if (!text) {
        return 0;
    }
    for (const char *feed = strchr(text, '\f'); feed;
         feed = strchr(feed + 1, '\f')) {
        sections++;
    }
    if (section >= sections) {
        section = sections - 1;
    }
    const char *from = text;
    // @hack redundant: the separator count already guarantees a match
    for (unsigned int i = 0; i < section && from; i++) {
        from = strchr(from, '\f');
        if (from) {
            from++;
        }
    }
    // @bug memory: an empty last section starts at the terminator.
    // skipping it reads past the input string
    while (*from == 0) {
        from++;
    }
    char *to = text_section_buffers[slot];
    for (unsigned int i = 0; i < TEXT_SECTION_BYTES; i++) {
        if (*from == 0 || *from == '\f') {
            break;
        }
        *to++ = *from++;
    }
    // @bug memory: a full-length copy puts this terminator at the start
    // of the next slot. on the last slot it lands past the buffer array
    *to = 0;
    return text_section_buffers[slot];
}
