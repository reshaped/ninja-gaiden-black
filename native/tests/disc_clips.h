#pragma once
#include "bank_buffer.h"
#include "sound_output.h"
#include "sound/bank.h"
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// What the sounds of the banks must be, worked out apart from the port's
// decoder and voices.
struct BankSound {
    unsigned rate{}, channels{};
    std::vector<int16_t> samples; // of every frame, with the channels in turn
    size_t loop_first{}, loop_end{}; // both 0 for a sound that ends

    size_t frames() const
    {
        return samples.size() / channels;
    }
};
// The sound of this number in a bank that the game has loaded.
BankSound decode_bank_sound(SoundBank *bank, int sound);

// One buffer's part of the mix, from a frame of the sound on.
class ExpectedClip
{
  public:
    ExpectedClip(BankSound sound, size_t first);
    // Add the blank that begins now to its sums, in steps of a sample.
    void add(const ngb::BankBuffer &buffer, std::span<double> sums);
    // Compare what the game reads of the buffer now.
    void check_place(const ngb::BankBuffer &buffer) const;
    void go_on(size_t mix_frames);
    size_t blanks() const
    {
        return passed;
    }
    // How many blanks it plays if nothing stops it, or 0 for a loop.
    size_t due() const;

  private:
    double sample(size_t frame, unsigned channel) const;
    size_t wrapped(size_t frame) const;
    BankSound sound;
    size_t first, passed{};
    uint64_t place, step{};
    double last{}, slope{}; // of the filter
};

// Follow the game's channels, and compare the sounds of the banks in every
// blank with what the game has playing.
class BankWatch
{
  public:
    struct Heard {
        int sound{}, channel{};
        unsigned turn{}, last_turn{};
        size_t blanks{}, due{}, filtered{};
        double loudest{-999}; // its highest level over a blank, in decibels
        double side{}; // how many decibels the right was louder by then
        bool ended{}; // by itself, and not because the game stopped it
        bool playing{}; // when the run was over
    };
    void hear(const ngb::BlankSound &blank);
    // The run is over.
    void finish();
    const std::vector<Heard> &heard() const
    {
        return stretches;
    }
    size_t most{}; // that played at once
    double loudest_room{-999};

  private:
    struct Voice {
        unsigned number; // of the buffer
        size_t stretch;
        ExpectedClip expected;
        long attenuation;
    };
    void check_level(Voice &voice, int channel, ngb::BankBuffer &buffer) const;
    std::vector<std::pair<int, Voice>> voices; // by the game's channel
    std::vector<Heard> stretches;
};

// Play every sound of a bank through DirectSound's calls and compare it with
// the decoder here. Return how many frames of the mix that took.
size_t check_bank_sounds(SoundBank *bank);
