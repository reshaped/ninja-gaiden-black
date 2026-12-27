#include "sounds.h"
#include "cues.h"
#include "numbers.h"
#include "sound_output.h"
#include "voice.h"
#include "camera/view.h"
#include "game/play.h"
#include "map/map.h"
#include "sound/play.h"
#include "system/task.h"
#include "unit/unit.h"
#include <vector>

namespace ngb::flash
{
namespace
{
thread_local std::vector<int16_t> cue;
thread_local Voice voice;

Place place_of(const Vector &at)
{
    return {at.x, at.y, at.z};
}

// A movie or a load holds play too. What was heard before it is over then, but
// a menu gives it back.
bool play_is_cut()
{
    return !menus_out && (tasks[play_tasks[0].task].flags & TASK_HELD);
}
} // namespace

void sounds_ready()
{
    if (cue.empty()) {
        cue = make_cue(shown_at);
    }
    add_sound([](sound::Mix &mix) {
        if (play_is_cut()) {
            voice.stop();
        }
        voice.pass(mix);
    });
}

void sounds_step()
{
    const auto &view = camera_matrices.view;
    voice.step({place_of(camera.position), {view.m[0], view.m[4], view.m[8]}},
               tasks_steps);
}

void sounds_leave(const Place &toward, int interval)
{
    const double level = effects_level / 100.0 * cue_gain(interval);
    voice.play(cue, level, tasks_steps_made, place_of(units[0].positions[0]),
               toward, shown_at);
}

void sounds_stop()
{
    voice.stop();
}
} // namespace ngb::flash
