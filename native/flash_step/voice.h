#pragma once
#include "way.h"
#include "sound/ring.h"
#include <cstdint>
#include <span>
#include <vector>

// Plays the sounds of Flash Step into the port's part of the mix. It knows no
// game. It counts in steps of play and blanks, so a pause holds it, and it
// moves the same whether or not anybody listens.
namespace ngb::flash
{
// Where the player hears from: the camera, and which way is right there.
struct Ear {
    Place eye, right; // of length one
};

class Voice
{
  public:
    // A step of play has come. It lets the sounds go on for so many blanks, and
    // they are heard from here until the next one.
    void step(const Ear &from, int for_blanks);
    // Begin after so many blanks more, at one place. On the way to the end of
    // `leaning` steps the sound leans toward another place. A level of 1 is the
    // sound as it was made. The samples stay the caller's.
    void play(std::span<const int16_t> samples, double level, int blanks,
              const Place &at, const Place &toward, int leaning);
    // Fall silent, all at once and without a click.
    void stop();
    // Add one blank to the mix and go on by it.
    void pass(sound::Mix &mix);
    size_t playing() const
    {
        return sounds.size();
    }

  private:
    // What each side gets of a sample, in 2^32nds.
    struct Sides {
        int64_t left, right;
    };
    struct Sound {
        std::span<const int16_t> samples;
        double level;
        int wait; // blanks
        Place at, toward;
        double lean_frames;
        size_t next{};
        Sides now{}, then{}; // before this blank and at its end
        int fallen{}; // up to fade_frames, where it is silent
        bool stopped{};
    };
    Sides sides(const Sound &sound) const;
    Ear ear{};
    int blanks_left{};
    std::vector<Sound> sounds;
};
} // namespace ngb::flash
