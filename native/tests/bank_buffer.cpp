#include "bank_buffer.h"
#include "sound_device.h"
#include "sound_output.h"
#include "sound/clip.h"
#include "dsound/ds3d.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

// The sounds of a bank through the calls that the game makes, with samples
// worked out by hand. Everything stays in memory.

// Stereo, with nothing encoded.
extern "C" unsigned long XGetAudioFlags()
{
    return 0;
}

// The library's defaults. They come from the game's program, which this test
// does not have, so it sets those that DirectSound documents.
extern DSMIXBINS mixbins_3d, mixbins_stereo;
extern DSMIXBINS *default_mixbins[4];
extern DS3DBUFFER default_3d_buffer;
extern D3DVECTOR default_listener_right;

namespace
{
LPDIRECTSOUND device;

constexpr DSI3DL2LISTENER silent_room{-10000, 0,      0, 1, 1, -10000,
                                      0,      -10000, 0, 0, 0, 5000};

template <class F> void refuses(F call)
{
    try {
        call();
    } catch (const std::runtime_error &) {
        return;
    }
    assert(!"an invalid request went through");
}

void set_up()
{
    static DSMIXBINVOLUMEPAIR placed[] = {{DSMIXBIN_XTLK_FRONT_LEFT, 0},
                                          {DSMIXBIN_XTLK_BACK_LEFT, 0},
                                          {DSMIXBIN_XTLK_FRONT_RIGHT, 0},
                                          {DSMIXBIN_XTLK_BACK_RIGHT, 0},
                                          {DSMIXBIN_I3DL2, 0}};
    static DSMIXBINVOLUMEPAIR front[] = {{DSMIXBIN_FRONT_LEFT, 0},
                                         {DSMIXBIN_FRONT_RIGHT, 0}};
    mixbins_3d = {5, placed};
    mixbins_stereo = {2, front};
    default_mixbins[1] = &mixbins_stereo;
    default_3d_listener.vOrientFront = {0, 0, 1};
    default_3d_listener.vOrientTop = {0, 1, 0};
    default_3d_listener.flDistanceFactor = 1;
    default_3d_listener.flRolloffFactor = 1;
    default_3d_listener.flDopplerFactor = 1;
    default_listener_right = {1, 0, 0};
    default_3d_buffer.dwInsideConeAngle = 360;
    default_3d_buffer.dwOutsideConeAngle = 360;
    default_3d_buffer.vConeOrientation = {0, 0, 1};
    default_3d_buffer.flMinDistance = 1;
    default_3d_buffer.flMaxDistance = 1e9F;
    default_3d_buffer.flDistanceFactor = 1;
    default_3d_buffer.flRolloffFactor = 1;
    default_3d_buffer.flDopplerFactor = 1;

    assert(DirectSoundCreate(nullptr, &device, nullptr) == DS_OK);
    DirectSoundUseFullHRTF();
    ngb::set_listener_room(silent_room);
    // As the game does. The rest keep the library's one step.
    for (DWORD bin = DSMIXBIN_FRONT_LEFT; bin <= DSMIXBIN_I3DL2; ++bin) {
        IDirectSound_SetMixBinHeadroom(device, bin, 0);
    }
}

// One channel's part of a block: its first sample, its first step index and the
// 4 bits of each later sample. At the lowest step, 7, the bits 0 repeat a
// sample, 1 adds one to it and 9 takes one away.
struct Part {
    int first;
    int step;
    std::array<int, 64> bits; // the last one plays no part
};

Part line(int first, int bits)
{
    Part part{first, 0, {}};
    part.bits.fill(bits);
    return part;
}

void add_block(std::vector<std::byte> &data, std::initializer_list<Part> parts)
{
    for (const auto &part : parts) {
        data.push_back(std::byte(part.first & 0xff));
        data.push_back(std::byte(part.first >> 8 & 0xff));
        data.push_back(std::byte(part.step));
        data.push_back(std::byte(0));
    }
    for (size_t group = 0; group < 8; ++group) {
        for (const auto &part : parts) {
            for (size_t i = 0; i < 8; i += 2) {
                data.push_back(std::byte(part.bits[group * 8 + i] |
                                         part.bits[group * 8 + i + 1] << 4));
            }
        }
    }
}

// Blocks of one channel whose samples count up from first by one.
std::vector<std::byte> ramp(int first, unsigned blocks)
{
    std::vector<std::byte> data;
    for (unsigned i = 0; i < blocks; ++i) {
        add_block(data, {line(first + 64 * int(i), 1)});
    }
    return data;
}

std::vector<std::byte> level(int sample, unsigned blocks)
{
    std::vector<std::byte> data;
    for (unsigned i = 0; i < blocks; ++i) {
        add_block(data, {line(sample, 0)});
    }
    return data;
}

// A buffer as channel_play makes it.
class Sound
{
  public:
    Sound(std::vector<std::byte> blocks, unsigned rate, unsigned channels = 1)
        : data(std::move(blocks))
    {
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_XBOX_ADPCM;
        format.nChannels = WORD(channels);
        format.nSamplesPerSec = rate;
        format.wBitsPerSample = 4;
        format.nBlockAlign = WORD(36 * channels);
        DSBUFFERDESC wanted{};
        wanted.dwSize = sizeof(wanted);
        wanted.dwFlags =
            DSBCAPS_LOCDEFER | (channels == 1 ? DSBCAPS_CTRL3D : 0);
        wanted.lpwfxFormat = &format;
        assert(IDirectSound_CreateSoundBuffer(device, &wanted, &buffer,
                                              nullptr) == DS_OK);
        IDirectSoundBuffer_SetBufferData(buffer, nullptr, 0);
        IDirectSoundBuffer_SetBufferData(buffer, data.data(), data.size());
        IDirectSoundBuffer_SetCurrentPosition(buffer, 0);
        IDirectSoundBuffer_SetHeadroom(buffer, 0);
        IDirectSoundBuffer_SetVolume(buffer, 0);
    }
    ~Sound()
    {
        IDirectSoundBuffer_StopEx(buffer, 0, 0);
        assert(!IDirectSoundBuffer_Release(buffer));
    }
    Sound(const Sound &) = delete;
    Sound &operator=(const Sound &) = delete;

