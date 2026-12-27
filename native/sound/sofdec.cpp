// TMPGEXS IDCPREC extends the DC coefficient of each intra block to 11 bits.
// MPEG-1 decoders that ignore this tag reconstruct eight times the intended
// contrast. Follow sdk/sofdec/mpv/{header,vlc,slice,block}.c to convert only
// the intra DC codes. Keep motion vectors, quantizers, AC data and timing.
#include "sound/sofdec.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdlib>
#include <initializer_list>
#include <utility>
#include <stdexcept>
#include <string_view>

namespace ngb::movie
{
namespace
{
using Bytes = std::span<const uint8_t>;

struct Bits {
    Bytes bytes;
    size_t position = 0;

    // At most 24 bits, with zero lookahead at a slice boundary. Only
    // consumed bits have to be present, even in a short final VLC.
    unsigned peek(unsigned count) const
    {
        size_t i = position / 8;
        if (bytes.size() - i >= 4) {
            unsigned word = unsigned(bytes[i]) << 24 |
                            unsigned(bytes[i + 1]) << 16 |
                            unsigned(bytes[i + 2]) << 8 | bytes[i + 3];
            return (word << (position % 8)) >> (32 - count);
        }
        unsigned word = 0;
        for (unsigned n = 0; n < 4 && i + n < bytes.size(); ++n) {
            word |= unsigned(bytes[i + n]) << (24 - n * 8);
        }
        return (word << (position % 8)) >> (32 - count);
    }

    void skip(unsigned count)
    {
        if (count > bytes.size() * 8 - position) {
            throw std::runtime_error("truncated Sofdec slice");
        }
        position += count;
    }

    unsigned get(unsigned count)
    {
        auto value = peek(count);
        skip(count);
        return value;
    }
};

struct Writer {
    std::vector<uint8_t> &out;
    unsigned word = 0, pending = 0;

    void write(unsigned value, unsigned count)
    {
        word = (word << count) | value;
        pending += count;
        while (pending >= 8) {
            pending -= 8;
            out.push_back(uint8_t(word >> pending));
        }
    }

    void copy(Bits &source, size_t end)
    {
        while (source.position < end) {
            unsigned n = unsigned(std::min<size_t>(24, end - source.position));
            write(source.get(n), n);
        }
    }
};

struct Code {
    unsigned value, bits;
};

// mpv_make_dc_size_luminance_precise_table and its chroma counterpart.
// Each entry is the VLC prefix and length for a differential of that size.
constexpr Code luma[] = {{4, 3},   {0, 2},   {1, 2},   {5, 3},
                         {6, 3},   {14, 4},  {30, 5},  {62, 6},
                         {126, 7}, {254, 8}, {510, 9}, {511, 9}};
constexpr Code chroma[] = {{0, 2},   {1, 2},   {2, 2},     {6, 3},
                           {14, 4},  {30, 5},  {62, 6},    {126, 7},
                           {254, 8}, {510, 9}, {1022, 10}, {1023, 10}};

struct Predictor {
    int precise = 1024;
    int standard = 128;

