#include "bank_buffer.h"
#include "sound_device.h"
#include "dsound/settings.h"
#include "dsound/voice.h"
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
std::vector<std::unique_ptr<ngb::BankBuffer>> buffers;
ngb::BankCounts counts;

[[noreturn]] void refuse(const std::string &what)
{
    throw std::runtime_error("sound of a bank: " + what);
}

// The mix bins that have a way to stereo output. A sound of two channels has
// only the speakers' own.
bool has_way(DWORD bin, bool placed)
{
    switch (bin) {
    case DSMIXBIN_FRONT_LEFT:
    case DSMIXBIN_FRONT_RIGHT:
    case DSMIXBIN_LOW_FREQUENCY:
        return true;
    case DSMIXBIN_FRONT_CENTER:
    case DSMIXBIN_XTLK_FRONT_LEFT:
    case DSMIXBIN_XTLK_FRONT_RIGHT:
    case DSMIXBIN_XTLK_BACK_LEFT:
    case DSMIXBIN_XTLK_BACK_RIGHT:
    case DSMIXBIN_I3DL2:
        return placed;
    default:
        return false;
    }
}

// The amplitude of one of two sides that share a sound's power.
constexpr double half_power = 0.70710678118654752;

int32_t scaled(int32_t gain, double by)
{
    return int32_t(std::lround(gain * by));
}
} // namespace

