#include "stream_buffer.h"
#include "sound_device.h"
#include "sound_output.h"
#include "sound/ring.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <span>
#include <stdexcept>
#include <unistd.h>
#include <utility>
#include <vector>

// The rings of the ADX library and their mix, with samples worked out by hand.
// Everything stays in memory.
namespace
{
using ngb::StreamBuffer;
constexpr unsigned ring_frames = 1000;

template <class F> void refuses(F call)
{
    try {
        call();
    } catch (const std::runtime_error &) {
        return;
    }
    assert(!"an invalid request went through");
}

// The lines that a call puts in the log.
template <class F> unsigned logs(F call)
{
    std::fflush(stderr);
    const int kept = dup(STDERR_FILENO);
    std::FILE *log = std::tmpfile();
    assert(kept >= 0 && log && dup2(fileno(log), STDERR_FILENO) >= 0);
    call();
    std::fflush(stderr);
    dup2(kept, STDERR_FILENO);
    close(kept);
    std::rewind(log);
    unsigned lines = 0;
    for (int c; (c = std::fgetc(log)) != EOF;) {
        lines += c == '\n';
    }
    std::fclose(log);
    return lines;
}

void set_bin_headroom(DWORD bin, DWORD steps)
{
    LPDIRECTSOUND device;
    assert(DirectSoundCreate(nullptr, &device, nullptr) == DS_OK);
    assert(IDirectSound_SetMixBinHeadroom(device, bin, steps) == DS_OK);
}

StreamBuffer &open_ring(unsigned rate, unsigned channels = 2)
{
    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = WORD(channels);
    format.nSamplesPerSec = rate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = WORD(2 * channels);
    format.nAvgBytesPerSec = rate * format.nBlockAlign;
    DSBUFFERDESC wanted{};
    wanted.dwSize = sizeof(wanted);
    wanted.dwFlags =
        DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRLVOLUME | DSBCAPS_LOCDEFER;
    wanted.dwBufferBytes = ring_frames * format.nBlockAlign;
    wanted.lpwfxFormat = &format;
    assert(ngb::wants_stream_buffer(wanted));
    auto *made = ngb::stream_buffer(ngb::create_stream_buffer(wanted));
    assert(made);
    return *made;
}

// Write as the library does. What passes the end goes on at the start.
void fill(StreamBuffer &ring, int left, int right, unsigned from,
          unsigned count)
{
    void *first, *second;
    DWORD first_bytes, second_bytes;
    assert(IDirectSoundBuffer_Lock(&ring, from * 4, count * 4, &first,
                                   &first_bytes, &second, &second_bytes,
                                   0) == DS_OK);
    assert(first_bytes + second_bytes == count * 4);
    assert(bool(second) == (from + count > ring_frames));
    unsigned done = 0;
    for (auto [at, bytes] :
         {std::pair{first, first_bytes}, std::pair{second, second_bytes}}) {
        for (unsigned i = 0; i < bytes / 4; ++i, ++done) {
            // Each frame is one more than the last.
            static_cast<int16_t *>(at)[2 * i] = int16_t(left + int(done));
            static_cast<int16_t *>(at)[2 * i + 1] = int16_t(right - int(done));
        }
    }
    assert(IDirectSoundBuffer_Unlock(&ring, first, first_bytes, second,
                                     second_bytes) == DS_OK);
}

std::vector<int16_t> hear_blank()
{
    std::vector<int16_t> heard;
    ngb::listen([&](const ngb::BlankSound &blank) {
        assert(heard.empty());
        heard.assign(blank.mix.begin(), blank.mix.end());
    });
    ngb::pass_sound_blank();
    ngb::listen(nullptr);
    return heard;
}

bool quiet(const std::vector<int16_t> &heard)
{
    for (auto sample : heard) {
        if (sample) {
            return false;
        }
    }
    return !heard.empty();
}

void check_numbers()
{
    using namespace ngb::sound;
    uint64_t frames = 0;
    for (unsigned blank = 0; blank < 60; ++blank) {
        assert(blank_frames(blank) == 800 || blank_frames(blank) == 801);
        frames += blank_frames(blank);
    }
    // 60 blanks last 1.001 seconds.
    assert(frames == 48048 && blank_frames(0) == 800 && blank_frames(4) == 801);

    assert(attenuation(0) == 0 && attenuation(-602) == 385);
    assert(attenuation(-10000) == silent && attenuation(1) == silent);
    // 385 / 64 is 6.0156 dB, a factor of 0.50028.
    assert(gain(0) == 65536 && gain(385) == 32787 && !gain(silent));
    // An octave is 4096 steps, and a rate falls on the nearest one.
    assert(pitch(48000) == 0 && pitch(24000) == -4096);
    assert(pitch(44100) == -501 && pitch(22050) == -4597);
    refuses([] { Ring ring(0); });
}

// At the mix's own rate a frame of the ring is a frame of the mix.
void check_samples()
{
    auto &ring = open_ring(48000);
    fill(ring, 1, -1, 600, ring_frames);
    IDirectSoundBuffer_SetFrequency(&ring, 48000);
    ring.set_headroom(0);
    ring.seek(600 * 4);
    assert(quiet(hear_blank()) && ring.position() == 600 * 4 && !ring.status());

    // The library asks for both cursors. Each has an answer, alone as well.
    const auto cursors = [&](DWORD play, DWORD write) {
        DWORD one = 1, other = 1;
        IDirectSoundBuffer_GetCurrentPosition(&ring, &one, &other);
        assert(one == play * 4 && other == write * 4);
        one = other = 1;
        IDirectSoundBuffer_GetCurrentPosition(&ring, &one, nullptr);
        IDirectSoundBuffer_GetCurrentPosition(&ring, nullptr, &other);
        assert(one == play * 4 && other == write * 4);
    };
    cursors(600, 600);
    ring.play(DSBPLAY_LOOPING);
    cursors(600, 632);
    ring.seek(980 * 4);
    cursors(980, 12);
    ring.seek(600 * 4);
    assert(ring.status() == (DSBSTATUS_PLAYING | DSBSTATUS_LOOPING));
    auto heard = hear_blank();
    const size_t first = heard.size() / 2;
    assert(first == 800 || first == 801);
    for (size_t i = 0; i < first; ++i) {
        assert(heard[2 * i] == int(1 + i) && heard[2 * i + 1] == int(-1 - i));
    }
    assert(ring.position() == (600 + first) % ring_frames * 4);
    // The next blank goes on with the next frame, round the ring.
    heard = hear_blank();
    for (size_t i = 0; i < heard.size() / 2; ++i) {
        assert(heard[2 * i] == int(1 + (first + i) % ring_frames));
    }

    // The place moves by the same frames when nobody listens.
    auto before = ring.position() / 4;
    ngb::pass_sound_blank();
    auto moved = (ring.position() / 4 + ring_frames - before) % ring_frames;
    assert(moved == 800 || moved == 801);

    IDirectSoundBuffer_Stop(&ring);
    before = ring.position();
    assert(!ring.status() && quiet(hear_blank()) && ring.position() == before);
    ngb::release_stream_buffer(ring);
    assert(!ngb::stream_buffers_open());
}

// Half the rate puts one frame between every two of the ring, on the line
// between them.
void check_rate()
{
    auto &ring = open_ring(24000);
    ring.set_headroom(0);
    auto samples = ring.samples();
    for (size_t i = 0; i < ring_frames; ++i) {
        samples[2 * i] = int16_t(20 * i);
        samples[2 * i + 1] = int16_t(i % 2 ? 100 : -100);
    }
    ring.play(DSBPLAY_LOOPING);
    const auto heard = hear_blank();
    for (size_t i = 0; i < heard.size() / 2; ++i) {
        assert(heard[2 * i] == int(10 * i));
        assert(heard[2 * i + 1] == (i % 2 ? 0 : i % 4 ? 100 : -100));
    }
    assert(ring.position() == heard.size() / 4 * 4);
    refuses([&] { ring.set_frequency(DSBFREQUENCY_MIN - 1); });
    ngb::release_stream_buffer(ring);
}

void check_levels()
{
    auto &ring = open_ring(48000);
    auto samples = ring.samples();
    for (size_t i = 0; i < ring_frames; ++i) {
        samples[2 * i] = 20000;
        samples[2 * i + 1] = -10000;
    }
    ring.play(DSBPLAY_LOOPING);
    auto hears = [&](int left, int right) {
        const auto heard = hear_blank();
        for (size_t i = 0; i < heard.size(); i += 2) {
            assert(heard[i] == left && heard[i + 1] == right);
        }
    };
    // The SDK's own headroom is 6 dB, or 384 units, a factor of 0.50119.
    hears(10024, -5012);
    // A step of a bin's headroom halves that side again.
    set_bin_headroom(DSMIXBIN_FRONT_RIGHT, 1);
    hears(10024, -2506);
    set_bin_headroom(DSMIXBIN_FRONT_RIGHT, 0);
    ring.set_headroom(0);
    hears(20000, -10000);
    ring.set_volume(-602);
    hears(10006, -5003);
    ring.set_volume(DSBVOLUME_MIN);
    hears(0, 0);
    refuses([&] { ring.set_volume(1); });
    ring.set_volume(0);

    auto send = [&](std::initializer_list<DSMIXBINVOLUMEPAIR> pairs) {
        std::vector<DSMIXBINVOLUMEPAIR> list(pairs);
        DSMIXBINS bins{DWORD(list.size()), list.data()};
        ring.set_mix_bins(bins);
    };
    // Slot n carries channel n modulo 2, whatever its bin.
    send({{DSMIXBIN_FRONT_RIGHT, 0}, {DSMIXBIN_FRONT_LEFT, 0}});
    hears(-10000, 20000);
    // Low frequencies have no way to the two sides yet. The log says so once.
    const auto low = [&](LONG level) {
        return logs([&] {
            send({{DSMIXBIN_FRONT_LEFT, 0},
                  {DSMIXBIN_FRONT_RIGHT, -602},
                  {DSMIXBIN_LOW_FREQUENCY, level}});
        });
    };
    assert(!low(DSBVOLUME_MIN) && low(-1200) == 1 && !low(0));
    hears(20000, -5003);
    // A bin that is named twice hears both slots. This is how a movie plays.
    send({{DSMIXBIN_FRONT_LEFT, 0},
          {DSMIXBIN_FRONT_RIGHT, 0},
          {DSMIXBIN_FRONT_LEFT, 0},
          {DSMIXBIN_FRONT_RIGHT, 0},
          {DSMIXBIN_LOW_FREQUENCY, -1200},
          {DSMIXBIN_LOW_FREQUENCY, -1200}});
    hears(32767, -20000); // 40000 does not fit
    // A refused list leaves the last one.
    refuses([&] { send({{DSMIXBIN_BACK_LEFT, 0}}); });
    refuses([&] { send({}); });
    // No bin has this number, not even for silence.
    refuses([&] { send({{DSMIXBIN_COUNT, DSBVOLUME_MIN}}); });
    hears(32767, -20000);
    send({{DSMIXBIN_FRONT_LEFT, 0},
          {DSMIXBIN_FRONT_RIGHT, 0},
          {DSMIXBIN_FRONT_CENTER, DSBVOLUME_MIN}});
    hears(20000, -10000);

    // Two rings add up before the sum is held to 16 bits.
    auto &other = open_ring(48000);
    other.set_headroom(0);
    auto more = other.samples();
    for (size_t i = 0; i < ring_frames; ++i) {
        more[2 * i] = 15000;
        more[2 * i + 1] = 4000;
    }
    other.play(DSBPLAY_LOOPING);
    hears(32767, -6000);
    ngb::release_stream_buffer(ring);
    hears(15000, 4000);
    ngb::release_stream_buffer(other);
    hears(0, 0);
}
} // namespace

// Stereo, with nothing encoded.
extern "C" unsigned long XGetAudioFlags()
{
    return 0;
}

int main()
{
    // Every bin starts with one step of headroom. The game takes it away.
    for (DWORD bin : {DSMIXBIN_FRONT_LEFT, DSMIXBIN_FRONT_RIGHT}) {
        assert(ngb::mix_bin_gain(bin, 0) == 32768);
        set_bin_headroom(bin, 0);
        assert(ngb::mix_bin_gain(bin, 0) == 65536);
    }
    check_numbers();
    check_samples();
    check_rate();
    check_levels();
    refuses([] { open_ring(44100, 1); });
    refuses([] { open_ring(DSBFREQUENCY_MAX + 1); });
    assert(!ngb::stream_buffers_open());
}
