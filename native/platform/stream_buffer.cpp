#include "stream_buffer.h"
#include "sound_device.h"
#include <algorithm>
#include <climits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace
{
constexpr DWORD frame_bytes = 2 * sizeof(int16_t);
std::vector<std::unique_ptr<ngb::StreamBuffer>> buffers;

ngb::StreamBuffer &open_buffer(LPDIRECTSOUNDBUFFER buffer)
{
    if (auto *found = ngb::stream_buffer(buffer)) {
        return *found;
    }
    throw std::runtime_error("sound buffer is not a stream's ring");
}
} // namespace

namespace ngb
{
StreamBuffer::StreamBuffer(DWORD bytes)
    : ring(bytes / frame_bytes), headroom(600), send_count(2)
{
    // The SDK gives a buffer without 3D a headroom of 6 dB until the title sets
    // another, and sends a stereo one to the two front speakers.
    sends[0].dwMixBin = DSMIXBIN_FRONT_LEFT;
    sends[1].dwMixBin = DSMIXBIN_FRONT_RIGHT;
}

void StreamBuffer::set_volume(LONG hundredths)
{
    if (hundredths < DSBVOLUME_MIN || hundredths > 0) {
        throw std::runtime_error("volume of a stream's ring out of range: " +
                                 std::to_string(hundredths));
    }
    volume = hundredths;
}

void StreamBuffer::set_headroom(DWORD hundredths)
{
    if (hundredths > DWORD(-DSBVOLUME_MIN)) {
        throw std::runtime_error("headroom of a stream's ring out of range: " +
                                 std::to_string(hundredths));
    }
    headroom = LONG(hundredths);
}

void StreamBuffer::set_frequency(DWORD rate)
{
    if (rate < DSBFREQUENCY_MIN || rate > DSBFREQUENCY_MAX) {
        throw std::runtime_error("rate of a stream's ring out of range: " +
                                 std::to_string(rate));
    }
    ring.set_pitch(sound::pitch(unsigned(rate)));
}

void StreamBuffer::set_mix_bins(const DSMIXBINS &bins)
{
    if (!bins.dwMixBinCount || bins.dwMixBinCount > DSMIXBIN_ASSIGNMENT_MAX ||
        !bins.lpMixBinVolumePairs) {
        throw std::runtime_error("invalid mix bins of a stream's ring");
    }
    // Only the front pair has a way to stereo output so far. Refuse the others
    // here, not in the mix, so that a run stops at the same call whether or not
    // anybody listens.
    for (DWORD i = 0; i < bins.dwMixBinCount; ++i) {
        const auto &send = bins.lpMixBinVolumePairs[i];
        const bool has_way = send.dwMixBin == DSMIXBIN_FRONT_LEFT ||
                             send.dwMixBin == DSMIXBIN_FRONT_RIGHT ||
                             send.dwMixBin == DSMIXBIN_LOW_FREQUENCY;
        if (send.dwMixBin >= DSMIXBIN_COUNT ||
            (!has_way && send.lVolume > DSBVOLUME_MIN)) {
            throw std::runtime_error("a stream's ring sent to mix bin " +
                                     std::to_string(send.dwMixBin));
        }
    }
    note_low_frequencies(bins);
    send_count = bins.dwMixBinCount;
    std::copy_n(bins.lpMixBinVolumePairs, send_count, sends);
}

// The SDK fills the voice's slots in the order of the list. The chip is taken
// to give slot n channel n modulo 2 and to add up the slots of one bin, which
// suits the lists of the game. The bin for low frequencies is left out.
sound::Gains StreamBuffer::heard() const
{
    sound::Gains gains;
    for (DWORD i = 0; i < send_count; ++i) {
        // A bin has one volume, the last that the list gives it.
        LONG level = 0;
        for (DWORD j = 0; j < send_count; ++j) {
            if (sends[j].dwMixBin == sends[i].dwMixBin) {
                level = sends[j].lVolume;
            }
        }
        const int32_t added =
            mix_bin_gain(sends[i].dwMixBin,
                         sound::attenuation(int(volume - headroom + level)));
        if (sends[i].dwMixBin == DSMIXBIN_FRONT_LEFT) {
            gains.left[i % 2] += added;
        } else if (sends[i].dwMixBin == DSMIXBIN_FRONT_RIGHT) {
            gains.right[i % 2] += added;
        }
    }
    return gains;
}

void StreamBuffer::seek(DWORD byte)
{
    if (byte % frame_bytes) {
        throw std::runtime_error("sound position inside a frame");
    }
    ring.seek(byte / frame_bytes);
}

DWORD StreamBuffer::position() const
{
    return ring.position() * frame_bytes;
}

// GetBufferPosition in sdk/dsound/buffer.cpp puts it 32 samples ahead while a
// sound plays.
DWORD StreamBuffer::write_position() const
{
    const size_t ahead = playing ? 32 : 0;
    return DWORD((ring.position() + ahead) % ring.frames() * frame_bytes);
}

void StreamBuffer::play(DWORD flags)
{
    if (flags != DSBPLAY_LOOPING) {
        throw std::runtime_error("a stream's ring must play round and round");
    }
    playing = true;
}

void StreamBuffer::stop()
{
    playing = false;
}

DWORD StreamBuffer::status() const
{
    return playing ? DSBSTATUS_PLAYING | DSBSTATUS_LOOPING : 0;
}

void StreamBuffer::render(sound::Mix &mix) const
{
    if (playing) {
        ring.render(heard(), mix);
    }
}

void StreamBuffer::advance(size_t mix_frames)
{
    if (playing) {
        ring.advance(mix_frames);
    }
}

StreamBuffer *stream_buffer(LPDIRECTSOUNDBUFFER buffer)
{
    for (const auto &open : buffers) {
        if (open.get() == buffer) {
            return open.get();
        }
    }
    return nullptr;
}

bool wants_stream_buffer(const DSBUFFERDESC &wanted)
{
    return wanted.lpwfxFormat &&
           wanted.lpwfxFormat->wFormatTag == WAVE_FORMAT_PCM;
}

LPDIRECTSOUNDBUFFER create_stream_buffer(const DSBUFFERDESC &wanted)
{
    const auto &format = *wanted.lpwfxFormat;
    if (format.nChannels == 1) {
        // The game makes a player of one channel for a stream sound that has a
        // place, and then sets 3D values that the library's rings do not have.
        // No script and no table of the disc asks for one.
        throw std::runtime_error("a placed stream sound has no 3D buffer");
    }
    constexpr DWORD flags =
        DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRLVOLUME | DSBCAPS_LOCDEFER;
    if (wanted.dwSize != sizeof(wanted) || wanted.dwFlags != flags ||
        wanted.lpMixBins || format.nChannels != 2 ||
        format.wBitsPerSample != 16 || format.nBlockAlign != frame_bytes ||
        !wanted.dwBufferBytes || wanted.dwBufferBytes % frame_bytes) {
        throw std::runtime_error("unknown kind of ring for a stream");
    }
    auto made = std::make_unique<StreamBuffer>(wanted.dwBufferBytes);
    made->set_frequency(format.nSamplesPerSec);
    return buffers.emplace_back(std::move(made)).get();
}

void release_stream_buffer(StreamBuffer &buffer)
{
    std::erase_if(buffers,
                  [&](const auto &open) { return open.get() == &buffer; });
}

size_t stream_buffers_open()
{
    return buffers.size();
}

void render_stream_buffers(sound::Mix &mix)
{
    for (const auto &open : buffers) {
        open->render(mix);
    }
}

void advance_stream_buffers(size_t mix_frames)
{
    for (const auto &open : buffers) {
        open->advance(mix_frames);
    }
}
} // namespace ngb

