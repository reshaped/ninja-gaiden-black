// Flash Step in the first fight on video, for a person to look at. Only the
// controller starts it, and it checks no more than that steps leave.
#include "disc_flash_step.h"
#include "disc_input.h"
#include "disc_picture.h"
#include "video_recorder.h"
#include "app/picture.h"
#include "character/move.h"
#include "flash_step/flash_step.h"
#include "flash_step/numbers.h"
#include "mac/pads.h"
#include "system/task.h"
#include "unit/unit.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace
{
using namespace flash_test;
using ngb::flash::counts;
using ngb::flash::departure;
using ngb::flash::Phase;
using ngb::flash::shown_at;

struct Scene {
    const char *what;
    Tilt aim{};
    bool jumps = false;
    bool attacks = false; // on the step that shows him
    int more = 0; // steps after the first, each as soon as it may leave
};

class Film
{
  public:
    Film() : video(picture_path, NGB_SHADER_DIRECTORY)
    {
    }
    // One turn of the game, and its picture.
    void turn(const XINPUT_GAMEPAD &sample)
    {
        device_step(sample);
        video.append(latest_picture(), tasks_steps_made);
        time += tasks_steps_made;
    }
    // On his guard until he stands. Then let go, or he would roll.
    void rest()
    {
        for (int i = 0; i < 60 || units[0].move_class != MOVE_CLASS_GROUND;
             ++i) {
            assert(i < 300 && health());
            turn(sample_of({}, i < 45 ? guard : -1));
        }
    }
    // Again if a blow kept him from it.
    void play(const Scene &scene)
    {
        for (int tries = 1; !take(scene) && tries < 6; ++tries) {
        }
    }
    // Put him where a jump is needed, and aim there. Return whether he can
    // stand there. Synthetic. His opponents are gone, or he would go to one of
    // them.
    bool leap(const char *what, const Leap &way)
    {
        for (int i = 1; i < UNITS; ++i) {
            if (units[i].family == UNIT_CHARACTER) {
                units[i].shown = 0;
            }
        }
        if (!stand_at(way.from, way.facing)) {
            return false;
        }
        std::printf("%6.2f s  %s, %.2f m across and %.2f up\n", time / 60.0,
                    what,
                    std::hypot(way.to.x - way.from.x, way.to.z - way.from.z),
                    way.to.y - way.from.y);
        for (int i = 0; i < 45; ++i) {
            turn({});
        }
        const auto before = counts().left;
        auto aim = toward(way.to.x, way.to.z);
        aim.wButtons = ngb::mac::flash_step_button;
        for (int i = 0; i < 75; ++i) {
            turn(i ? XINPUT_GAMEPAD{} : aim);
        }
        const float rise = units[0].positions[0].y - way.from.y;
        std::printf(
            "          He left %u times and came to a floor %.2f m up\n",
            counts().left - before, rise);
        return true;
    }
    void finish()
    {
        video.finish();
        std::printf("%6.2f s in %s\n", time / 60.0, picture_path);
    }

  private:
    // Return whether each press took him away.
    bool take(const Scene &scene)
    {
        rest();
        std::printf("%6.2f s  %s\n", time / 60.0, scene.what);
        for (int i = 1; scene.jumps && i < 14; ++i) {
            turn(press(i <= 3 ? jump : -1));
        }
        const auto before = counts().left;
        for (int i = 0; i <= scene.more; ++i) {
            const auto left = counts().left;
            turn(sample_of(scene.aim, step_button));
            // After a blow the press waits.
            for (int wait = 0;
                 counts().left == left && wait < ngb::flash::waits_on_ground;
                 ++wait) {
                turn({});
            }
            // The next one leaves as soon as it may.
            while (departure().phase != Phase::idle &&
                   (i == scene.more ||
                    departure().age + 1 < ngb::flash::leaves_again_at)) {
                const bool now =
                    scene.attacks && departure().age == shown_at - 1;
                turn(press(now ? attack : -1));
            }
        }
        const int gone = int(counts().left - before);
        std::printf("          %d of %d presses took him away\n", gone,
                    scene.more + 1);
        return gone == scene.more + 1;
    }

    VideoRecorder video;
    int time = 0;
};
} // namespace

void record_flash_step()
{
    if (!picture_path) {
        std::puts("Name a file for the video");
        std::exit(2);
    }
    if (!picture_device()) {
        std::exit(77);
    }
    stream_pictures = true;
    device_step({});
    Film film;
    for (const Scene &scene : {
             Scene{"One press"},
             Scene{"With an attack as he comes back", {}, false, true},
             Scene{"To the right", around(4)},
             Scene{"To the left", around(12)},
             Scene{"Away from the camera", around(0)},
             Scene{"Toward the camera", around(8)},
             Scene{"Three in a row", {}, false, false, 2},
             Scene{"Out of a jump", {}, true},
             Scene{"Out of a jump, with an attack", {}, true, true},
         }) {
        film.play(scene);
    }
    // Synthetic. Nobody goes there in this fight.
    stream_pictures = false;
    auto leaps = find_leaps();
    stream_pictures = true;
    std::printf("%zu steps to other floors\n", leaps.size());
    const auto rise = [](const Leap &leap) { return leap.to.y - leap.from.y; };
    std::sort(leaps.begin(), leaps.end(),
              [&](const Leap &a, const Leap &b) { return rise(a) > rise(b); });
    const auto show = [&](const char *what, float low, float high) {
        const bool shown =
            std::any_of(leaps.begin(), leaps.end(), [&](const Leap &leap) {
                return rise(leap) > low && rise(leap) < high &&
                       film.leap(what, leap);
            });
        if (!shown) {
            std::printf("          %s: there is none here\n", what);
        }
    };
    using namespace ngb::flash;
    show("Up to a ledge", floor_step, ledge_catch + floor_step);
    show("Across a gap or a rail", -floor_step, floor_step);
    show("Down to a floor", -drop_most - floor_step, -floor_step);
    film.finish();
    assert(counts().left);
}
