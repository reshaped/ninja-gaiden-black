// buffer cursor for the range coder's reads and writes
#ifndef SAVE_BYTE_STREAM_H
#define SAVE_BYTE_STREAM_H

// an overrun moves at past end. get then returns -1 and both read and append
// return null
struct ByteStream {
    unsigned char *start;
    unsigned char *at; // the next byte read or written
    unsigned char *end;

    // write c, with no test of `end`
    void put(unsigned char c)
    {
        *at++ = c;
    }
    // take the next byte, or return -1 when none is left
    int get()
    {
        return at < end ? *at++ : -1;
    }
    // copy the next size bytes to `to`, and return this stream. when fewer
    // are left, copy nothing, overrun this stream and return null
    ByteStream *read(void *to, unsigned int size);
    // move the rest of `from` into this stream, and return this stream. when
    // it doesn't fit, copy nothing, overrun this stream, leave `from` as it
    // is and return null
    ByteStream *append(ByteStream *from);
};

#endif