    void play(DWORD flags = 0)
    {
        IDirectSoundBuffer_Play(buffer, 0, 0, flags);
    }
    DWORD status() const
    {
        DWORD now;
        IDirectSoundBuffer_GetStatus(buffer, &now);
        return now;
    }
    DWORD block() const
    {
        DWORD now;
        IDirectSoundBuffer_GetCurrentPosition(buffer, &now, nullptr);
        assert(now % 36 == 0);
        return now / 36;
    }
    void send(std::initializer_list<DSMIXBINVOLUMEPAIR> pairs)
    {
        std::vector<DSMIXBINVOLUMEPAIR> list(pairs);
        const DSMIXBINS bins{DWORD(list.size()), list.data()};
        IDirectSoundBuffer_SetMixBins(buffer, &bins);
    }
    void place(float x, float y, float z)
    {
        IDirectSoundBuffer_SetPosition(buffer, x, y, z, DS3D_DEFERRED);
        ngb::commit_sounds();
    }
    LPDIRECTSOUNDBUFFER buffer{};

  private:
    std::vector<std::byte> data;
};

std::vector<int16_t> hear_blank()
{
    std::vector<int16_t> heard;
    ngb::listen([&](const ngb::BlankSound &blank) {
        heard.assign(blank.mix.begin(), blank.mix.end());
    });
    ngb::pass_sound_blank();
    ngb::listen(nullptr);
    return heard;
}

// Every frame of the next blank is the same.
void hears(int left, int right)
{
    const auto heard = hear_blank();
    assert(!heard.empty());
    for (size_t i = 0; i < heard.size(); i += 2) {
        if (heard[i] != left || heard[i + 1] != right) {
            std::fprintf(stderr, "Frame %zu has %d and %d, not %d and %d\n",
                         i / 2, heard[i], heard[i + 1], left, right);
            std::abort();
        }
    }
}

// Both sides of a sound that is where the listener is, or straight ahead. Each
// has half its power.
int half(int sample)
{
    return int((int64_t(sample) * 46341 + 32768) >> 16);
}

void check_blocks()
{
    std::vector<std::byte> data;
    Part steep{1000, 10, {}};
    // Step 10 is 19, and 7 gives it 19 + 9 + 4 + 2. Eight steps on, 41 gives
    // 41 + 20 + 10 + 5. Then 88 takes away 11 for the bits 8, and one step
    // back, 80 takes 10 + 20 for 9.
    steep.bits = {7, 7, 8, 9};
    steep.bits[63] = 7;
    add_block(data, {steep, line(-5, 9)});
    int16_t samples[128];
    ngb::sound::decode_block(data.data(), 2, samples);
    const int left[] = {1000, 1034, 1110, 1099, 1069};
    for (size_t i = 0; i < 5; ++i) {
        assert(samples[2 * i] == left[i]);
    }
    for (size_t i = 0; i < 64; ++i) {
        assert(samples[2 * i + 1] == -5 - int(i));
    }
    // A sample stays within 16 bits, and the step at 88, where 8 takes away
    // 32767 / 8.
    Part high{32000, 88, {}};
    high.bits = {7, 8};
    data.clear();
    add_block(data, {high});
    ngb::sound::decode_block(data.data(), 1, samples);
    assert(samples[1] == 32767 && samples[2] == 32767 - 4095);
    assert(ngb::sound::valid_blocks(data, 1));
    data[2] = std::byte(89);
    assert(!ngb::sound::valid_blocks(data, 1));
    for (size_t channels : {0, 3}) {
        assert(!ngb::sound::valid_blocks({}, channels));
        refuses([&] { ngb::sound::Clip clip(channels); });
    }
    // A sound with no samples stays where it is.
    ngb::sound::Clip empty(1);
    empty.set_blocks({});
    for (bool looping : {true, false}) {
        empty.advance(1, looping);
        assert(!empty.position());
    }
}

// At the mix's own rate a sample of the sound is a frame of the mix.
void check_samples()
{
    Sound sound(ramp(100, 20), 48000); // 1280 samples
    assert(!sound.status() && !sound.block());
    hears(0, 0);
    sound.play();
    assert(sound.status() == DSBSTATUS_PLAYING);
    auto heard = hear_blank();
    const size_t first = heard.size() / 2;
    for (size_t i = 0; i < first; ++i) {
        assert(heard[2 * i] == half(100 + int(i)) &&
               heard[2 * i + 1] == heard[2 * i]);
    }
    // A blank is 800.8 samples, or 12 whole blocks and a part.
    assert(sound.block() == 12);
    heard = hear_blank();
    for (size_t i = 0; i < heard.size() / 2; ++i) {
        const size_t at = first + i;
        assert(heard[2 * i] == (at < 1280 ? half(100 + int(at)) : 0));
    }
    // It ends by itself, and the next start is from the beginning.
    assert(!sound.status() && !sound.block());
    hears(0, 0);
    sound.play();
    assert(hear_blank()[2] == half(101));

    // A stop holds at once. The game keeps the block it read and goes back to
    // its start, and the part of the block that had played plays again.
    const auto block = sound.block();
    IDirectSoundBuffer_StopEx(sound.buffer, 0, 0);
    assert(!sound.status() && sound.block() == block);
    hears(0, 0);
    IDirectSoundBuffer_SetCurrentPosition(sound.buffer, block * 36);
    sound.play();
    assert(hear_blank()[0] == half(100 + 64 * int(block)));
}

void check_channels()
{
    std::vector<std::byte> data;
    for (int i = 0; i < 40; ++i) {
        add_block(data, {line(1000 + 64 * i, 1), line(-1000 - 64 * i, 9)});
    }
    Sound sound(data, 48000, 2);
    sound.play();
    const auto heard = hear_blank();
    for (size_t i = 0; i < heard.size() / 2; ++i) {
        assert(heard[2 * i] == 1000 + int(i) &&
               heard[2 * i + 1] == -1000 - int(i));
    }
}

void check_loop()
{
    Sound sound(ramp(0, 40), 48000);
    // Blocks 2 to 11 repeat, samples 128 to 767. The rest never plays.
    IDirectSoundBuffer_SetLoopRegion(sound.buffer, 2 * 36, 10 * 36);
    sound.play(DSBPLAY_LOOPING);
    assert(sound.status() == (DSBSTATUS_PLAYING | DSBSTATUS_LOOPING));
    size_t at = 0;
    for (unsigned blank = 1; blank <= 60; ++blank) {
        const auto heard = hear_blank();
        for (size_t i = 0; i < heard.size(); i += 2, ++at) {
            const size_t frame = at < 768 ? at : 128 + (at - 768) % 640;
            assert(heard[i] == half(int(frame)));
        }
        const size_t blocks = blank * 8008 / 640;
        assert(sound.block() ==
               (blocks < 12 ? blocks : 2 + (blocks - 12) % 10));
    }
    assert(at == 48048 && sound.status());
}

void check_rate()
{
    // Half the rate puts one frame between every two samples.
    {
        Sound sound(ramp(0, 40), 24000);
        sound.play();
        const auto heard = hear_blank();
        for (size_t i = 0; i < heard.size() / 2; ++i) {
            const int64_t twice = int64_t(i) * 46341;
            assert(heard[2 * i] == int((twice + 65536) >> 17));
        }
    }
    // 22050 samples a second last 367.8675 to a blank. 1088 are 17 blocks,
    // which are over in the third one.
    Sound sound(level(10000, 17), 22050);
    sound.play();
    hears(half(10000), half(10000));
    assert(sound.block() == 5);
    hears(half(10000), half(10000));
    assert(sound.block() == 11 && sound.status());
    const auto heard = hear_blank();
    assert(!sound.status());
    // Its pitch is the nearest of 4096 to an octave, -4597, or 22049.10.
    size_t count = 0;
    while (count < heard.size() / 2 && heard[2 * count] == half(10000)) {
        ++count;
    }
    assert(1600 + count > 1087 * 48000 / 22050. - 1 &&
           1601 + count < 1088 * 48000 / 22049. + 1);
    assert(!heard.back());
}

void check_volume()
{
    Sound sound(level(10000, 100), 48000);
    sound.play();
    hears(7071, 7071);
    // 602 hundredths of a decibel are 385 units of a 64th, a factor of 0.50028.
    IDirectSoundBuffer_SetVolume(sound.buffer, -602);
    hears(3538, 3538);
    // Headroom takes from the volume. 6 dB are 384 units.
    IDirectSoundBuffer_SetVolume(sound.buffer, 0);
    IDirectSoundBuffer_SetHeadroom(sound.buffer, 600);
    hears(3544, 3544);
    // Both take 769 units, a factor of 0.25074.
    IDirectSoundBuffer_SetVolume(sound.buffer, -602);
    hears(1773, 1773);
    IDirectSoundBuffer_SetHeadroom(sound.buffer, 0);
    IDirectSoundBuffer_SetVolume(sound.buffer, DSBVOLUME_MIN);
    hears(0, 0);
    refuses([&] { IDirectSoundBuffer_SetVolume(sound.buffer, 1); });
}

DSFILTERDESC low_pass(int frequency, unsigned damping)
{
    return {DSFILTER_MODE_DLS2, 0, {DWORD(uint16_t(frequency)), damping, 0, 0}};
}

void check_filter()
{
    const auto half_way = low_pass(-4096, 0x8000); // a frequency of a half
    {
        Sound sound(level(16384, 100), 48000);
        IDirectSoundBuffer_SetFilter(sound.buffer, &half_way);
        sound.play();
        // The first steps from silence are 1/4, 9/16 and 53/64 of the level.
        // It gets there, because a low-pass takes nothing from it.
        const auto heard = hear_blank();
        assert(heard[0] == half(4096) && heard[2] == half(9216) &&
               heard[4] == half(13568));
        hears(half(16384), half(16384));
        // The filter that the game gives by default changes nothing.
        const auto none = low_pass(0, 0x8000);
        IDirectSoundBuffer_SetFilter(sound.buffer, &none);
        hears(half(16384), half(16384));
    }
    // The samples go 61436 up from the least one, and back. That is a level of
    // -2050 and 30718 to both sides of it. With a frequency f and a damping d,
    // f*f / (4 - 2*f*d - f*f) of the 30718 is left.
    Part steep{-32768, 88, {}};
    for (size_t i = 0; i < 64; ++i) {
        steep.bits[i] = i % 2 ? 15 : 7;
    }
    std::vector<std::byte> data;
    for (int i = 0; i < 100; ++i) {
        add_block(data, {steep});
    }
    Sound sound(data, 48000);
    sound.play();
    auto check = [&](double part) {
        hear_blank();
        const auto heard = hear_blank();
        for (size_t i = 0; i + 2 < heard.size(); i += 2) {
            const double loud = (std::max)(heard[i], heard[i + 2]);
            const double least = (std::min)(heard[i], heard[i + 2]);
            assert(std::fabs(loud - 0.70711 * (part * 30718 - 2050)) < 0.6 &&
                   std::fabs(least + 0.70711 * (part * 30718 + 2050)) < 0.6);
        }
    };
    check(1);
    IDirectSoundBuffer_SetFilter(sound.buffer, &half_way);
    check(1 / 11.);
    const auto damped_less = low_pass(-4096, 0x4000);
    IDirectSoundBuffer_SetFilter(sound.buffer, &damped_less);
    check(1 / 13.);

    for (auto wrong : {low_pass(4096, 0x8000), low_pass(-4096, 0),
                       low_pass(-4096, 0x8001)}) {
        refuses([&] { IDirectSoundBuffer_SetFilter(sound.buffer, &wrong); });
    }
    auto other = half_way;
    other.dwMode = DSFILTER_MODE_MULTI;
    refuses([&] { IDirectSoundBuffer_SetFilter(sound.buffer, &other); });

    // A sound of two channels goes by its filter, whatever the words are.
    data.clear();
    for (int i = 0; i < 100; ++i) {
        add_block(data, {line(5000, 0), line(-3000, 0)});
    }
    Sound wide(data, 48000, 2);
    IDirectSoundBuffer_StopEx(sound.buffer, 0, 0);
    refuses([&] { IDirectSoundBuffer_SetFilter(wide.buffer, &half_way); });
    other.dwMode = DSFILTER_MODE_BYPASS;
    IDirectSoundBuffer_SetFilter(wide.buffer, &other);
    wide.play();
    hears(5000, -3000);
}

void check_bins()
{
    {
        Sound sound(level(10000, 100), 48000);
        sound.play();
        // Each bin takes its own volume, and half for a step of its headroom.
        sound.send({{DSMIXBIN_XTLK_FRONT_LEFT, -602},
                    {DSMIXBIN_XTLK_FRONT_RIGHT, 0},
                    {DSMIXBIN_LOW_FREQUENCY, 0},
                    {DSMIXBIN_FXSEND_15, DSBVOLUME_MIN}});
        hears(3538, 7071);
        IDirectSound_SetMixBinHeadroom(device, DSMIXBIN_XTLK_FRONT_RIGHT, 2);
        hears(3538, 1768);
        IDirectSound_SetMixBinHeadroom(device, DSMIXBIN_XTLK_FRONT_RIGHT, 0);
        // A bin without a way to two speakers stops the run at the call, and
        // the last list stays.
        refuses([&] { sound.send({{DSMIXBIN_FXSEND_15, 0}}); });
        refuses([&] { sound.send({}); });
        refuses([&] { sound.send({{DSMIXBIN_COUNT, DSBVOLUME_MIN}}); });
        hears(3538, 7071);
        // Null is the library's own list.
        IDirectSoundBuffer_SetMixBins(sound.buffer, nullptr);
        hears(7071, 7071);
    }
    std::vector<std::byte> data;
    for (int i = 0; i < 100; ++i) {
        add_block(data, {line(20000, 0), line(-3000, 0)});
    }
    Sound sound(data, 48000, 2);
    sound.play();
    hears(20000, -3000);
    sound.send({{DSMIXBIN_FRONT_RIGHT, 0}, {DSMIXBIN_FRONT_LEFT, -602}});
    hears(-1501, 20000);
    refuses([&] { sound.send({{DSMIXBIN_FRONT_CENTER, 0}}); });
    refuses([&] { sound.place(0, 0, 1); });

    // Sounds add up before the sum is held to 16 bits.
    Sound other(data, 48000, 2);
    other.play();
    hears(18499, 17000);
    sound.send({{DSMIXBIN_FRONT_LEFT, 0}, {DSMIXBIN_FRONT_RIGHT, 0}});
    hears(32767, -6000);
}

void check_distance()
{
    Sound sound(level(10000, 200), 48000);
    IDirectSoundBuffer_SetMinDistance(sound.buffer, 2, DS3D_DEFERRED);
    IDirectSoundBuffer_SetMaxDistance(sound.buffer, 32, DS3D_DEFERRED);
    IDirectSoundBuffer_SetRolloffFactor(sound.buffer, 1, DS3D_DEFERRED);
    sound.play();
    sound.place(0, 0, 2);
    hears(7071, 7071);
    // 4 times the least distance is 12.04 dB down, or 770 units, 0.25029.
    IDirectSoundBuffer_SetPosition(sound.buffer, 0, 0, 8, DS3D_DEFERRED);
    hears(7071, 7071); // not before the commit
    ngb::commit_sounds();
    hears(1770, 1770);
    // From the greatest distance on it stays at 16 times, 24.08 dB or 1541.
    sound.place(0, 0, 32);
    hears(442, 442);
    sound.place(0, 0, 3200);
    hears(442, 442);
    // Half the rolloff at 8 is 2.5 times, 7.95 dB or 508 units, 0.40098.
    IDirectSoundBuffer_SetRolloffFactor(sound.buffer, 0.5F, DS3D_DEFERRED);
    sound.place(0, 0, 8);
    hears(2835, 2835);
    // The distance is from the listener.
    ngb::place_listener(0, 0, 6);
    ngb::commit_sounds();
    hears(7071, 7071);
    ngb::place_listener(0, 0, 0);
    refuses([&] {
        IDirectSoundBuffer_SetPosition(sound.buffer, 0, 0, 8, DS3D_IMMEDIATE);
    });

    // A tenth of the speed of sound away from the listener lowers the pitch by
    // a tenth, which is 623 units.
    const auto &chip = *ngb::bank_buffer(sound.buffer);
    assert(chip.pitch() == 0);
    IDirectSoundBuffer_SetVelocity(sound.buffer, 0, 0, 34.2F, DS3D_DEFERRED);
    ngb::commit_sounds();
    assert(chip.pitch() == -623);
    IDirectSoundBuffer_SetVelocity(sound.buffer, 0, 0, -34.2F, DS3D_DEFERRED);
    ngb::commit_sounds();
    assert(chip.pitch() == 563);
}

// Characterize the two clocks of a moving one-shot. The game sees a whole
// number of blocks at 48 kHz. The two markers in the mix follow the Doppler
// pitch. Only an Xbox comparison can say which clock should stop the voice.
void check_moving_end()
{
    std::vector<std::byte> data;
    for (int i = 0; i < 200; ++i) {
        add_block(data, {line(i == 0 ? 10000 : i == 199 ? -10000 : 0, 0)});
    }
    struct Case {
        float speed;
        int pitch;
        unsigned last_marker; // blank number, or zero if the voice ended first
    };
    for (const auto [speed, pitch, last_marker] :
         {Case{0, 0, 16}, {34.2F, -623, 0}, {-34.2F, 563, 15}}) {
        for (bool listening : {false, true}) {
            Sound sound(data, 48000);
            sound.play();
            IDirectSoundBuffer_SetVelocity(sound.buffer, 0, 0, speed,
                                           DS3D_DEFERRED);
            sound.place(0, 0, 1);
            assert(ngb::bank_buffer(sound.buffer)->pitch() == pitch);
            for (unsigned blank = 1; blank <= 16; ++blank) {
                assert(sound.status() == DSBSTATUS_PLAYING);
                assert(sound.block() == (blank - 1) * 1001 / 80);
                if (listening) {
                    const auto heard = hear_blank();
                    const auto [low, high] = std::ranges::minmax(heard);
                    assert((high > 1000) == (blank == 1));
                    assert((low < -1000) == (blank == last_marker));
                } else {
                    ngb::pass_sound_blank();
                }
            }
            assert(!sound.status() && !sound.block());
        }
    }
}

void check_side()
{
    Sound sound(level(10000, 200), 48000);
    IDirectSoundBuffer_SetMinDistance(sound.buffer, 100, DS3D_DEFERRED);
    IDirectSoundBuffer_SetMaxDistance(sound.buffer, 200, DS3D_DEFERRED);
    sound.play();
    struct Case {
        D3DVECTOR place;
        int left, right;
    };
    const Case cases[] = {
        {{0, 0, 5}, 7071, 7071},
        {{5, 0, 0}, 0, 10000},
        {{-5, 0, 0}, 10000, 0},
        // The sine of 45 degrees to one side, and half of what is left of 1.
        {{5, 0, 5}, 3827, 9239},
        {{-5, 0, 5}, 9239, 3827},
        // The same behind. Right above, or below, is in the middle.
        {{5, 0, -5}, 3827, 9239},
        {{0, 5, 0}, 7071, 7071},
        // 45 degrees up from the right.
        {{5, 5, 0}, 3827, 9239},
        // The library takes 22.5 degrees where the tangent is a half.
        {{5, 0, 10}, 5556, 8315},
    };
    for (const auto &one : cases) {
        sound.place(one.place.x, one.place.y, one.place.z);
        hears(one.left, one.right);
    }
    // The left bin holds what goes left, wherever the sound is.
    sound.send({{DSMIXBIN_XTLK_FRONT_LEFT, 0}});
    sound.place(5, 0, 5);
    hears(3827, 0);
    // The centre is for both sides, and so is the front pair's own way.
    sound.send({{DSMIXBIN_FRONT_CENTER, 0}});
    hears(7071, 7071);
    sound.send({{DSMIXBIN_FRONT_LEFT, 0}});
    hears(10000, 0);
}

// A room that sends back one reflection after 0.01 seconds, as loud as the
// sound itself. Its echoes fall by 60 dB in a second.
constexpr DSI3DL2LISTENER plain_room{0,     0,      0,     1, 1, 0,
                                     0.01F, -10000, 0.01F, 0, 0, 5000};

// What a room makes of these samples, for this many frames.
std::vector<double> echo(const DSI3DL2LISTENER &settings,
                         const std::vector<int> &samples, size_t frames)
{
    ngb::set_listener_room(settings);
    ngb::sound::Reverb reverb;
    reverb.set(ngb::listener_room());
    std::vector<double> heard;
    // Blanks of any length give the same.
    for (size_t at = 0, count = 700; at < frames; at += count, count = 800) {
        std::vector<int64_t> input(count);
        for (size_t i = 0; i < count && at + i < samples.size(); ++i) {
            input[i] = int64_t(samples[at + i]) << 32;
        }
        ngb::sound::Mix mix;
        mix.clear(count);
        reverb.render(input, mix);
        for (const auto sum : mix.sides()) {
            heard.push_back(std::ldexp(double(sum), -32));
        }
    }
    return heard;
}

void check_room()
{
    // The sides of a sound in the room are alike, wherever it is. Its distance
    // and its volume count.
    {
        Sound sound(level(10000, 200), 48000);
        IDirectSoundBuffer_SetMinDistance(sound.buffer, 2, DS3D_DEFERRED);
        IDirectSoundBuffer_SetMaxDistance(sound.buffer, 32, DS3D_DEFERRED);
        sound.send({{DSMIXBIN_I3DL2, 0}});
        sound.play();
        sound.place(2, 0, 0);
        hears(0, 0); // the room is still silent
        ngb::set_listener_room(plain_room);
        const auto heard = hear_blank();
        for (size_t i = 0; i < heard.size(); ++i) {
            assert(heard[i] == (i < 2 * 480 ? 0 : 5000));
        }
        hears(5000, 5000);
        sound.place(8, 0, 0);
        hear_blank();
        hears(1251, 1251); // 770 units, 0.25029
        IDirectSoundBuffer_StopEx(sound.buffer, 0, 0);
        assert(hear_blank()[2 * 479] == 1251);
        hears(0, 0);
        // The two sides that reach the listener at once do not go this way.
        sound.send(
            {{DSMIXBIN_XTLK_FRONT_LEFT, 0}, {DSMIXBIN_XTLK_FRONT_RIGHT, 0}});
        sound.place(0, 0, 1);
        sound.play();
        hears(7071, 7071);
    }

    auto near = [](double value, double expected) {
        return std::fabs(value - expected) < 0.01;
    };
    // One loud sample comes back once, and then from each of the four lines,
    // two on each side and two more 3 dB down. A line's next turn is lower by
    // its length's share of the 60 dB.
    auto room = plain_room;
    room.lReflections = -10000;
    room.lReverb = 0;
    auto heard = echo(room, {16384}, 6000);
    std::vector<double> expected(heard.size());
    expected[2 * 960] = expected[2 * 960 + 1] = 8192;
    const size_t lengths[] = {1493, 1601, 1747, 1867};
    for (size_t n = 0; n < 4; ++n) {
        double part = n < 2 ? 8192 : 8192 * 0.70710678;
        for (size_t at = 960 + lengths[n]; 2 * at < heard.size();
             at += lengths[n]) {
            expected[2 * at + n % 2] += part;
            part *= std::pow(10, -3. * double(lengths[n]) / 48000);
        }
    }
    for (size_t i = 0; i < heard.size(); ++i) {
        assert(near(heard[i], expected[i]));
    }

    // With the lines mixed, 60 dB take as long.
    auto energy = [](const std::vector<double> &sides, double from) {
        double sum = 0;
        const auto at = size_t(from * 96000);
        for (size_t i = at; i < at + 9600; ++i) {
            sum += sides[i] * sides[i];
        }
        return 10 * std::log10(sum);
    };
    room.flDiffusion = 100;
    heard = echo(room, {16384}, 60000);
    assert(std::fabs(energy(heard, 0.5) - energy(heard, 1) - 30) < 1);
    room.flDecayTime = 4;
    room.flDensity = 100;
    heard = echo(room, {16384}, 60000);
    assert(std::fabs(energy(heard, 0.5) - energy(heard, 1) - 7.5) < 1);

    // The room takes from high sounds, here all that its filter can. A level
    // stays, and of the highest frequency c / (2 - c) is left.
    room = plain_room;
    room.lRoomHF = -10000;
    std::vector<int> samples(4000, 1000);
    assert(near(echo(room, samples, 4000)[7000], 500));
    for (size_t i = 1; i < samples.size(); i += 2) {
        samples[i] = -1000;
    }
    const double c = 1 - std::exp(-2 * 3.14159265358979 * 5000 / 48000);
    heard = echo(room, samples, 4000);
    assert(near(std::fabs(heard[7000]), 500 * c / (2 - c)));

    auto wrong = plain_room;
    wrong.flDecayTime = 0;
    refuses([&] { echo(wrong, {1}, 1); });
    ngb::set_listener_room(silent_room);
    hears(0, 0);
}

// What nobody hears goes on all the same.
void check_unheard()
{
    Sound heard(ramp(0, 100), 48000), again(ramp(0, 100), 48000);
    heard.play();
    for (int i = 0; i < 3; ++i) {
        hear_blank();
    }
    IDirectSoundBuffer_StopEx(heard.buffer, 0, 0);
    again.play();
    for (int i = 0; i < 3; ++i) {
        ngb::pass_sound_blank();
    }
    IDirectSoundBuffer_StopEx(again.buffer, 0, 0);
    assert(again.block() == heard.block() && again.block() == 37);
    again.play();
    const int next = hear_blank()[0];
    assert(next == half(2402) || next == half(2403));
}

// Two blanks of a sound with a slow filter, two more that somebody hears or
// nobody does, and then one that is heard. Before the last, the sound can stop
// and leave its echo alone.
std::vector<int16_t> heard_after(bool listened, bool stops)
{
    ngb::set_listener_room(silent_room);
    ngb::pass_sound_blank();
    auto room = plain_room;
    room.lReverb = 0;
    ngb::set_listener_room(room);
    Sound sound(ramp(0, 100), 48000);
    const auto slow = low_pass(-32768, 0x8000);
    IDirectSoundBuffer_SetFilter(sound.buffer, &slow);
    sound.send({{DSMIXBIN_XTLK_FRONT_LEFT, 0}, {DSMIXBIN_I3DL2, 0}});
    sound.play();
    hear_blank();
    hear_blank();
    if (stops) {
        IDirectSoundBuffer_StopEx(sound.buffer, 0, 0);
    }
    for (int i = 0; i < 2; ++i) {
        if (listened) {
            hear_blank();
        } else {
            ngb::pass_sound_blank();
        }
    }
    auto heard = hear_blank();
    // Four blanks in five are a frame longer. Ten make each run start alike.
    for (int i = 0; i < 4; ++i) {
        ngb::pass_sound_blank();
    }
    ngb::set_listener_room(silent_room);
    return heard;
}

// The filter of a sound and the echo in a room do not wait for a listener.
void check_unheard_state()
{
    for (bool stops : {false, true}) {
        const auto heard = heard_after(true, stops);
        assert(*std::ranges::max_element(heard) > 100);
        assert(heard_after(false, stops) == heard);
    }
}

// The parts of these blanks one after another, with a new sound in a new room.
struct Parts {
    std::vector<int64_t> sounds, reverb, added;
    std::vector<int> mix;
};
Parts hear_parts(int blanks)
{
    ngb::set_listener_room(silent_room);
    hear_blank();
    ngb::set_listener_room(plain_room);
    Sound sound(ramp(-6400, 200), 44100);
    sound.place(3, 0, 1);
    sound.play();
    Parts parts;
    ngb::listen([&](const ngb::BlankSound &blank) {
        for (auto [to, part] : {std::pair{&parts.sounds, blank.sounds},
                                {&parts.reverb, blank.reverb},
                                {&parts.added, blank.added}}) {
            to->insert(to->end(), part.begin(), part.end());
        }
        parts.mix.insert(parts.mix.end(), blank.mix.begin(), blank.mix.end());
    });
    for (int i = 0; i < blanks; ++i) {
        ngb::pass_sound_blank();
    }
    ngb::listen(nullptr);
    return parts;
}

// Louder than the mix can hold, on one side only.
int64_t frames_added;
void add_loud(ngb::sound::Mix &mix)
{
    for (size_t i = 0; i < mix.frames(); ++i) {
        mix.add(i, (30000 + ++frames_added % 5000) << 32, 0);
        mix.add_room(i, int64_t(30000) << 32);
    }
}

// What the port adds is only in the mix. The game's own parts are the same to
// the last bit, and it goes on when nobody listens.
void check_added()
{
    const auto alone = hear_parts(10);
    ngb::add_sound(add_loud);
    const auto both = hear_parts(10);
    const auto frames = frames_added;
    ngb::pass_sound_blank();
    assert(frames_added == frames + 800 || frames_added == frames + 801);
    ngb::add_sound(nullptr);
    ngb::pass_sound_blank();
    assert(frames_added <= frames + 801);

    // One of the two may have a frame more.
    const auto count = (std::min)(alone.mix.size(), both.mix.size());
    assert(count >= 16000);
    bool cut = false, echoed = false;
    for (size_t i = 0; i < count; ++i) {
        echoed |= alone.reverb[i] != 0;
        assert(alone.sounds[i] == both.sounds[i] &&
               alone.reverb[i] == both.reverb[i] && !alone.added[i]);
        const double sum = std::ldexp(
            double(both.sounds[i] + both.reverb[i] + both.added[i]), -32);
        cut |= sum > 32767;
        assert(std::fabs((std::min)(sum, 32767.0) - both.mix[i]) <= .5);
        assert(i % 2 == 0 || both.mix[i] == alone.mix[i]);
    }
    assert(cut && echoed);
    ngb::set_listener_room(silent_room);
    hears(0, 0);
}

void check_refusals()
{
    auto create = [](auto change) {
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_XBOX_ADPCM;
        format.nChannels = 1;
        format.nSamplesPerSec = 22050;
        format.wBitsPerSample = 4;
        format.nBlockAlign = 36;
        DSBUFFERDESC wanted{};
        wanted.dwSize = sizeof(wanted);
        wanted.dwFlags = DSBCAPS_LOCDEFER | DSBCAPS_CTRL3D;
        wanted.lpwfxFormat = &format;
        change(wanted, format);
        LPDIRECTSOUNDBUFFER made;
        IDirectSound_CreateSoundBuffer(device, &wanted, &made, nullptr);
    };
    refuses(
        [&] { create([](auto &, auto &format) { format.nChannels = 3; }); });
    refuses(
        [&] { create([](auto &, auto &format) { ++format.nBlockAlign; }); });
    refuses([&] { create([](auto &, auto &format) { ++format.wFormatTag; }); });
    refuses([&] {
        create([](auto &wanted, auto &) { wanted.dwFlags = DSBCAPS_LOCDEFER; });
    });
    refuses([] { IDirectSound_SetMixBinHeadroom(device, 0, 8); });

    Sound sound(level(1, 10), 48000);
    refuses([&] { IDirectSoundBuffer_SetCurrentPosition(sound.buffer, 1); });
    refuses([&] { IDirectSoundBuffer_SetCurrentPosition(sound.buffer, 360); });
    refuses([&] { IDirectSoundBuffer_SetLoopRegion(sound.buffer, 36, 360); });
    refuses([&] { IDirectSoundBuffer_Play(sound.buffer, 0, 0, 2); });
    refuses([&] { IDirectSoundBuffer_SetFrequency(sound.buffer, 48000); });
}
} // namespace

int main()
{
    set_up();
    check_blocks();
    check_samples();
    check_channels();
    check_loop();
    check_rate();
    check_volume();
    check_filter();
    check_bins();
    check_distance();
    check_moving_end();
    check_side();
    check_room();
    check_unheard();
    check_unheard_state();
    check_added();
    check_refusals();
    const auto &counts = ngb::bank_counts();
    assert(counts.created == counts.released && counts.looping == 1);
}
