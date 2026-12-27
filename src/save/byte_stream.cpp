// copy bytes out of a stream or append one stream to another

#include <string.h>
#include "save/byte_stream.h"

ByteStream *ByteStream::read(void *to, unsigned int size)
{
    unsigned char *from = at;
    at += size;
    if (at <= end) {
        memcpy(to, from, size);
        return this;
    }
    return 0;
}

ByteStream *ByteStream::append(ByteStream *from)
{
    unsigned char *source = from->at;
    unsigned int size = source < from->end ? from->end - source : 0;
    unsigned char *to = at;
    at += size;
    if (at <= end) {
        memcpy(to, source, size);
        from->at = from->end;
        return this;
    }
    return 0;
}
