#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

// What a stream must sound like, worked out apart from the ADX library and the
// rings. Only tests use this.
struct AdxTrack {
    unsigned rate{}, channels{};
    // The samples of every frame, with the channels in turn.
    std::vector<int16_t> samples;
    // The frames that repeat, or 0 and 0 for a track that ends.
    size_t loop_first{}, loop_end{};
    // What the last block of a track that ends holds beyond its samples.
    std::vector<int16_t> rest{};

    size_t frames() const
    {
        return samples.size() / channels;
    }
    // The frame that plays after this many others, or frames() after the end.
    size_t frame_after(size_t played) const;
    // One side of a frame, or of one that the last block holds beyond the end.
    int side(size_t frame, unsigned side) const;
};
AdxTrack decode_adx(std::span<const uint8_t> file);

// What the library does to a frame near the end of a track.
enum class NearEnd { nothing, dropped, overwritten };

// One player's part of the mix, from the first blank that hears it.
class ExpectedStream
{
  public:
    explicit ExpectedStream(AdxTrack track);
    // Add the blank that begins now to its sums, in 2^32nds of a sample's step.
    // The volume is in tenths of a decibel. Each side takes its channel this
    // many times.
    void add(int volume, int times, std::span<int64_t> sums) const;
    // One frame of the mix is not what the sums say. Find what the library does
    // to this track that makes it so, with all else in the sums as it is.
    NearEnd near_end(int volume, int times, size_t mix_frame,
                     std::span<const int64_t, 2> sums,
                     std::span<const int16_t, 2> mix) const;
    void go_on(size_t mix_frames);
    // The frames of the track that have played.
    size_t played() const
    {
        return size_t(place >> 32);
    }
    // The frame of the track under this frame of the blank that begins now.
    size_t frame_at(size_t mix_frame) const
    {
        return track.frame_after(size_t((place + step * mix_frame) >> 32));
    }
    const AdxTrack &source() const
    {
        return track;
    }

  private:
    // Add one frame of that blank, with another frame of the track in the place
    // of some. One that the track does not have is silent.
    using Instead = std::function<size_t(size_t frame)>;
    void add_frame(int volume, int times, size_t mix_frame,
                   const Instead &instead, std::span<int64_t, 2> sums) const;
    int sample(size_t played, unsigned side) const;
    AdxTrack track;
    uint64_t place{}, step;
};

// Round the sums as the mix does.
std::vector<int16_t> rounded(std::span<const int64_t> sums);
