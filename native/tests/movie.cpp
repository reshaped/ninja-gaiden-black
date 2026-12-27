// The movie index and the samples it hands to the decoder, without a disc.
#include "sound/movie.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <stdexcept>

namespace
{
using namespace ngb::movie;
using File = std::vector<std::byte>;

void packet(File &file, uint8_t id, std::span<const uint8_t> data)
{
    assert(data.size() < 65535);
    const auto length = data.size() + 1;
    file.insert(file.end(),
                {std::byte{}, std::byte{}, std::byte{1}, std::byte{id},
                 std::byte(length >> 8), std::byte(length), std::byte{0x0f}});
    for (auto byte : data) {
        file.push_back(std::byte(byte));
    }
}

void end(File &file)
{
    file.insert(file.end(),
                {std::byte{}, std::byte{}, std::byte{1}, std::byte{0xb9}});
}

template <class F> void refuses(F call)
{
    try {
        call();
    } catch (const std::runtime_error &) {
        return;
    }
    assert(false);
}

// A header and even its start code can straddle packets with sound between
// them. Include a picture, a group and a sequence, and a code to skip.
void check_splits()
{
    constexpr uint8_t data[] = {
        9, 0, 0, 1, 0xb3, 2, 3, 4, 5, 0, 0, 1,    0xb8, 4, 3, 2, 1,
        0, 0, 1, 0, 5,    6, 7, 8, 0, 0, 1, 0xb2, 9,    9, 0, 0, 1,
    };
    constexpr uint8_t track[] = {0, 0, 1, 0, 0, 0, 1, 0};
    for (size_t part = 1; part <= std::size(data); ++part) {
        File file;
        auto rest = std::span<const uint8_t>(data);
        while (!rest.empty()) {
            const auto n = std::min(part, rest.size());
            packet(file, 0xe0, rest.first(n));
            packet(file, 0xc0, track);
            rest = rest.subspan(n);
        }
        packet(file, 0xc1, track);
        end(file);
        auto streams = demux(Program(std::move(file)), 1);
        assert(std::ranges::equal(streams.audio, track));
        const auto &h = streams.headers;
        assert(h.size() == 3);
        assert(h[0].offset == 1 && h[0].code == 0xb3 &&
               h[0].bits == 0x02030405);
        assert(h[1].offset == 9 && h[1].code == 0xb8 &&
               h[1].bits == 0x04030201);
        assert(h[2].offset == 17 && !h[2].code && h[2].bits == 0x05060708);
        auto &video = streams.video;
        assert(video.size() == std::size(data));
        assert(std::ranges::equal(video.sample(0, video.size()), data));
        assert(std::ranges::equal(video.sample(1, 17),
                                  std::span(data).subspan(1, 16)));
        refuses([&] { video.sample(0, video.size() + 1); });
    }
}

// More than one read window. The first picture is already in memory when
// indexing finishes. Seek beyond it and back, across packet boundaries.
void check_reads()
{
    constexpr size_t window = 1024 * 1024;
    constexpr size_t sector = 2048;
    File file;
    std::array<uint8_t, sector - 7> payload{};
    for (unsigned i = 0; i < 1024; ++i) {
        payload.fill(uint8_t(i));
        packet(file, 0xe0, payload);
    }
    end(file);
    size_t bytes = 0;
    auto streams = demux(Program(file.size(), [&](size_t at, size_t n) {
        assert(n <= window && at + n <= file.size());
        bytes += n;
        return File(file.begin() + at, file.begin() + at + n);
    }));
    assert(bytes == file.size());
    const auto boundary = [&](size_t i) {
        auto at = i * payload.size();
        auto pair = streams.video.sample(at - 1, at + 1);
        assert(pair[0] == uint8_t(i - 1) && pair[1] == uint8_t(i));
    };
    boundary(1);
    assert(bytes == file.size());
    boundary(800);
    boundary(1);
    assert(bytes <= file.size() + 2 * window);

    file.pop_back();
    refuses([&] { demux(Program(file)); });
    refuses([&] {
        demux(
            Program(file.size(), [](size_t, size_t n) { return File(n - 1); }));
    });
}
} // namespace

int main()
{
    check_splits();
    check_reads();
}
