#include "voice.h"
#include "numbers.h"
#include <algorithm>
#include <cmath>

namespace ngb::flash
{
namespace
{
// How far a place is to the right, from -1 to 1, as the game's own sounds have
// it. Close by, it is less.
double side_of(const Place &at, const Ear &ear)
{
    const double x = at.x - ear.eye.x, y = at.y - ear.eye.y,
                 z = at.z - ear.eye.z;
    const double across = x * ear.right.x + y * ear.right.y + z * ear.right.z;
    const double side = across / (std::max)(1.0, std::hypot(x, y, z));
    return std::clamp(side, -double(most_side), double(most_side));
}

int64_t part_of(double amplitude)
{
    return std::llround(std::ldexp(amplitude, 32));
}
} // namespace

Voice::Sides Voice::sides(const Sound &sound) const
{
    const double age = double(sound.next) / sound.lean_frames;
    const double t =
        std::clamp((age - lean_from) / (lean_to - lean_from), 0.0, 1.0);
    const double from = side_of(sound.at, ear);
    const double side = from + lean_most * t * t * (3 - 2 * t) *
                                   (side_of(sound.toward, ear) - from);
    // The two share the power, as with the sounds of the banks.
    return {part_of(sound.level * std::sqrt((1 - side) / 2)),
            part_of(sound.level * std::sqrt((1 + side) / 2))};
}

void Voice::step(const Ear &from, int for_blanks)
{
    ear = from;
    blanks_left = for_blanks + spare_blanks;
    for (auto &sound : sounds) {
        sound.then = sides(sound);
    }
}

void Voice::play(std::span<const int16_t> samples, double level, int blanks,
                 const Place &at, const Place &toward, int leaning)
{
    constexpr double blank_frames = 800.8;
    Sound sound{samples, level, blanks, at, toward, leaning * blank_frames};
    sound.now = sound.then = sides(sound);
    sounds.push_back(sound);
}

void Voice::stop()
{
    std::erase_if(sounds, [](const Sound &sound) { return sound.wait > 0; });
    for (auto &sound : sounds) {
        sound.stopped = true;
    }
}

void Voice::pass(sound::Mix &mix)
{
    const bool goes = blanks_left > 0;
    blanks_left -= goes;
    const auto frames = int64_t(mix.frames());
    for (auto &sound : sounds) {
        if (sound.wait) {
            sound.wait -= goes;
            continue;
        }
        const int way = goes && !sound.stopped ? -1 : 1;
        // Without a jump from one blank's sides to the next one's.
        const auto [left, right] = sound.now;
        const int64_t more_left = sound.then.left - left,
                      more_right = sound.then.right - right;
        for (int64_t i = 0; i < frames && sound.next < sound.samples.size();
             ++i) {
            sound.fallen = std::clamp(sound.fallen + way, 0, fade_frames);
            if (sound.fallen == fade_frames) {
                break;
            }
            const int64_t sample =
                sound.samples[sound.next++] * (fade_frames - sound.fallen);
            mix.add(
                size_t(i),
                sample * (left + more_left * (i + 1) / frames) / fade_frames,
                sample * (right + more_right * (i + 1) / frames) / fade_frames);
        }
        sound.now = sound.then;
    }
    std::erase_if(sounds, [](const Sound &sound) {
        return sound.next == sound.samples.size() ||
               (sound.stopped && sound.fallen == fade_frames);
    });
}
} // namespace ngb::flash
