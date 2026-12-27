// Subbotin's range coder, and save_heap_free. coded bytes hold a table of how
// often each value occurs, then the code, which an end mark closes. a table
// with a count for every value begins with TABLE_ALL. other tables begin with
// the number of values listed, followed by those values, each with its count

#include <string.h>
#include "save/byte_stream.h"
#include "save/range_coder.h"
#include "save/save_file.h"
#include "system/heap.h"

// the symbols are a byte's values, then the end mark
#define RANGE_VALUES 0x100
#define RANGE_END_MARK RANGE_VALUES
#define RANGE_SYMBOLS (RANGE_VALUES + 1)
#define RANGE_FULL 0xffffffff
#define RANGE_TOP_SHIFT 24
// once low and low + range differ only below RANGE_TOP, their top byte is
// settled, and the coder shifts it out
#define RANGE_TOP (1U << RANGE_TOP_SHIFT)
// below RANGE_BOTTOM, shorten the range to end at the next multiple of
// RANGE_BOTTOM above low. this also fixes the top byte
#define RANGE_BOTTOM (1U << 16)

#define TABLE_ALL 0xff
#define TABLE_COUNT_MOST 0xff
// largest count whose scaled value fits in 32 bits
#define COUNT_MOST 0xffffff

// low and range follow the encoder's. code is the last 4 bytes read, and lies
// from low to low + range
struct RangeDecoder {
    unsigned int low;
    unsigned int code;
    unsigned int range;
    ByteStream *in;

    void start(ByteStream *stream);
    void decode(unsigned int start, unsigned int size);
    // divide the range into total parts and return the index containing code
    unsigned int scale(unsigned int total)
    {
        return (code - low) / (range /= total);
    }
};
// any number from low to low + range codes the symbols so far
struct RangeEncoder {
    unsigned int low;
    unsigned int range;
    ByteStream *out;

    void encode(unsigned int start, unsigned int size, unsigned int total);
};

// read a byte into *c. with none left, return false and overrun the stream
static inline bool stream_read_byte(ByteStream *stream, unsigned char *c)
{
    if (stream->at < stream->end) {
        *c = *stream->at++;
        return true;
    }
    if (stream->at == stream->end) {
        stream->at++;
    }
    return false;
}
// the bytes before stream's place, or -1 once it has overrun
static inline int stream_length(ByteStream *stream)
{
    return stream->at <= stream->end ? stream->at - stream->start : -1;
}
static inline ByteStream *stream_if_intact(ByteStream *stream)
{
    return stream->at <= stream->end ? stream : 0;
}

int range_compress(ByteStream *out, ByteStream *in, int count)
{
    unsigned int *counts = save_heap_new<unsigned int>(RANGE_SYMBOLS);
    if (!counts) {
        return 0;
    }
    memset(counts, 0, RANGE_VALUES * sizeof(unsigned int));
    for (int i = 0; i < count; i++) {
        unsigned char c;
        if (!stream_read_byte(in, &c)) {
            heap_free(save_heap, counts);
            return 0;
        }
        counts[c]++;
    }
    unsigned int most = 0;
    int used = 0;
    for (int i = 0; i < RANGE_VALUES; i++) {
        if (counts[i] > 0) {
            used++;
            if (counts[i] > most) {
                most = counts[i];
            }
        }
    }
    int entries_size = used * 2 < RANGE_VALUES ? used * 2 : RANGE_VALUES;
    if (count <= entries_size) {
        heap_free(save_heap, counts);
        return 0;
    }
    if (most > COUNT_MOST) {
        // @bug memory: counts isn't freed. no save is big enough to get here
        return 0;
    }
    // each count rounds up, so that no value that occurs is counted 0
    if (most > TABLE_COUNT_MOST) {
        for (int i = 0; i < RANGE_VALUES; i++) {
            if (counts[i] > 1) {
                counts[i] = (counts[i] * TABLE_COUNT_MOST + most - 1) / most;
            }
        }
    }
    if (used * 2 >= RANGE_VALUES) {
        out->put(TABLE_ALL);
        for (int i = 0; i < RANGE_VALUES; i++) {
            out->put((unsigned char)counts[i]);
        }
    } else {
        out->put((unsigned char)used);
        for (int i = 0; i < RANGE_VALUES; i++) {
            if (counts[i] > 0) {
                out->put((unsigned char)i);
                out->put((unsigned char)counts[i]);
            }
        }
    }
    counts[RANGE_END_MARK] = 1;
    // starts[i] sums the counts before i, and starts[RANGE_SYMBOLS] sums all
    unsigned int *starts = save_heap_new<unsigned int>(RANGE_SYMBOLS + 1);
    if (!starts) {
        heap_free(save_heap, counts);
        return 0;
    }
    starts[0] = 0;
    for (int i = 0; i < RANGE_SYMBOLS; i++) {
        starts[i + 1] = starts[i] + counts[i];
    }
    in->at = in->start;
    RangeEncoder encoder;
    encoder.out = out;
    encoder.low = 0;
    encoder.range = RANGE_FULL;
    // @bug memory: the output limit is checked only between values. the last
    // code, end marker and four bytes of low can overrun it
    for (;;) {
        unsigned char c;
        if (!stream_read_byte(in, &c) || !stream_if_intact(out)) {
            break;
        }
        encoder.encode(starts[c], counts[c], starts[RANGE_SYMBOLS]);
    }
    encoder.encode(starts[RANGE_END_MARK], counts[RANGE_END_MARK],
                   starts[RANGE_SYMBOLS]);
    for (int i = 0; i < sizeof(encoder.low); i++) {
        encoder.out->put((unsigned char)(encoder.low >> RANGE_TOP_SHIFT));
        encoder.low <<= 8;
    }
    int size = stream_length(out);
    int result = size > 0 && count + 1 >= size ? size : 0;
    heap_free(save_heap, starts);
    heap_free(save_heap, counts);
    return result;
}

