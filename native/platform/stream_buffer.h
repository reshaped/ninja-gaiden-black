#pragma once
#include "sound/ring.h"
#include <dsound.h>
#include <span>

// The DirectSound buffers that the ADX library fills for its players. Each is a
// ring of 16-bit stereo samples that plays round and round. The library's calls
// set its rate, its volume and where it goes, and read back how far it is.
namespace ngb
{
class StreamBuffer : public IDirectSoundBuffer
{
  public:
    explicit StreamBuffer(DWORD bytes);
    StreamBuffer(const StreamBuffer &) = delete;
    StreamBuffer &operator=(const StreamBuffer &) = delete;

    void set_volume(LONG hundredths);
    void set_headroom(DWORD hundredths);
    void set_frequency(DWORD rate);
    void set_mix_bins(const DSMIXBINS &bins);
    void seek(DWORD byte);
    DWORD position() const;
    // Where a writer keeps clear of what plays.
    DWORD write_position() const;
    void play(DWORD flags);
    void stop();
    DWORD status() const;
    // Two samples a frame, left first.
    std::span<int16_t> samples()
    {
        return ring.data();
    }
    // What its volume and its bins now add to each side.
    sound::Gains heard() const;

    void render(sound::Mix &mix) const;
    void advance(size_t mix_frames);

  private:
    sound::Ring ring;
    LONG volume{};
    LONG headroom;
    DSMIXBINVOLUMEPAIR sends[DSMIXBIN_ASSIGNMENT_MAX]{};
    DWORD send_count;
    bool playing{};
};

// The library's ring at this address, or null for another buffer.
StreamBuffer *stream_buffer(LPDIRECTSOUNDBUFFER buffer);
// Is this buffer for the library, rather than for a sound of a bank?
bool wants_stream_buffer(const DSBUFFERDESC &wanted);
LPDIRECTSOUNDBUFFER create_stream_buffer(const DSBUFFERDESC &wanted);
void release_stream_buffer(StreamBuffer &buffer);
size_t stream_buffers_open();

// Add every ring that plays to the mix of one blank.
void render_stream_buffers(sound::Mix &mix);
// Let every ring that plays go on by this many frames of the mix.
void advance_stream_buffers(size_t mix_frames);
} // namespace ngb
