#pragma once
#include "disc_clips.h"
#include "sound_output.h"
#include "sound_reference.h"
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

struct ADX_TALK;

// Listen to the streams and compare every blank with what the game has asked
// for.
// The game's own calls say which players sound and at what volume. The samples
// come from the independent decoder. A player that the game stopped, paused or
// turned down to nothing must leave silence.
class SoundWatch
{
  public:
    // The track behind a music number or the number of a stream sound.
    using Tracks = std::function<AdxTrack(bool music, int number)>;
    explicit SoundWatch(Tracks tracks);
    ~SoundWatch();
    SoundWatch(const SoundWatch &) = delete;
    SoundWatch &operator=(const SoundWatch &) = delete;

    // One stretch of a track, from the first blank that hears its player.
    struct Heard {
        std::string name;
        // The game's turns when it had asked for it and at that first blank,
        // and the blanks between them in which nothing held the player.
        unsigned asked{}, turn{}, waited{};
        // The blanks that heard it, and those of them at no volume.
        size_t blanks{}, still{};
        double loudest{-999}; // its highest level over a blank, in decibels
        size_t played{}; // frames of the track, with those of each loop
        size_t source{}, loop_end{};
        unsigned rate{};
        // The library drops up to 31 samples at the end of a track, and it can
        // go over 16 that it has not passed on when it decodes the last block.
        // Count the frames of the track that differ by just that, and name
        // those that differ in another way.
        size_t dropped{}, overwritten{};
        std::vector<size_t> wrong;
    };
    const std::vector<Heard> &heard() const
    {
        return stretches;
    }
    // Blanks so far, those with no player that sounds and those that were not
    // silent all the same.
    size_t blanks{}, quiet{}, stray{};
    // Keep every sample of the whole mix here too, if a test wants them.
    std::vector<int16_t> *record{};
    // The sounds of the banks, which this follows as well.
    BankWatch banks;
    // A number for all the samples of the whole mix so far.
    uint64_t hash{14695981039346656037U};
    // The same for the sum of the game's own parts, and how many samples of the
    // port's part were not 0.
    uint64_t own{14695981039346656037U};
    size_t added{};

  private:
    // The volume and the pause of each player as the library last took them.
    struct Taken {
        int volume;
        bool paused;
    };
    struct Voice {
        ADX_TALK *player;
        size_t stretch;
        ExpectedStream expected;
        int times;
        Taken now;
        size_t last_wrong{SIZE_MAX};
    };
    struct Asked {
        std::string name;
        unsigned turn, waited;
    };
    void hear(const ngb::BlankSound &blank);
    void differ(const std::vector<Voice *> &sounding, size_t mix_frame,
                std::span<const int16_t, 2> mix,
                std::span<const int64_t, 2> right);
    void meet(ADX_TALK *player, const std::string &name, int times,
              const std::function<AdxTrack()> &track);
    ngb::Listener before; // who hears the blanks again after this
    Tracks tracks;
    std::vector<Voice> voices;
    std::map<const ADX_TALK *, Taken> taken;
    std::map<const ADX_TALK *, Asked> asked;
    std::vector<Heard> stretches;
};

// The tracks of the mounted disc, by the game's own tables.
AdxTrack disc_track(bool music, int number);

// Print what the game can read now of what plays, if NGB_TEST_STREAMS is set. A
// blank in which nothing does has a line of its own.
// Of a player that is its status, its loops and the samples that it has played,
// and of a channel the status and the place of its buffer.
void trace_streams();

// Watch a whole run if NGB_TEST_SOUND is set. At its end, print what sounded
// and check that nothing else did.
std::unique_ptr<SoundWatch> watch_run();
void check_run(SoundWatch &watch);
