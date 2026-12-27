#include "disc_clips.h"
#include "sound/channel.h"
#include "sound/play.h"
#include "system/main.h"
#include "dsound/ds3d.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>

// The SDK's own tables of IMA ADPCM. Nothing in the game reads them.
extern short adpcm_index_changes[16];
extern short adpcm_steps[89];
// The shares of a placed sound that its centre takes and gives, by degree.
extern FLOAT center_front_pair_gains[45];
extern FLOAT center_gains[45];

namespace
{
constexpr size_t block_frames = 64;
constexpr double blank_seconds = 1001 / 60000.;

const SoundHeader &header_of(SoundBank *bank, int sound)
{
    const auto offset =
        bank->offsets[SOUND_INDEX(sound)] & ~unsigned(SOUND_HAS_EXTRA);
    return *reinterpret_cast<const SoundHeader *>(
        reinterpret_cast<const char *>(bank) + offset);
}

const uint8_t *data_of(SoundBank *bank, int sound)
{
    const auto *extra = sound_extra(bank, sound);
    return extra
               ? reinterpret_cast<const uint8_t *>(extra + 1)
               : reinterpret_cast<const uint8_t *>(&header_of(bank, sound) + 1);
}

double decibels(double amplitude)
{
    return 20 * std::log10(amplitude + 1e-50);
}

bool playing(const ngb::BankBuffer *buffer)
{
    return buffer && buffer->status() & DSBSTATUS_PLAYING;
}

// The library estimates an angle from its tangent, in degrees. It is up to four
// degrees too low below 45, and as much too high above.
double estimated(double across, double along)
{
    return across < along ? across / along * 45
           : across > 0   ? 90 - along / across * 45
                          : 0;
}

// Whether the two sides get what a sound of this amplitude gives them from
// these angles. Only a placed sound has a centre, which takes from the others.
// Each bin is worked out alone, because one that is 64 decibels down is silent.
bool sides_match(double amplitude, bool placed, double azimuth,
                 double elevation, bool right, const double (&heard)[2])
{
    double front = 1, centre = 0;
    if (placed && azimuth < 45 && elevation < 45) {
        const auto a = size_t(azimuth), e = size_t(elevation);
        front -= double(center_front_pair_gains[a]) *
                 double(center_front_pair_gains[e]);
        centre = double(center_gains[a]) * double(center_gains[e]);
    }
    double off = 0.006 * amplitude + 3. / 65536;
    for (double *bin : {&front, &centre}) {
        *bin *= amplitude;
        const double level = decibels(*bin);
        if (level < -63.9) {
            off += level > -64.1 ? *bin : 0;
            *bin = 0;
        }
    }
    constexpr double radians = 3.14159265358979 / 180;
    const double side =
        std::sin(azimuth * radians) * std::cos(elevation * radians);
    const double far =
        front * std::sqrt((1 - side) / 2) + centre / std::sqrt(2);
    const double near =
        front * std::sqrt((1 + side) / 2) + centre / std::sqrt(2);
    return std::fabs(heard[right] - near) < off &&
           std::fabs(heard[!right] - far) < off;
}
} // namespace

// Read the 4 bits of each sample one after another, for one channel at a time.
BankSound decode_bank_sound(SoundBank *bank, int number)
{
    const auto &header = header_of(bank, number);
    const auto *data = data_of(bank, number);
    BankSound sound;
    sound.rate = unsigned(header.format.nSamplesPerSec);
    sound.channels = header.format.nChannels;
    const size_t channels = sound.channels;
    const size_t blocks = header.size / (36 * channels);
    sound.samples.resize(blocks * block_frames * channels);
    if (header.loop_start) {
        sound.loop_first = header.loop_start;
        sound.loop_end = header.loop_end;
    }
    for (size_t channel = 0; channel < channels; ++channel) {
        auto *out = &sound.samples[channel];
        for (size_t block = 0; block < blocks; ++block) {
            const auto *words = data + block * 36 * channels + channel * 4;
            int value = int16_t(words[0] + words[1] * 256);
            int index = words[2];
            for (size_t i = 0; i < block_frames; ++i, out += channels) {
                *out = int16_t(value);
                words += i % 8 == 0 ? 4 * channels : 0;
                const int bits = words[i % 8 / 2] >> (i % 2 * 4) & 15;
                int change = adpcm_steps[index] >> 3;
                for (int bit = 0; bit < 3; ++bit) {
                    if (bits >> bit & 1) {
                        change += adpcm_steps[index] >> (2 - bit);
                    }
                }
                value += bits & 8 ? -change : change;
                value = (std::max)(-32768, (std::min)(value, 32767));
                index += adpcm_index_changes[bits];
                index = (std::max)(0, (std::min)(index, 88));
            }
        }
    }
    return sound;
}