    // mpv_decode_intra_block_precise accumulates signed differentials
    // in the full-precision domain, starting at mpv_reset_dc_predictors.
    void convert(Bits &in, Writer &out, const Code (&table)[12])
    {
        auto prefix = in.peek(10);
        unsigned size = 0;
        for (auto code : table) {
            if ((prefix >> (10 - code.bits)) == code.value) {
                in.skip(code.bits);
                break;
            }
            ++size;
        }
        if (size) {
            int value = int(in.get(size));
            if (value < (1 << (size - 1))) {
                value -= (1 << size) - 1;
            }
            precise += value;
            if (precise < 0 || precise > 2047) {
                throw std::runtime_error("Sofdec DC predictor out of range");
            }
        }
        // Round absolute predictors before differencing. Rounding deltas
        // would accumulate visible color errors along each row of blocks.
        int next = std::clamp((precise + 4) / 8, 0, 255);
        int delta = next - standard;
        standard = next;
        auto n = std::bit_width(unsigned(std::abs(delta)));
        auto code = table[n];
        out.write(code.value, code.bits);
        if (n) {
            out.write(unsigned(delta < 0 ? delta + (1 << n) - 1 : delta), n);
        }
    }
};

// A prefix selects the last range whose lower bound it reaches. Expand
// the ranges once, not inside each coefficient and motion-vector loop.
template <unsigned bits, typename T = uint8_t>
consteval auto prefixes(std::initializer_list<std::pair<unsigned, T>> ranges)
{
    std::array<T, 1U << bits> table{};
    unsigned i = 0;
    T value{};
    for (auto [start, next] : ranges) {
        while (i < start) {
            table[i++] = value;
        }
        value = next;
    }
    while (i < table.size()) {
        table[i++] = value;
    }
    return table;
}

// mpv_make_first_coefficient_table and block_cases_impl.h. Lengths include
// the sign. The first non-intra coefficient has a special two-bit form.
void coefficients(Bits &in, bool intra)
{
    constexpr unsigned escape = 20, end = 2;
    static constexpr auto length = prefixes<12>({{1, 17},
                                                 {2, 16},
                                                 {4, 15},
                                                 {8, 14},
                                                 {16, 13},
                                                 {32, 11},
                                                 {64, escape},
                                                 {128, 8},
                                                 {256, 7},
                                                 {512, 9},
                                                 {640, 6},
                                                 {1024, 5},
                                                 {1536, 4},
                                                 {2048, end},
                                                 {3072, 3}});
    unsigned count = 0;
    if (!intra && in.peek(1)) {
        in.skip(2);
        ++count;
    }
    for (;;) {
        unsigned bits = length[in.peek(12)];
        if (bits == end) {
            in.skip(end);
            return;
        }
        if (!bits || ++count > (intra ? 63U : 64U)) {
            throw std::runtime_error("invalid Sofdec DCT block");
        }
        if (bits == escape) {
            in.skip(12); // escape and run
            if (!(in.get(8) & 127)) {
                in.skip(8);
            }
        } else {
            in.skip(bits);
        }
    }
}

bool adjacent(Bits &in)
{
    static constexpr auto length = prefixes<11>({{24, 11},
                                                 {36, 10},
                                                 {48, 8},
                                                 {96, 7},
                                                 {128, 5},
                                                 {256, 4},
                                                 {512, 3},
                                                 {1024, 1}});
    bool skipped = false;
    for (;;) {
        unsigned p = in.peek(11);
        if (p == 8 || p == 15) { // address escape or stuffing
            skipped |= p == 8;
            in.skip(11);
            continue;
        }
        if (!length[p]) {
            throw std::runtime_error("invalid Sofdec macroblock increment");
        }
        in.skip(length[p]);
        return !skipped && length[p] == 1;
    }
}

enum Flags : unsigned {
    intra = 1,
    pattern = 2,
    forward = 4,
    backward = 8,
    quant = 16
};

// mpv_make_predicted_type_table and mpv_make_bidirectional_type_table
unsigned macroblock(Bits &in, unsigned type)
{
    static constexpr auto predicted =
        prefixes<6, Code>({{1, {quant | intra, 6}},
                           {2, {quant | pattern, 5}},
                           {4, {quant | forward | pattern, 5}},
                           {6, {intra, 5}},
                           {8, {forward, 3}},
                           {16, {pattern, 2}},
                           {32, {forward | pattern, 1}}});
    static constexpr auto bidirectional =
        prefixes<6, Code>({{1, {quant | intra, 6}},
                           {2, {quant | backward | pattern, 6}},
                           {3, {quant | forward | pattern, 6}},
                           {4, {quant | forward | backward | pattern, 5}},
                           {6, {intra, 5}},
                           {8, {forward, 4}},
                           {12, {forward | pattern, 4}},
                           {16, {backward, 3}},
                           {24, {backward | pattern, 3}},
                           {32, {forward | backward, 2}},
                           {48, {forward | backward | pattern, 2}}});
    if (type == 1) {
        if (in.get(1)) {
            return intra;
        }
        if (in.get(1)) {
            return intra | quant;
        }
        throw std::runtime_error("invalid Sofdec intra macroblock");
    }
    auto code = (type == 2 ? predicted : bidirectional)[in.peek(6)];
    if (!code.bits) {
        throw std::runtime_error("invalid Sofdec macroblock type");
    }
    in.skip(code.bits);
    return code.value;
}

void motion(Bits &in, unsigned f_code)
{
    static constexpr auto length = prefixes<11>({{24, 11},
                                                 {36, 10},
                                                 {48, 8},
                                                 {96, 7},
                                                 {128, 5},
                                                 {256, 4},
                                                 {512, 3},
                                                 {1024, 1}});
    for (unsigned axis = 0; axis < 2; ++axis) {
        unsigned bits = length[in.peek(11)];
        if (!f_code || !bits) {
            throw std::runtime_error("invalid Sofdec motion code");
        }
        in.skip(bits == 1 ? 1 : bits + f_code - 1);
    }
}

unsigned blocks(Bits &in)
{
    // mpv_make_pattern_table_head/tail, in ascending prefix order. We need
    // only the number of blocks, never the underlying component order.
    static constexpr auto length = prefixes<9>(
        {{2, 9}, {8, 8}, {64, 7}, {96, 6}, {128, 5}, {320, 4}, {448, 3}});
    static constexpr auto count = [] {
        constexpr unsigned patterns[] = {
            39, 27, 59, 55, 47, 31, 58, 54, 46, 30, 57, 53, 45, 29, 38, 26,
            37, 25, 43, 23, 51, 15, 42, 22, 50, 14, 41, 21, 49, 13, 35, 19,
            11, 7,  34, 18, 10, 6,  33, 17, 9,  5,  63, 3,  36, 24, 62, 2,
            61, 1,  56, 52, 44, 28, 40, 20, 48, 12, 32, 16, 8,  4,  60};
        std::array<uint8_t, 512> result{};
        unsigned p = 2;
        for (unsigned pattern : patterns) {
            unsigned width = 1U << (9 - length[p]);
            while (width--) {
                result[p++] = uint8_t(std::popcount(pattern));
            }
        }
        return result;
    }();
    auto p = in.peek(9);
    if (!length[p]) {
        throw std::runtime_error("invalid Sofdec coded block pattern");
    }
    in.skip(length[p]);
    return count[p];
}

struct Header {
    unsigned type = 0, fwd = 0, back = 0;
    unsigned macroblocks = 0;

