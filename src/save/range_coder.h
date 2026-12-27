// Dmitry Subbotin's range coder, which compresses a save file's prefix and
// contents. a table of how often each value occurs comes before the code
#ifndef SAVE_RANGE_CODER_H
#define SAVE_RANGE_CODER_H

struct ByteStream;

// the first byte of stored contents, which follow it uncompressed. a table
// never begins with it
#define RANGE_STORED 0

// compress in, which must hold exactly count bytes, into out. both must be at
// their starts, and out must have room for count + 1 bytes. it returns the
// bytes written, or 0 when they come to more than count + 1 or the save heap is
// full. a call that returns 0 can have written a few bytes past out's end
int range_compress(ByteStream *out, ByteStream *in, int count);
// start out at the beginning of its buffer with room for limit bytes. copy the
// bytes after RANGE_STORED or decode the output of range_compress. return bytes
// written, -1 if stored data does not fit or 0 on detected damage, heap
// exhaustion or decoded data above the limit. undetected damage can produce
// incorrect output
int range_decompress(ByteStream *in, ByteStream *out, unsigned int limit);

#endif
