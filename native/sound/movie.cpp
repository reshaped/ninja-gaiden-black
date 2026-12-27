// MPEG-1 program streams as consumed by sdk/sofdec/mps/decode.c
#include "sound/movie.h"

#include <array>
#include <algorithm>
#include <charconv>
#include <cstring>
#include <iterator>
#include <string_view>
#include <stdexcept>
#include <utility>

namespace ngb::movie
{
namespace
{

using Bytes = std::span<const uint8_t>;

Bytes take(Bytes &bytes, size_t count)
{
    if (bytes.size() < count) {
        throw std::runtime_error("truncated movie packet");
    }
    auto result = bytes.first(count);
    bytes = bytes.subspan(count);
    return result;
}

int64_t stamp(Bytes &bytes, int prefix)
{
    auto b = take(bytes, 5);
    if (b[0] >> 4 != prefix || !(b[0] & b[2] & b[4] & 1)) {
        throw std::runtime_error("invalid MPEG timestamp");
    }
    return (int64_t(b[0] >> 1 & 7) << 30) | (b[1] << 22) | ((b[2] >> 1) << 15) |
           (b[3] << 7) | (b[4] >> 1);
}

struct Clock {
    std::optional<int64_t> previous;

    int64_t unwrap(int64_t value)
    {
        constexpr int64_t period = int64_t(1) << 33;
        if (previous) {
            value += *previous & -period;
            if (value - *previous > period / 2) {
                value -= period;
            } else if (*previous - value > period / 2) {
                value += period;
            }
        }
        previous = value;
        return value;
    }
};

// The largest NA program is 716,652,544 bytes with 9,000 pictures, one
// packet per 2 KiB sector. Bound each independent allocation so malformed
// lengths cannot turn the file limit into an unbounded index.
constexpr size_t megabyte = 1024 * 1024;
constexpr size_t max_program = 768 * megabyte;
constexpr size_t max_packets = 512 * 1024;

// A sequence, picture or group header starts with 00 00 01, a code and
// four bytes of fields. Skip straight to candidate 01 bytes.
void index_headers(std::vector<VideoHeader> &headers, Bytes data, size_t offset)
{
    while (data.size() >= 8) {
        const auto *one = static_cast<const uint8_t *>(
            std::memchr(data.data() + 2, 1, data.size() - 7));
        if (!one) {
            break;
        }
        const size_t at = one - data.data() - 2;
        const auto code = one[1];
        if (!one[-2] && !one[-1] &&
            (code == 0 || code == 0xb3 || code == 0xb8)) {
            if (headers.size() == 65536) {
                throw std::runtime_error("movie picture index too large");
            }
            const uint32_t bits =
                uint32_t(one[2]) << 24 | one[3] << 16 | one[4] << 8 | one[5];
            headers.push_back({uint32_t(offset + at), code, bits});
        }
        data = data.subspan(at + 1);
        offset += at + 1;
    }
}

template <class Read, class Visit>
void parse(size_t size, Read read, Visit visit)
{
    size_t position = 0, count = 0;
    auto next = [&](size_t n) {
        if (n > size - position) {
            throw std::runtime_error("truncated movie packet");
        }
        auto bytes = read(position, n);
        position += n;
        return bytes;
    };
    bool video = false;
    std::array<Clock, 256> presentation, decode;
    bool ended = false;
    while (position < size) {
        auto prefix = next(4);
        if (prefix[0] || prefix[1] || prefix[2] != 1) {
            throw std::runtime_error("invalid movie start code");
        }
        uint8_t id = prefix[3];
        if (id == 0xb9) {
            ended = true;
            break;
        }
        if (id == 0xba) {
            auto pack = next(8);
            if (pack[0] >> 4 != 2) {
                throw std::runtime_error("unsupported movie pack version");
            }
            continue;
        }
        auto length = next(2);
        auto payload = next(size_t(length[0] << 8 | length[1]));
        if (id == 0xbb || id == 0xbe) {
            continue;
        }
        Packet packet{};
        packet.id = id;
        if (id != 0xbf) {
            if (id != 0xbd && (id < 0xc0 || id > 0xef)) {
                throw std::runtime_error("unknown movie stream");
            }
            while (!payload.empty() && payload.front() == 0xff) {
                payload = payload.subspan(1);
            }
            if (!payload.empty() && (payload.front() >> 6) == 1) {
                take(payload, 2);
            }
            if (payload.empty()) {
                throw std::runtime_error("missing movie packet header");
            }
            int code = payload.front() >> 4;
            if (code == 2 || code == 3) {
                packet.pts = presentation[id].unwrap(stamp(payload, code));
                if (code == 3) {
                    packet.dts = decode[id].unwrap(stamp(payload, 1));
                }
            } else if (payload.front() == 0x0f) {
                take(payload, 1);
            } else {
                throw std::runtime_error("invalid movie packet header");
            }
        }
        packet.offset = position - payload.size();
        packet.bytes = payload.size();
        if (++count > max_packets) {
            throw std::runtime_error("movie packet index too large");
        }
        visit(packet, payload);
        video |= id == 0xe0 && packet.bytes;
    }
    if (!ended || !video) {
        throw std::runtime_error("incomplete movie");
    }
}

} // namespace

Program::Program(size_t bytes, Read read) : length(bytes), read(std::move(read))
{
    if (!this->read || length > max_program) {
        throw std::invalid_argument("invalid movie source");
    }
}

Program::Program(std::vector<std::byte> file)
    : length(file.size()), window(std::move(file))
{
    if (length > max_program) {
        throw std::invalid_argument("movie exceeds size limit");
    }
}

Bytes Program::view(size_t offset, size_t count)
{
    if (offset > length || count > length - offset || count > megabyte) {
        throw std::runtime_error("invalid movie read extent");
    }
    if (offset < base || offset + count > base + window.size()) {
        auto bytes = std::min(megabyte, length - offset);
        auto page = read(offset, bytes);
        if (page.size() != bytes) {
            throw std::runtime_error("short movie read");
        }
        window = std::move(page);
        base = offset;
    }
    return {reinterpret_cast<const uint8_t *>(window.data()) + (offset - base),
            count};
}

Video::Video(Program input) : input(std::move(input))
{
}

Bytes Video::sample(size_t first, size_t end)
{
    if (first >= end || end > length || end - first > 4 * megabyte) {
        throw std::runtime_error("invalid movie picture extent");
    }
    if (first >= picture_start && end - picture_start <= picture.size()) {
        return Bytes(picture).subspan(first - picture_start, end - first);
    }
    auto it =
        std::prev(std::ranges::upper_bound(ranges, first, {}, &Range::video));
    picture.clear();
    picture_start = first;
    picture.reserve(end - first);
    while (first < end) {
        auto range = *it++;
        auto next = it == ranges.end() ? end : std::min<size_t>(end, it->video);
        auto part =
            input.view(range.file + (first - range.video), next - first);
        picture.insert(picture.end(), part.begin(), part.end());
        first = next;
    }
    return picture;
}

Streams demux(Program file, std::optional<uint8_t> channel)
{
    if (channel && *channel >= 32) {
        throw std::runtime_error("invalid movie audio channel");
    }
    Streams result{Video(std::move(file)), {}, {}, {}, {}};
    auto &video = result.video;
    auto length = video.input.size();
    result.packets.reserve(length / 2048);
    video.ranges.reserve(length / 2048);
    // Up to seven bytes on either side of a packet boundary can belong
    // to a split header. Only video bytes count towards this offset.
    std::array<uint8_t, 14> boundary;
    auto visit = [&](const Packet &packet, Bytes payload) {
        result.packets.push_back(packet);
        auto id = packet.id;
        auto append = [&](auto &target, size_t limit) {
            if (payload.size() > limit - target.size()) {
                throw std::runtime_error("movie track too large");
            }
            target.insert(target.end(), payload.begin(), payload.end());
        };
        if (id == 0xe0 && !payload.empty()) {
            video.ranges.push_back(
                {uint32_t(video.length), uint32_t(packet.offset)});
            // Use the decoder's scratch space for the first pictures so
            // that starting playback doesn't reread the first window.
            if (length > megabyte &&
                video.length + payload.size() <= megabyte) {
                append(video.picture, megabyte);
            }
            const auto before = std::min<size_t>(7, video.length);
            const auto after = std::min<size_t>(7, payload.size());
            std::copy_n(payload.begin(), after, boundary.begin() + before);
            index_headers(result.headers, Bytes(boundary).first(before + after),
                          video.length - before);
            index_headers(result.headers, payload, video.length);
            if (payload.size() >= 7) {
                std::copy_n(payload.end() - 7, 7, boundary.begin());
            } else if (before + after > 7) {
                std::memmove(boundary.data(),
                             boundary.data() + before + after - 7, 7);
            }
            video.length += payload.size();
        } else if (channel && id == 0xc0 + *channel) {
            append(result.audio, 32 * megabyte);
        } else if (id == 0xbf || id == 0xbd) {
            append(result.private_data, 8 * megabyte);
        }
    };
    parse(
        length, [&](size_t at, size_t n) { return video.input.view(at, n); },
        visit);
    return result;
}

namespace
{
std::string_view string(Bytes field)
{
    auto n = std::find(field.begin(), field.end(), uint8_t{}) - field.begin();
    return {reinterpret_cast<const char *>(field.data()), size_t(n)};
}

uint32_t number(Bytes field, int base = 10)
{
    auto text = string(field);
    uint32_t value = 0;
    auto end = text.data() + text.size();
    auto converted = std::from_chars(text.data(), end, value, base);
    if (converted.ec != std::errc{} || converted.ptr != end) {
        throw std::runtime_error("invalid Sofdec metadata number");
    }
    return value;
}

struct Tag {
    std::string_view name;
    Bytes body;
};

Tag next_tag(Bytes &source)
{
    auto name = string(take(source, 8));
    auto length = take(source, 8);
    // SJ_SearchTag reads exactly seven hex digits from each field.
    if (length.back() || string(length).size() != 7) {
        throw std::runtime_error("invalid Sofdec block size");
    }
    size_t size = number(length, 16);
    return {name, take(source, size)};
}

// SJ_SearchTag assumes a complete header at the start of each record.
// Limit recursion to the three nested levels used by the SDK.
void check_tags(Bytes source, unsigned level)
{
    bool type = false;
    while (!source.empty()) {
        auto tag = next_tag(source);
        if (tag.name == "USRINFS" || tag.name == "CHDAT" ||
            tag.name == "TIMEDAT") {
            if (level >= 3) {
                throw std::runtime_error("invalid Sofdec nesting");
            }
            check_tags(tag.body, level + 1);
        } else if (tag.name == "TYPE") {
            if (tag.body.empty() || tag.body.back()) {
                throw std::runtime_error("unterminated Sofdec type");
            }
            type = true;
        } else if (tag.name == "INTIME" || tag.name == "DURTIME" ||
                   tag.name == "TUNIT" || tag.name == "CHNO") {
            auto n = number(tag.body);
            if (n > INT32_MAX || (tag.name == "TUNIT" && !n)) {
                throw std::runtime_error("invalid Sofdec metadata value");
            }
        } else if (tag.name == "CONTENT" && tag.body.size() >= 256) {
            throw std::runtime_error("Sofdec cue exceeds text buffer");
        }
    }
    if (level == 1 && !type) {
        throw std::runtime_error("missing Sofdec metadata type");
    }
}
} // namespace

Bytes metadata(Bytes source)
{
    constexpr std::array<uint8_t, 8> begin = {'C', 'R', 'I', 'T',
                                              'A', 'G', 'S', 0};
    auto start =
        std::search(source.begin(), source.end(), begin.begin(), begin.end());
    if (start == source.end()) {
        return {};
    }
    source = source.subspan(start - source.begin());
    auto tags = next_tag(source).body;
    check_tags(tags, 0);
    return tags;
}

} // namespace ngb::movie