namespace ngb
{
// The library's voice for one buffer. It holds no voice of the chip, so its
// calls only work out what it would have told one.
struct BankBuffer::Voice final : CMcpxVoice {
    explicit Voice(CDirectSoundVoiceSettings *settings)
        : CMcpxVoice(nullptr, settings)
    {
    }
    BOOL ServiceVoice() override
    {
        refuse("the library served a voice");
    }
    BOOL ScheduleEvent(DWORD, REFERENCE_TIME, DWORD) override
    {
        refuse("the library set a voice's timer");
    }
    void CancelScheduledEvent(DWORD) override
    {
        refuse("the library stopped a voice's timer");
    }
    void OnEvent(DWORD, DWORD) override
    {
        refuse("the library had a voice's event");
    }
};

void BankBuffer::Release::operator()(Voice *voice) const
{
    voice->Release();
}

CDirectSoundVoiceSettings &BankBuffer::settings() const
{
    return *voice->m_pSettings;
}

BankBuffer::BankBuffer(const DSBUFFERDESC &wanted)
    : made(++counts.created), format(*wanted.lpwfxFormat),
      clip(format.nChannels)
{
    auto *settings = new CDirectSoundVoiceSettings;
    const auto taken =
        settings->Initialize(wanted.dwFlags, &format, wanted.lpMixBins);
    voice.reset(new Voice(settings));
    settings->Release(); // The voice has its own hold on them.
    if (taken != DS_OK || voice->InitializeVoice(FALSE) != DS_OK) {
        refuse("the library refused its settings");
    }
}

BankBuffer::~BankBuffer() = default;

void BankBuffer::set_data(const void *data, DWORD size)
{
    const std::span blocks(static_cast<const std::byte *>(data), size);
    if (flags || bool(data) != bool(size)) {
        refuse("its data changed while it played");
    }
    if (!sound::valid_blocks(blocks, format.nChannels)) {
        refuse("invalid blocks of data");
    }
    clip.set_blocks(blocks);
    bytes = loop_bytes = size;
    cursor = loop_start = 0;
    part = 0;
}

void BankBuffer::set_loop(DWORD start, DWORD size)
{
    if (start % format.nBlockAlign || size % format.nBlockAlign) {
        refuse("a loop inside a block");
    }
    clip.set_loop(start / format.nBlockAlign * sound::block_frames,
                  size / format.nBlockAlign * sound::block_frames);
    loop_start = start;
    loop_bytes = size;
}

void BankBuffer::set_volume(LONG hundredths)
{
    if (hundredths < DSBVOLUME_MIN || hundredths > 0) {
        refuse("volume out of range: " + std::to_string(hundredths));
    }
    settings().m_lVolume = hundredths - settings().m_lHeadroom;
}

void BankBuffer::set_headroom(DWORD hundredths)
{
    if (hundredths > DWORD(-DSBVOLUME_MIN)) {
        refuse("headroom out of range: " + std::to_string(hundredths));
    }
    settings().SetHeadroom(hundredths);
}

void BankBuffer::set_mix_bins(const DSMIXBINS *bins)
{
    if (bins && (!bins->dwMixBinCount ||
                 bins->dwMixBinCount > DSMIXBIN_ASSIGNMENT_MAX ||
                 !bins->lpMixBinVolumePairs)) {
        refuse("invalid mix bins");
    }
    for (DWORD i = 0; bins && i < bins->dwMixBinCount; ++i) {
        // Refuse a bin here and not in the mix, so that a run stops at the same
        // call whether or not anybody listens.
        const auto &send = bins->lpMixBinVolumePairs[i];
        if (send.dwMixBin >= DSMIXBIN_COUNT ||
            (send.lVolume > DSBVOLUME_MIN &&
             !has_way(send.dwMixBin, format.nChannels == 1))) {
            refuse("sent to mix bin " + std::to_string(send.dwMixBin));
        }
    }
    if (bins) {
        note_low_frequencies(*bins);
    }
    settings().SetMixBinList(bins);
}

// The game filters a sound of one channel in this mode alone, and passes one of
// two by its filter. The first word is a frequency at or below 0, in 4096ths of
// an octave. The second is a damping, where 0x8000 is 1.
void BankBuffer::set_filter(const DSFILTERDESC &filter)
{
    const auto &word = filter.adwCoefficients;
    if (format.nChannels == 2 && filter.dwMode == DSFILTER_MODE_BYPASS) {
        given_filter = filter;
        return;
    }
    if (format.nChannels != 1 || filter.dwMode != DSFILTER_MODE_DLS2 ||
        filter.dwQCoefficient || (word[0] && word[0] < 0x8000) ||
        word[0] > 0xffff || !word[1] || word[1] > 0x8000 || word[2] ||
        word[3]) {
        refuse("filter of mode " + std::to_string(filter.dwMode));
    }
    given_filter = filter;
    clip.set_filter(std::exp2(int16_t(word[0]) / 4096.), word[1] / 32768.);
}

Source3d &BankBuffer::source(DWORD changed)
{
    if (!settings().m_p3d) {
        refuse("a place for a sound of two channels");
    }
    auto &source = settings().m_p3d->Source;
    source.dwFlags |= changed;
    return source;
}

// The library's CMcpxVoice::Commit3dSettings, which reaches the listener
// through the chip. As there, a sound that does not play yet waits for its
// start.
void BankBuffer::commit()
{
    if (!settings().m_p3d || !(flags & DSBSTATUS_PLAYING)) {
        return;
    }
    auto &place = *settings().m_p3d;
    auto &heard = *settings().m_p3dResults;
    auto &all = sound_settings();
    dsound_calculate_3d_geometry(&all.m_3dListener, &place.Source);
    dsound_calculate_3d(&all.m_3dListener, &place.Source, &all.m_I3dl2Listener,
                        &place.I3dl2, &heard);
    // The game sets nothing behind a wall, which these two filters are for.
    if (heard.lDirectFilter || heard.lRoomFilter) {
        refuse("a filter for its place");
    }
    place.Source.dwFlags = 0;
    place.I3dl2.dwFlags = 0;
    heard.dwFlags = 0;
}

void BankBuffer::seek(DWORD byte)
{
    if (byte >= bytes || byte % format.nBlockAlign) {
        refuse("position " + std::to_string(byte) + " of " +
               std::to_string(bytes) + " bytes");
    }
    cursor = byte;
    part = 0;
    clip.seek(byte / format.nBlockAlign * sound::block_frames);
}

void BankBuffer::play(DWORD how)
{
    if (how & ~DWORD(DSBPLAY_LOOPING) || !bytes) {
        refuse("cannot play with flags " + std::to_string(how));
    }
    flags = DSBSTATUS_PLAYING | (how ? DSBSTATUS_LOOPING : 0);
    ++counts.played;
    counts.looping += how != 0;
    commit();
}

int BankBuffer::pitch() const
{
    DWORD word;
    voice->GetPitch(&word);
    return int16_t(word >> 16);
}

// How much of a placed sound's amplitude each side gets. The library's angles
// are right of ahead and up, in degrees, and it chooses the chip's filters of a
// head by them. Those filters need a program for the chip's signal processor,
// which the disc only has encrypted. This stands in for both. The two sides
// share the sound's power by how far it is to one side, so ahead, behind and
// above are alike.
BankBuffer::Pan BankBuffer::pan() const
{
    constexpr double radians = std::numbers::pi / 180;
    const auto *place = settings().m_p3dResults;
    const double side = place
                            ? std::sin(double(place->flAzimuth) * radians) *
                                  std::cos(double(place->flElevation) * radians)
                            : 0;
    return {std::sqrt((1 - side) / 2), std::sqrt((1 + side) / 2)};
}

// The library packs the attenuations of a voice's 8 slots into three words.
// Slot n of a sound with two channels carries channel n modulo 2, as in a
// stream. A sound with one channel is the same in every slot.
sound::Sends BankBuffer::sends() const
{
    VoiceVolumes packed;
    voice->GetVolumes(&packed);
    const uint32_t a = uint32_t(packed.adwVolumeA[0]);
    const uint32_t b = uint32_t(packed.adwVolumeB[0]);
    const uint32_t c = uint32_t(packed.adwVolumeC[0]);
    const unsigned levels[DSMIXBIN_ASSIGNMENT_MAX] = {
        a >> 4 & 0xfff,
        a >> 20,
        b >> 4 & 0xfff,
        b >> 20,
        c >> 4 & 0xfff,
        c >> 20,
        (a & 15) | (b & 15) << 4 | (c & 15) << 8,
        (a >> 16 & 15) | (b >> 16 & 15) << 4 | (c >> 16 & 15) << 8};

    const auto place = pan();
    sound::Sends sends;
    auto &sides = sends.sides;
    for (DWORD i = 0; i < settings().m_dwMixBinCount; ++i) {
        const DWORD bin = settings().m_abMixBins[i];
        const size_t channel = i % format.nChannels;
        const int32_t gain = mix_bin_gain(bin, levels[i]);
        switch (bin) {
        case DSMIXBIN_FRONT_LEFT:
            sides.left[channel] += gain;
            break;
        case DSMIXBIN_FRONT_RIGHT:
            sides.right[channel] += gain;
            break;
        case DSMIXBIN_XTLK_FRONT_LEFT:
        case DSMIXBIN_XTLK_BACK_LEFT:
            sides.left[channel] += scaled(gain, place.left);
            break;
        case DSMIXBIN_XTLK_FRONT_RIGHT:
        case DSMIXBIN_XTLK_BACK_RIGHT:
            sides.right[channel] += scaled(gain, place.right);
            break;
        case DSMIXBIN_FRONT_CENTER:
            sides.left[channel] += scaled(gain, half_power);
            sides.right[channel] += scaled(gain, half_power);
            break;
        case DSMIXBIN_I3DL2:
            sends.room += gain;
            break;
        }
    }
    return sends;
}

void BankBuffer::render(sound::Mix &mix)
{
    if (flags & DSBSTATUS_PLAYING) {
        clip.set_pitch(pitch());
        clip.render(sends(), flags & DSBSTATUS_LOOPING, mix);
    }
}

void BankBuffer::advance(size_t mix_frames)
{
    if (!(flags & DSBSTATUS_PLAYING)) {
        return;
    }
    const bool looping = flags & DSBSTATUS_LOOPING;
    clip.set_pitch(pitch());
    clip.advance(mix_frames, looping);
    // A blank lasts 1001/60000 of a second.
    constexpr uint64_t block = 60000 * sound::block_frames;
    part += uint64_t(format.nSamplesPerSec) * 1001;
    cursor += DWORD(part / block) * format.nBlockAlign;
    part %= block;
    if (looping) {
        if (cursor >= loop_start + loop_bytes) {
            cursor = loop_start + (cursor - loop_start) % loop_bytes;
            ++counts.wrapped;
        }
    } else if (cursor >= bytes) {
        flags = cursor = 0;
        part = 0;
        clip.seek(0);
        ++counts.ended;
    }
}

BankBuffer *bank_buffer(LPDIRECTSOUNDBUFFER buffer)
{
    for (const auto &open : buffers) {
        if (open.get() == buffer) {
            return open.get();
        }
    }
    return nullptr;
}

LPDIRECTSOUNDBUFFER create_bank_buffer(const DSBUFFERDESC &wanted)
{
    const auto &made = wanted.lpwfxFormat;
    if (!made || made->wFormatTag != WAVE_FORMAT_XBOX_ADPCM ||
        made->wBitsPerSample != 4 || !made->nChannels || made->nChannels > 2 ||
        made->nBlockAlign != sound::channel_bytes * made->nChannels ||
        made->nSamplesPerSec < DSBFREQUENCY_MIN ||
        made->nSamplesPerSec > DSBFREQUENCY_MAX) {
        refuse("unknown format");
    }
    if (wanted.dwSize != sizeof(wanted) || wanted.dwBufferBytes ||
        wanted.lpMixBins ||
        wanted.dwFlags != DWORD(DSBCAPS_LOCDEFER |
                                (made->nChannels == 1 ? DSBCAPS_CTRL3D : 0))) {
        refuse("unknown kind of buffer");
    }
    return buffers.emplace_back(std::make_unique<BankBuffer>(wanted)).get();
}

void release_bank_buffer(BankBuffer &buffer)
{
    if (buffer.status()) {
        refuse("released while it plays");
    }
    ++counts.released;
    std::erase_if(buffers,
                  [&](const auto &open) { return open.get() == &buffer; });
}

const BankCounts &bank_counts()
{
    return counts;
}

void commit_bank_buffers()
{
    for (const auto &open : buffers) {
        open->commit();
    }
}

void render_bank_buffers(sound::Mix &mix)
{
    for (const auto &open : buffers) {
        open->render(mix);
    }
}

void advance_bank_buffers(size_t mix_frames)
{
    for (const auto &open : buffers) {
        open->advance(mix_frames);
    }
}
} // namespace ngb
