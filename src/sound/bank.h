// a sound bank holds short samples for playback from memory
#ifndef SOUND_BANK_H
#define SOUND_BANK_H

#include <dsound.h>

// a bank's sound: this header, its SoundExtra if it has one, then its data
struct SoundHeader {
    unsigned int size : 24; // the size of its data, in bytes
    // a placed sound's index in sound_mix_bin_sets (sound/hooks.h)
    unsigned int mix_bins : 8;
    WAVEFORMATEX format;
    // samples per block. looping sounds require a nonzero value
    unsigned short samples_per_block;
    // loop range in samples, excluding loop_end. a zero start disables looping
    unsigned int loop_start;
    unsigned int loop_end;
};

struct SoundBank {
    unsigned int count;
    // from the bank's start to each sound, or 0 for a sound it lacks
    unsigned int offsets[1];
};

// set in the offset of a sound that has a SoundExtra
#define SOUND_HAS_EXTRA 0x80000000
// a bank sound's index in its bank, from its number
#define SOUND_INDEX(sound) ((sound) & 0xff)

// negative distances use sound_min_distance and sound_max_distance. negative
// rolloff selects CHANNEL_ROLLOFF_DEFAULT
struct SoundExtra {
    float min_distance;
    float max_distance;
    float rolloff;
    short gain; // play at (100 + gain)% of the requested volume
    short filter; // an index in the sound table's filters, or 0 for none
};

// the SoundExtra of bank's sound, or null for none
inline SoundExtra *sound_extra(SoundBank *bank, int sound)
{
    if (SOUND_INDEX(sound) < bank->count &&
        (bank->offsets[SOUND_INDEX(sound)] & SOUND_HAS_EXTRA)) {
        return (SoundExtra *)((char *)bank +
                              (bank->offsets[SOUND_INDEX(sound)] &
                               ~SOUND_HAS_EXTRA) +
                              sizeof(SoundHeader));
    }
    return 0;
}

#define COMMON_BANK_FILE 0x841 // its id in the directory
#define COMMON_BANK_SIZE 0xd9800

// the bank of every sound numbered below SOUND_BANK_NONE (sound/play.h), once
// COMMON_BANK_FILE has been read into it
extern char common_bank[COMMON_BANK_SIZE];

// read COMMON_BANK_FILE into common_bank. the calling task waits for it. with
// no room in the read queue it reads nothing
void common_bank_load(void);

#endif
