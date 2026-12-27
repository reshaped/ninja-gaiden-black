// How the sounds of Flash Step play: when they begin, from which side, and that
// no pause, end or turn of the camera clicks. The steps, the places and most of
// the sounds are made up. Nobody listens here.
#include "flash_step/cues.h"
#include "flash_step/numbers.h"
#include "flash_step/voice.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

using ngb::flash::Ear;
using ngb::flash::Place;
using ngb::flash::Voice;

namespace
{
constexpr Place ahead{0, 0, 10}, right{10, 0, 0}, left{-10, 0, 0};
constexpr Ear forward{{0, 0, 0}, {1, 0, 0}}, backward{{0, 0, 0}, {-1, 0, 0}};
constexpr int away = ngb::flash::shown_at;
// As loud on every frame, so that any jump is the voice's.
constexpr int loud = 10000;
const std::vector<int16_t> level_sound(60000, loud);

struct Frame {
    double left, right;
};

// Pictures of one step or two, each with as many blanks after it.
struct Game {
    explicit Game(int steps_each = 1) : steps_each(steps_each)
    {
    }
    // A picture. In a pause it has no steps. Call f in one of them.
    template <class F> void picture(F f, int in_step = 0, bool paused = false)
    {
        for (int i = 0; i < steps_each && !paused; ++i) {
            voice.step(ear, steps_each);
            if (i == in_step) {
                f(i);
            }
        }
        for (int i = 0; i < steps_each; ++i) {
            ngb::sound::Mix mix;
            mix.clear(ngb::sound::blank_frames(blanks++));
            voice.pass(mix);
            for (size_t n = 0; n < mix.frames(); ++n) {
                heard.push_back(
                    {std::ldexp(double(mix.sides()[2 * n]), -32),
                     std::ldexp(double(mix.sides()[2 * n + 1]), -32)});
            }
        }
    }
    void pictures(int count, bool paused = false)
    {
        for (int i = 0; i < count; ++i) {
            picture([](int) {}, 0, paused);
        }
    }
    void play(const std::vector<int16_t> &sound, const Place &at = ahead)
    {
        play(sound, at, at);
    }
    void play(const std::vector<int16_t> &sound, const Place &at,
              const Place &toward, double level = 1)
    {
        picture([&](int step) {
            voice.play(sound, level, step, at, toward, away);
        });
    }
    int steps_each;
    Ear ear = forward;
    Voice voice;
    uint64_t blanks = 0;
    std::vector<Frame> heard;
};

bool silent(const Frame &frame)
{
    return !frame.left && !frame.right;
}

bool near(double a, double b, double by = .01)
{
    return std::fabs(a - b) <= by;
}

// The largest step between two frames, from the first that is heard on.
double jump(const std::vector<Frame> &heard, size_t from = 0)
{
    double most = 0;
    for (size_t i = (std::max)(from, size_t(1)); i < heard.size(); ++i) {
        most = (std::max)({most, std::fabs(heard[i].left - heard[i - 1].left),
                           std::fabs(heard[i].right - heard[i - 1].right)});
    }
    return most;
}
// Falling over fade_frames is all that may move this sound so fast.
constexpr double gentle = double(loud) / ngb::flash::fade_frames;

// It is the sound itself, at the level asked for and shared by the two sides.
void check_samples()
{
    std::vector<int16_t> sound;
    for (int i = 0; i < 3000; ++i) {
        sound.push_back(int16_t(i * 37 % 20011 - 10000));
    }
    Game game;
    game.play(sound, ahead, ahead, .25);
    assert(game.voice.playing() == 1);
    game.pictures(5);
    assert(game.voice.playing() == 0);
    for (size_t i = 0; i < game.heard.size(); ++i) {
        const double sample = i < sound.size() ? sound[i] / 4.0 : 0;
        assert(near(game.heard[i].left, sample * std::sqrt(.5)) &&
               near(game.heard[i].right, sample * std::sqrt(.5)));
    }
}

// The second sound comes as many blanks after the first as steps, whichever
// step of a picture asks.
void check_rhythm()
{
    const std::vector<int16_t> first(200, 1000), second(200, 2000);
    for (const auto &[each, in_step] : {std::pair{1, 0}, {2, 0}, {2, 1}}) {
        Game game(each);
        for (const auto *sound : {&first, &second}) {
            game.picture(
                [&](int step) {
                    game.voice.play(*sound, 1, step, ahead, ahead, away);
                },
                in_step);
            game.pictures(away / each - 1);
        }
        std::vector<size_t> begins;
        for (size_t i = 0; i < game.heard.size(); ++i) {
            if (!silent(game.heard[i]) && (!i || silent(game.heard[i - 1]))) {
                begins.push_back(i);
            }
        }
        assert(begins.size() == 2 && begins[0] == (in_step ? 800U : 0U));
        // A blank is 800.8 frames, and a sound begins on a whole one.
        const double due = away * 800.8;
        assert(std::fabs(double(begins[1] - begins[0]) - due) < 1);
    }
}

// How far to the right a frame is, by the power of its sides.
double side(const Frame &frame)
{
    const double l = frame.left * frame.left, r = frame.right * frame.right;
    return (r - l) / (r + l);
}

void check_sides()
{
    const double most = ngb::flash::most_side;
    Game game;
    game.play(level_sound, right);
    assert(near(side(game.heard.back()), most, 1e-6));
    // The camera turns right round. The sound glides across with the blanks and
    // keeps its power.
    game.ear = backward;
    game.pictures(1);
    assert(near(side(game.heard[801]), most, .01) &&
           near(side(game.heard.back()), -most, 1e-6));
    game.pictures(1);
    for (const auto &frame : game.heard) {
        const double power = std::hypot(frame.left, frame.right);
        assert(power < loud + 1 && power > loud * .75);
    }
    assert(jump(game.heard) < loud / 800.0);
    // Half way to the side, and as near as the camera itself.
    Game half;
    half.play(level_sound, {5, 0, 8.660254F});
    assert(near(side(half.heard.back()), .5, 1e-6));
    Game close;
    close.play(level_sound, {.1F, 0, 0});
    assert(near(side(close.heard.back()), .1, 1e-6));
}

// The first sound leans toward where he comes back, but not before its crack is
// over.
void check_lean()
{
    Game game;
    game.play(level_sound, ahead, right);
    game.pictures(2);
    assert(near(side(game.heard.back()), 0, 1e-6));
    game.pictures(away / 3);
    const double middle = side(game.heard.back());
    game.pictures(away - away / 3);
    const double end = side(game.heard.back());
    const double all = double(ngb::flash::lean_most) * ngb::flash::most_side;
    assert(middle > .05 && middle < all - .05 && near(end, all, 1e-6));
}

// A pause is silence without a click, and the sound goes on where it was. One
// blank without a step is no pause.
void check_pause()
{
    std::vector<int16_t> rising;
    for (int i = 0; i < 20000; ++i) {
        rising.push_back(int16_t(4000 + i));
    }
    for (const auto &sound : {level_sound, rising}) {
        Game game;
        game.play(sound);
        game.pictures(3);
        // The rate may change here, so the first blank does not count.
        game.pictures(1, true);
        const auto before = game.heard.size();
        game.pictures(50, true);
        assert(!silent(game.heard[before + ngb::flash::fade_frames - 2]));
        for (size_t i = before + ngb::flash::fade_frames; i < game.heard.size();
             ++i) {
            assert(silent(game.heard[i]));
        }
        assert(game.voice.playing() == 1);
        const auto after = game.heard.size();
        game.pictures(2);
        assert(!silent(game.heard[after]));
        assert(jump(game.heard) < 2 * gentle);
        // Not a sample is left out or played twice.
        const double last = game.heard.back().left / std::sqrt(.5);
        const auto played =
            game.heard.size() - (after - before) + ngb::flash::fade_frames - 1;
        assert(near(last, sound[played - 1], .1));
    }
}

void check_spare_blank()
{
    Game game;
    game.play(level_sound);
    for (int i = 0; i < 4; ++i) {
        game.pictures(1, true);
        game.pictures(1);
    }
    assert(jump(game.heard) < 1);
}

void check_stop()
{
    for (const bool paused : {false, true}) {
        Game game;
        game.play(level_sound, left);
        game.pictures(3);
        game.voice.stop();
        const auto before = game.heard.size();
        game.pictures(2, paused);
        assert(game.voice.playing() == 0);
        assert(silent(game.heard[before + ngb::flash::fade_frames]) &&
               !silent(game.heard[before + ngb::flash::fade_frames - 2]));
        assert(jump(game.heard) < 2 * gentle);
    }
    // One that has not begun never does.
    Game game;
    game.voice.step(forward, 1);
    game.voice.play(level_sound, 1, 1, ahead, ahead, away);
    game.voice.stop();
    game.pictures(5);
    assert(std::all_of(game.heard.begin(), game.heard.end(), silent));
}

// six steps at full speed, then one after a rest
void check_chain()
{
    using namespace ngb::flash;
    const auto cue = make_cue(away);
    const double full = cue_gain(cue_recovery);
    const double quick = cue_gain(leaves_again_at);
    assert(near(20 * std::log10(quick / full), -repeat_cut));
    assert(near(20 * std::log10(full), cue_decibels));
    for (int i = leaves_again_at; i < cue_recovery; ++i) {
        assert(cue_gain(i) < cue_gain(i + 1));
    }
    Game game;
    size_t most = 0;
    std::vector<size_t> ends;
    constexpr int steps = 6;
    std::vector<double> peaks;
    for (int i = 0; i <= steps; ++i) {
        if (i == steps) {
            game.pictures(cue_recovery - leaves_again_at);
        }
        const size_t start = game.heard.size();
        for (int age = 0; age < ngb::flash::leaves_again_at; ++age) {
            if (age == 0) {
                ends.push_back(game.heard.size() + cue.size());
                game.play(cue, right, right, i && i < steps ? quick : full);
            } else {
                game.pictures(1);
            }
            // Each plays to its end, whatever begins in the meantime.
            const auto due = std::ranges::count_if(
                ends, [&](size_t end) { return end > game.heard.size(); });
            assert(game.voice.playing() == size_t(due));
            most = (std::max)(most, game.voice.playing());
        }
        double peak = 0;
        for (size_t j = start; j < game.heard.size(); ++j) {
            peak = (std::max)(peak, std::fabs(game.heard[j].right));
        }
        peaks.push_back(peak);
    }
    assert(peaks.front() > 0 && near(peaks.back(), peaks.front()));
    for (int i = 1; i < steps; ++i) {
        assert(near(peaks[i] / peaks.front(), quick / full));
    }
    const auto peak = peaks.front();
    game.pictures(70);
    std::printf("Peaks %.0f first, %.0f repeated, %.0f after a rest "
                "(%zu overlapping)\n",
                peak, peaks[1], peaks.back(), most);
    assert(peak < 26000 && !game.voice.playing());
}
} // namespace

int main()
{
    check_samples();
    check_rhythm();
    check_sides();
    check_lean();
    check_pause();
    check_spare_blank();
    check_stop();
    check_chain();
}