// The calls that only the library makes. A bank's sound shares the others.
HRESULT IDirectSoundBuffer_SetFrequency(LPDIRECTSOUNDBUFFER buffer, DWORD rate)
{
    open_buffer(buffer).set_frequency(rate);
    return DS_OK;
}

HRESULT IDirectSoundBuffer_Stop(LPDIRECTSOUNDBUFFER buffer)
{
    // The library waits for a ring to stop and lets no blank pass.
    open_buffer(buffer).stop();
    return DS_OK;
}

HRESULT IDirectSoundBuffer_Lock(LPDIRECTSOUNDBUFFER buffer, DWORD start,
                                DWORD bytes, void **first, DWORD *first_bytes,
                                void **second, DWORD *second_bytes, DWORD flags)
{
    auto samples = std::as_writable_bytes(open_buffer(buffer).samples());
    if (flags || !first || !first_bytes || !second || !second_bytes ||
        start >= samples.size() || bytes > samples.size()) {
        throw std::runtime_error("invalid lock of a stream's ring");
    }
    *first = samples.data() + start;
    *first_bytes = (std::min)(bytes, DWORD(samples.size()) - start);
    // What does not fit before the end goes on at the start.
    *second_bytes = bytes - *first_bytes;
    *second = *second_bytes ? samples.data() : nullptr;
    return DS_OK;
}

HRESULT IDirectSoundBuffer_Unlock(LPDIRECTSOUNDBUFFER buffer, void *, DWORD,
                                  void *, DWORD)
{
    open_buffer(buffer);
    return DS_OK;
}