    void read(Bytes bytes)
    {
        Bits in{bytes};
        in.skip(10);
        type = in.get(3);
        if (type < 1 || type > 3) {
            throw std::runtime_error("unsupported Sofdec picture");
        }
        in.skip(16);
        if (type > 1) {
            in.skip(1);
            fwd = in.get(3);
        }
        if (type > 2) {
            in.skip(1);
            back = in.get(3);
        }
        if ((type > 1 && !fwd) || (type > 2 && !back)) {
            throw std::runtime_error("invalid Sofdec motion range");
        }
        while (in.get(1)) {
            in.skip(8);
        }
    }

    void slice(Bytes bytes, std::vector<uint8_t> &output)
    {
        Bits in{bytes}, source{bytes};
        Writer out{output};
        if (!in.get(5)) {
            throw std::runtime_error("missing Sofdec slice quantizer");
        }
        while (in.get(1)) {
            in.skip(8);
        }
        std::array<Predictor, 3> predictors{};
        unsigned first = macroblocks;
        while (in.peek(23)) {
            // VideoToolbox input is limited to the disc's 720 by 480 raster.
            if (++macroblocks > 45 * 30) {
                throw std::runtime_error("too many Sofdec macroblocks");
            }
            bool consecutive = adjacent(in);
            unsigned flags = macroblock(in, type);
            if (flags & quant) {
                in.skip(5);
            }
            if (!consecutive || !(flags & intra)) {
                predictors = {};
            }
            if (flags & intra) {
                for (unsigned i = 0; i < 6; ++i) {
                    out.copy(source, in.position);
                    predictors[i < 4 ? 0 : i - 3].convert(
                        in, out, i < 4 ? luma : chroma);
                    source.position = in.position;
                    coefficients(in, true);
                }
            } else {
                if (flags & forward) {
                    motion(in, fwd);
                }
                if (flags & backward) {
                    motion(in, back);
                }
                unsigned coded = flags & pattern ? blocks(in) : 0;
                for (unsigned i = 0; i < coded; ++i) {
                    coefficients(in, false);
                }
            }
        }
        if (first == macroblocks) {
            throw std::runtime_error("empty Sofdec slice");
        }
        out.copy(source, in.position);
        if (out.pending) {
            out.write(0, 8 - out.pending);
        }
    }
};
// mpv_read_sequence_tags reads a seven-character name, a null byte,
// then the size and value, each eight ASCII digits. Only user data is tagged.
bool read_precision(Bytes payload, bool &enabled)
{
    constexpr std::string_view tag = "IDCPREC";
    auto at =
        std::search(payload.begin(), payload.end(), tag.begin(), tag.end());
    if (at == payload.end()) {
        return false;
    }
    payload = payload.subspan(size_t(at - payload.begin()));
    constexpr std::string_view size = "00000008";
    if (payload.size() < 24 || payload[7] ||
        !std::equal(size.begin(), size.end(), payload.begin() + 8)) {
        throw std::runtime_error("invalid Sofdec precision tag");
    }
    bool precise = false;
    for (uint8_t digit : payload.subspan(16, 8)) {
        if (digit < '0' || digit > '9') {
            throw std::runtime_error("invalid Sofdec precision value");
        }
        precise |= digit != '0';
    }
    enabled = precise;
    return true;
}
} // namespace

std::span<const uint8_t> Sofdec::picture(Bytes data)
{
    output.clear();
    Header header;
    bool enabled = precise;
    for (size_t start = 0; start < data.size();) {
        if (data.size() - start < 4 || data[start] || data[start + 1] ||
            data[start + 2] != 1) {
            throw std::runtime_error("invalid Sofdec picture boundary");
        }
        auto code = data[start + 3];
        size_t end = start + 4;
        while (end + 3 < data.size() &&
               (data[end] || data[end + 1] || data[end + 2] != 1)) {
            ++end;
        }
        if (end + 3 >= data.size()) {
            end = data.size();
        }
        auto payload = data.subspan(start + 4, end - start - 4);
        if (code == 0xb2 && read_precision(payload, enabled)) {
            if (header.type) {
                throw std::runtime_error("late Sofdec precision tag");
            }
            if (!precise && enabled) {
                output.assign(data.begin(), data.begin() + start);
            }
        } else if (enabled) {
            if (!code) {
                if (header.type) {
                    throw std::runtime_error("multiple Sofdec pictures");
                }
                header.read(payload);
            }
            if (code && code <= 0xaf) {
                if (!header.type) {
                    throw std::runtime_error("orphan Sofdec slice");
                }
                output.insert(output.end(), data.begin() + start,
                              data.begin() + start + 4);
                header.slice(payload, output);
            } else {
                output.insert(output.end(), data.begin() + start,
                              data.begin() + end);
            }
        }
        start = end;
    }
    if (enabled && !header.macroblocks) {
        throw std::runtime_error("missing Sofdec picture or slices");
    }
    precise = enabled;
    if (!precise) {
        return data;
    }
    return output;
}

} // namespace ngb::movie
