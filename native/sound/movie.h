#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace ngb::movie
{

// positions within the original program stream, times in 90 kHz units
struct Packet {
    uint8_t id;
    size_t offset;
    size_t bytes;
    std::optional<int64_t> pts;
    std::optional<int64_t> dts;
};

// The loader owns one bounded read window. A resident program can use
// its original allocation as the window instead.
class Program
{
  public:
    using Read = std::function<std::vector<std::byte>(size_t, size_t)>;
    Program(size_t bytes, Read read);
    Program(std::vector<std::byte> file);
    size_t size() const
    {
        return length;
    }
    std::span<const uint8_t> view(size_t offset, size_t count);

  private:
    size_t length, base{};
    Read read;
    std::vector<std::byte> window;
};

struct VideoHeader {
    uint32_t offset; // position in the elementary video stream
    uint8_t code;
    uint32_t bits;
};

struct Streams;

class Video
{
  public:
    explicit Video(Program input);
    size_t size() const
    {
        return length;
    }
    // Borrowed until the next sample. Seek by elementary stream offset,
    // including pictures split by another track's packets.
    std::span<const uint8_t> sample(size_t first, size_t end);

  private:
    friend Streams demux(Program, std::optional<uint8_t>);
    struct Range {
        uint32_t video, file;
    };
    Program input;
    size_t length{};
    std::vector<Range> ranges;
    size_t picture_start{};
    std::vector<uint8_t> picture;
};

struct Streams {
    Video video;
    std::vector<VideoHeader> headers;
    std::vector<uint8_t> audio;
    std::vector<uint8_t> private_data;
    std::vector<Packet> packets;
};

// Keep only compressed audio for the selected language and an index of
// video packets. A sidecar needs neither embedded language.
Streams demux(Program file, std::optional<uint8_t> audio_channel = 0);

// Validate the nested record boundaries before handing the raw CRI
// metadata to SJ_SearchTag. The returned span borrows the program bytes.
std::span<const uint8_t> metadata(std::span<const uint8_t> data);

} // namespace ngb::movie
