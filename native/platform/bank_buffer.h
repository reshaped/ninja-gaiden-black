#pragma once
#include "sound/clip.h"
#include <dsound.h>
#include <memory>

class CDirectSoundVoiceSettings;
struct Source3d;

// The DirectSound buffers that play the sounds of a bank, from Xbox ADPCM where
// the game has it in memory. The recovered library in sdk/dsound works out what
// the game's calls mean for the chip: the pitch, and the attenuation of each
// mix bin. Here the chip's part follows, which is to play that.
namespace ngb
{
class BankBuffer : public IDirectSoundBuffer
{
  public:
    explicit BankBuffer(const DSBUFFERDESC &wanted);
    ~BankBuffer();
    BankBuffer(const BankBuffer &) = delete;
    BankBuffer &operator=(const BankBuffer &) = delete;

    void set_data(const void *data, DWORD bytes);
    void set_loop(DWORD start, DWORD bytes);
    void set_volume(LONG hundredths);
    void set_headroom(DWORD hundredths);
    // Null stands for the library's own list.
    void set_mix_bins(const DSMIXBINS *bins);
    void set_filter(const DSFILTERDESC &filter);
    // What the game sets of the place of a sound with one channel. Name each
    // change with the library's SOURCE_ bit. It counts from the next commit.
    Source3d &source(DWORD changed);
    // Work out what the listener hears of the place, if the sound plays.
    void commit();
    void seek(DWORD byte);
    DWORD position() const
    {
        return cursor;
    }
    void play(DWORD how);
    void stop()
    {
        flags = 0;
    }
    DWORD status() const
    {
        return flags;
    }

    // How many buffers there have been with this one. A later one can have the
    // same address.
    unsigned number() const
    {
        return made;
    }
    // The filter that the game gave it last.
    const DSFILTERDESC &filter() const
    {
        return given_filter;
    }

    // The sound's settings now, as the chip would have them.
    int pitch() const;
    sound::Sends sends() const;

    void render(sound::Mix &mix);
    void advance(size_t mix_frames);

  private:
    struct Pan {
        double left, right;
    };
    Pan pan() const;
    struct Voice;
    struct Release {
        void operator()(Voice *voice) const;
    };
    CDirectSoundVoiceSettings &settings() const;
    std::unique_ptr<Voice, Release> voice;
    unsigned made;
    WAVEFORMATEX format;
    sound::Clip clip;
    DSFILTERDESC given_filter{DSFILTER_MODE_BYPASS, 0, {0, 0x8000, 0, 0}};
    // What the game reads back. The place is a whole block, and the part of the
    // way to the next one is kept apart. It follows the blanks at the exact
    // rate of the format, and what is heard follows the pitch.
    DWORD bytes{}, cursor{}, loop_start{}, loop_bytes{}, flags{};
    uint64_t part{};
};

// The bank's buffer at this address, or null for another one.
BankBuffer *bank_buffer(LPDIRECTSOUNDBUFFER buffer);
LPDIRECTSOUNDBUFFER create_bank_buffer(const DSBUFFERDESC &wanted);
void release_bank_buffer(BankBuffer &buffer);

// What the bank's buffers have done since the start.
struct BankCounts {
    unsigned created, released, played, looping, wrapped, ended;
};
const BankCounts &bank_counts();

// Work out the places of the sounds that play.
void commit_bank_buffers();
// Add every sound that plays to the mix of one blank.
void render_bank_buffers(sound::Mix &mix);
// A blank has passed. Let every sound that plays go on by it, and by this many
// frames of the mix.
void advance_bank_buffers(size_t mix_frames);
} // namespace ngb