ExpectedClip::ExpectedClip(BankSound from, size_t frame)
    : sound(std::move(from)), first(frame), place(uint64_t(frame) << 32)
{
}

size_t ExpectedClip::wrapped(size_t frame) const
{
    const size_t length = sound.loop_end - sound.loop_first;
    return sound.loop_end && frame >= sound.loop_end
               ? sound.loop_first + (frame - sound.loop_first) % length
               : frame;
}

double ExpectedClip::sample(size_t frame, unsigned channel) const
{
    frame = wrapped(frame);
    return frame < sound.frames()
               ? sound.samples[frame * sound.channels + channel]
               : 0;
}

void ExpectedClip::add(const ngb::BankBuffer &buffer, std::span<double> sums)
{
    const double octaves = buffer.pitch() / 4096.;
    step = uint64_t(std::llround(std::ldexp(std::exp2(octaves), 32)));
    // The game's words for the filter, a frequency and a damping.
    const auto &filter = buffer.filter();
    const double frequency =
        std::exp2(int16_t(filter.adwCoefficients[0]) / 4096.);
    const double damping = double(filter.adwCoefficients[1]) / 32768;
    const auto sends = buffer.sends();
    const double left[] = {sends.sides.left[0] / 65536.,
                           sends.sides.left[1] / 65536.};
    const double right[] = {sends.sides.right[0] / 65536.,
                            sends.sides.right[1] / 65536.};
    for (size_t i = 0; i < sums.size() / 2; ++i) {
        const uint64_t at = place + i * step;
        const size_t frame = size_t(at >> 32);
        if (!sound.loop_end && frame >= sound.frames()) {
            break;
        }
        const double way = double(at >> 16 & 0xffff) / 65536;
        for (unsigned channel = 0; channel < sound.channels; ++channel) {
            double value = sample(frame, channel) * (1 - way) +
                           sample(frame + 1, channel) * way;
            if (sound.channels == 1) {
                slope += frequency * (value - last - damping * slope);
                value = last += frequency * slope;
            }
            sums[2 * i] += value * left[channel];
            sums[2 * i + 1] += value * right[channel];
        }
    }
}

size_t ExpectedClip::due() const
{
    const double seconds = double(sound.frames() - first) / sound.rate;
    return sound.loop_end ? 0 : size_t(std::ceil(seconds / blank_seconds));
}

void ExpectedClip::check_place(const ngb::BankBuffer &buffer) const
{
    // The frames that have passed at the exact rate, in whole blocks.
    const auto frames =
        size_t(uint64_t(passed) * sound.rate * 1001 / 60000 + first);
    assert(buffer.position() == wrapped(frames / block_frames * block_frames) /
                                    block_frames * 36 * sound.channels);
}

void ExpectedClip::go_on(size_t mix_frames)
{
    // Keep a loop's place small, so that it stays exact.
    place += step * mix_frames;
    place =
        (uint64_t(wrapped(size_t(place >> 32))) << 32) | (place & 0xffffffff);
    ++passed;
}