int range_decompress(ByteStream *in, ByteStream *out, unsigned int limit)
{
    // @hack redundant: symbol's and last's first values, reset by the search
    int symbol = 0;
    int last = RANGE_END_MARK;
    int first = in->get();
    if (first == RANGE_STORED) {
        if (stream_if_intact(in)) {
            out->append(in);
            return stream_length(out);
        }
        return 0;
    }
    unsigned char *counts = save_heap_new<unsigned char>(RANGE_SYMBOLS);
    if (!counts) {
        return 0;
    }
    if (first == TABLE_ALL) {
        in->read(counts, RANGE_VALUES);
    } else if (first >= 1 && first < RANGE_VALUES / 2) {
        memset(counts, 0, RANGE_VALUES);
        for (int n = first; n > 0; n--) {
            int value = in->get();
            // @bug memory: truncated input leaves value at -1. the write falls
            // one byte before counts, in the unused HeapBlock.pad_c
            counts[value] = in->get();
        }
    } else {
        heap_free(save_heap, counts);
        return 0;
    }
    counts[RANGE_END_MARK] = 1;
    unsigned int *starts = save_heap_new<unsigned int>(RANGE_SYMBOLS + 1);
    if (!starts) {
        heap_free(save_heap, counts);
        return 0;
    }
    starts[0] = 0;
    for (int i = 0; i < RANGE_SYMBOLS; i++) {
        starts[i + 1] = starts[i] + counts[i];
    }
    RangeDecoder decoder;
    decoder.start(in);
    unsigned int count = 0;
    while (stream_if_intact(in)) {
        unsigned int target = decoder.scale(starts[RANGE_SYMBOLS]);
        if (target >= starts[RANGE_SYMBOLS]) {
            break;
        }
        // the symbol is the last whose start is at most target
        symbol = 0;
        last = RANGE_END_MARK;
        while (symbol < last) {
            int middle = (symbol + last) / 2;
            if (starts[middle + 1] <= target) {
                symbol = middle + 1;
            } else {
                last = middle;
            }
        }
        // @hack spelling: a goto jumps past count = 0. a result separate from
        // count would need no such goto
        if (symbol == RANGE_END_MARK) {
            goto done;
        }
        // @hack redundant: the test above already makes symbol >=
        // RANGE_END_MARK false
        //
        // @hack spelling: count = 0 and a goto appear where a break could
        if (count >= limit || symbol >= RANGE_END_MARK) {
            count = 0;
            goto done;
        }
        out->put((unsigned char)symbol);
        decoder.decode(starts[symbol], counts[symbol]);
        count++;
    }
    count = 0;
done:
    heap_free(save_heap, starts);
    heap_free(save_heap, counts);
    return count;
}

void save_heap_free(void *memory)
{
    if (save_heap) {
        heap_free(save_heap, memory);
    }
}

void RangeEncoder::encode(unsigned int start, unsigned int size,
                          unsigned int total)
{
    low += start * (range /= total);
    range *= size;
    while ((low ^ (low + range)) < RANGE_TOP) {
        out->put((unsigned char)(low >> RANGE_TOP_SHIFT));
        range <<= 8;
        low <<= 8;
    }
    while (range < RANGE_BOTTOM) {
        out->put((unsigned char)(low >> RANGE_TOP_SHIFT));
        range = -low & (RANGE_BOTTOM - 1);
        range <<= 8;
        low <<= 8;
    }
}

void RangeDecoder::start(ByteStream *stream)
{
    in = stream;
    code = 0;
    low = 0;
    range = RANGE_FULL;
    for (int i = 0; i < sizeof(code); i++) {
        code = (code << 8) | (unsigned char)in->get();
    }
}

void RangeDecoder::decode(unsigned int start, unsigned int size)
{
    unsigned int width = range;
    low += start * width;
    range = width * size;
    while ((low ^ (low + range)) < RANGE_TOP) {
        code = (code << 8) | (unsigned char)in->get();
        range <<= 8;
        low <<= 8;
    }
    while (range < RANGE_BOTTOM) {
        code = (code << 8) | (unsigned char)in->get();
        range = -low & (RANGE_BOTTOM - 1);
        range <<= 8;
        low <<= 8;
    }
}