// The game's side of a buffer's levels. A sound of one channel sends to the
// room at its volume and its distance alone. The two sides get that by where it
// is. A sound without a place is straight ahead.
void BankWatch::check_level(Voice &voice, int channel,
                            ngb::BankBuffer &buffer) const
{
    const auto &from = channels[channel];
    if (!from.attenuation_dirty) {
        voice.attenuation = from.attenuation;
    }
    const auto sends = buffer.sends();
    const double left = sends.sides.left[0] / 65536.;
    const double right = sends.sides.right[from.format.nChannels - 1] / 65536.;
    double level = double(voice.attenuation) / 100;
    if (from.format.nChannels == 2) {
        assert(std::fabs(decibels(left) - level) < 0.05 || level < -40);
        assert(left == right && !sends.sides.left[1] && !sends.sides.right[0]);
        return;
    }
    const auto &source = buffer.source(0);
    double azimuth = 0, elevation = 0;
    bool to_right = false;
    if (from.placed == 1) {
        const auto &place = from.place;
        assert(place.x == source.vPosition.x && place.y == source.vPosition.y &&
               place.z == source.vPosition.z);
        const double distance = std::hypot(place.x, place.y, place.z);
        const double least = double(source.flMinDistance);
        const double most = double(source.flMaxDistance);
        assert(least > 0 && most > least);
        level -=
            decibels(1 + double(source.flRolloffFactor) *
                             (std::clamp(distance, least, most) / least - 1));
        const double wide = std::fabs(double(place.x));
        azimuth = estimated(wide, std::fabs(double(place.z)));
        azimuth = place.z < 0 ? 180 - azimuth : azimuth;
        elevation = estimated(std::fabs(double(place.y)),
                              std::hypot(double(place.x), double(place.z)));
        to_right = place.x > 0;
    }
    const double amplitude = std::pow(10, level / 20);
    // A gain has 16 bits below 1, and an attenuation counts 64ths of a decibel
    // up to 64 decibels. What is lower is silent.
    const double off =
        level > -63.9 ? 0.006 * amplitude + 2. / 65536 : amplitude + 1e-9;
    assert(std::fabs(sends.room / 65536. - amplitude) < off);
    // The centre goes by whole degrees, and an angle can be close to one.
    const double heard[2] = {left, right};
    bool match = false;
    for (const double a : {azimuth, azimuth + 0.001}) {
        for (const double e : {elevation, elevation + 0.001}) {
            match |=
                sides_match(amplitude, from.placed, a, e, to_right, heard) ||
                sides_match(amplitude, from.placed, std::fabs(a - 0.001),
                            std::fabs(e - 0.001), to_right, heard);
        }
    }
    assert(match);
    // The pitch is the rate's, and what the speed can do to it.
    const double rate =
        4096 * std::log2(double(from.format.nSamplesPerSec) / 48000);
    const auto &speed = source.vVelocity;
    const double change = std::hypot(speed.x, speed.y, speed.z) / 342;
    assert(change < 1 && std::fabs(buffer.pitch() - rate) <=
                             1.01 - 4096 * std::log2(1 - change));
}

void BankWatch::hear(const ngb::BlankSound &blank)
{
    const auto turn = unsigned(system_state.frame_count);
    auto gone = [&](const auto &entry) {
        const auto &[channel, voice] = entry;
        const auto *buffer = ngb::bank_buffer(channels[channel].buffer);
        if (playing(buffer) && buffer->number() == voice.number) {
            return false;
        }
        auto &heard = stretches[voice.stretch];
        heard.last_turn = turn;
        heard.ended = heard.blanks == heard.due;
        return true;
    };
    std::erase_if(voices, gone);
    for (int i = 0; i < SOUND_CHANNELS; ++i) {
        const auto *buffer = ngb::bank_buffer(channels[i].buffer);
        if (!playing(buffer) ||
            std::any_of(voices.begin(), voices.end(),
                        [&](const auto &entry) { return entry.first == i; })) {
            continue;
        }
        const auto &from = channels[i];
        const size_t frame =
            buffer->position() / from.format.nBlockAlign * block_frames;
        ExpectedClip expected(decode_bank_sound(from.bank, from.sound), frame);
        Heard first;
        // The record of what the game plays has the whole number.
        const int asked = channel_uses[i].sound;
        first.sound =
            SOUND_INDEX(asked) == SOUND_INDEX(from.sound) ? asked : from.sound;
        first.channel = i;
        first.turn = turn;
        first.due = expected.due();
        assert(bool(buffer->status() & DSBSTATUS_LOOPING) == !first.due);
        voices.push_back({i,
                          {buffer->number(), stretches.size(),
                           std::move(expected), DSBVOLUME_MIN}});
        stretches.push_back(first);
    }
    most = (std::max)(most, voices.size());

    std::vector<double> sums(blank.sounds.size()), part(sums.size());
    for (auto &[channel, voice] : voices) {
        auto &buffer = *ngb::bank_buffer(channels[channel].buffer);
        check_level(voice, channel, buffer);
        voice.expected.check_place(buffer);
        std::fill(part.begin(), part.end(), 0);
        voice.expected.add(buffer, part);
        double energy[2]{};
        for (size_t i = 0; i < part.size(); ++i) {
            sums[i] += part[i];
            energy[i % 2] += part[i] * part[i];
        }
        auto &heard = stretches[voice.stretch];
        ++heard.blanks;
        const auto &words = buffer.filter().adwCoefficients;
        heard.filtered += words[0] || words[1] != FILTER_GAIN_ONE;
        const double level = decibels(
            std::sqrt((energy[0] + energy[1]) / double(part.size())) / 32768);
        if (level > heard.loudest) {
            heard.loudest = level;
            heard.side =
                decibels(std::sqrt(energy[1])) - decibels(std::sqrt(energy[0]));
        }
        voice.expected.go_on(part.size() / 2);
    }
    for (size_t i = 0; i < sums.size(); ++i) {
        const double mixed = std::ldexp(double(blank.sounds[i]), -32);
        if (std::fabs(mixed - sums[i]) > 0.01) {
            std::fprintf(stderr,
                         "The sounds of the banks add up to %.3f, not %.3f, in "
                         "turn %u with %zu of them\n",
                         mixed, sums[i], turn, voices.size());
            for (const auto &[channel, voice] : voices) {
                std::fprintf(stderr, "Channel %d has sound %#x\n", channel,
                             stretches[voice.stretch].sound);
            }
            std::abort();
        }
    }
    double energy = 0;
    for (const auto value : blank.reverb) {
        const double sample = std::ldexp(double(value), -47);
        energy += sample * sample;
    }
    loudest_room =
        (std::max)(loudest_room,
                   decibels(std::sqrt(energy / double(blank.reverb.size()))));
}

void BankWatch::finish()
{
    for (const auto &[channel, voice] : voices) {
        auto &heard = stretches[voice.stretch];
        heard.last_turn = unsigned(system_state.frame_count);
        heard.playing = playing(ngb::bank_buffer(channels[channel].buffer));
        heard.ended = !heard.playing && heard.blanks == heard.due;
    }
    voices.clear();
}

size_t check_bank_sounds(SoundBank *bank)
{
    size_t frames = 0;
    for (int number = 0; number < int(bank->count); ++number) {
        if (!bank->offsets[number]) {
            continue;
        }
        auto &header = const_cast<SoundHeader &>(header_of(bank, number));
        LPDIRECTSOUNDBUFFER made;
        sound_buffer_create(&header.format, &made);
        auto *buffer = ngb::bank_buffer(made);
        buffer->set_data(data_of(bank, number), header.size);
        buffer->set_headroom(0);
        const DSFILTERDESC none{DWORD(header.format.nChannels == 1
                                          ? DSFILTER_MODE_DLS2
                                          : DSFILTER_MODE_BYPASS),
                                0,
                                {0, FILTER_GAIN_ONE, 0, 0}};
        buffer->set_filter(none);
        const size_t block = header.format.nBlockAlign;
        if (header.loop_start) {
            buffer->set_loop(header.loop_start / block_frames * block,
                             (header.loop_end - header.loop_start) /
                                 block_frames * block);
        }
        buffer->play(header.loop_start ? DSBPLAY_LOOPING : 0);
        // Each of two channels has its own side, whole. A single one is on both
        // sides, 3 dB down. The clip below takes these from the buffer.
        const auto [left, right] = buffer->sends().sides;
        if (header.format.nChannels == 2) {
            assert(left[0] == 65536 && !left[1]);
            assert(right[1] == 65536 && !right[0]);
        } else {
            assert(left[0] == 46341 && right[0] == 46341);
        }
        const auto sound = decode_bank_sound(bank, number);
        ExpectedClip expected(sound, 0);
        const size_t whole = size_t(double(sound.loop_end ? 2 * sound.loop_end
                                                          : sound.frames()) /
                                    sound.rate / blank_seconds) +
                             1;
        ngb::listen([&](const ngb::BlankSound &blank) {
            std::vector<double> sums(blank.sounds.size());
            expected.check_place(*buffer);
            expected.add(*buffer, sums);
            for (size_t i = 0; i < sums.size(); ++i) {
                assert(std::fabs(std::ldexp(double(blank.sounds[i]), -32) -
                                 sums[i]) < 0.01);
            }
            frames += sums.size() / 2;
            expected.go_on(sums.size() / 2);
        });
        for (size_t blank = 0; blank < whole; ++blank) {
            assert(playing(buffer));
            ngb::pass_sound_blank();
        }
        ngb::listen(nullptr);
        assert(playing(buffer) == bool(sound.loop_end));
        buffer->stop();
        ngb::release_bank_buffer(*buffer);
    }
    return frames;
}
