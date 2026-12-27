// Go through the link several times, and come back to life after a defeat
// beyond it.
//
// Two frames hold a map file each. One belongs to the map in play. The other
// keeps the map before it, and the game takes that file as it is when the
// player turns back. It reads the files again after both frames were given up,
// which happens when play starts over.
#include "disc_link.h"
#include "archive_device.h"
#include "model_bindings.h"
#include "observed.h"
#include "character/state.h"
#include "event/event.h"
#include "file/block.h"
#include "file/directory.h"
#include "file/load.h"
#include "game/chapter.h"
#include "game/mode.h"
#include "game/play.h"
#include "map/end.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/link.h"
#include "map/map.h"
#include "map/play.h"
#include "map/stream.h"
#include "map/suspend.h"
#include "menu/end_prompt.h"
#include "save/saved_game.h"
#include "stage/stage.h"
#include "ui/chapter_screen.h"
#include "unit/kinds.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>

namespace
{
using namespace link_test;

unsigned map_reads;

ngb::DriveAnswer count_maps(int file, const char *)
{
    map_reads += file_kind(short(file)) == FILE_MAP;
    return ngb::DriveAnswer::data;
}

// What the loaded files take up once nothing is on its way any more.
struct Held {
    unsigned blocks = 0, models = 0, records = 0, stages = 0;
    size_t bytes = 0;
    bool operator==(const Held &) const = default;
};

Held held(const char *where)
{
    step_until("quiet drive", [] { return !load_queue_busy_inline(); });
    Held all;
    unsigned models = 0;
    for (const auto &block : file_blocks) {
        all.blocks += block.used != 0;
        all.bytes += block.used ? size_t(block.end - block.start) : 0;
        models += block.used && block.file != FILE_KEY_NONE &&
                  file_kind(block.file) == FILE_MODEL;
    }
    for (const auto &record : load_records) {
        all.records += record.state != LOAD_RECORD_FREE;
    }
    for (const auto &stage : stages) {
        all.stages += stage.used != 0;
    }
    static ngb::BoundModel bound[2 * FILE_BLOCKS];
    const auto count = ngb::bound_models(bound, std::size(bound));
    assert(count <= std::size(bound));
    all.models = unsigned(std::count_if(
        bound, bound + count, [](const auto &row) { return !row.released; }));
    std::printf("%s: %u blocks of %zu bytes, %u models, %u load records, %u "
                "stages, frames %u %u, map files read %u\n",
                where, all.blocks, all.bytes, all.models, all.records,
                all.stages, map_frame_maps[0], map_frame_maps[1], map_reads);
    assert(all.models == models);
    return all;
}

using States = std::array<unsigned char, EVENTS>;

States event_states()
{
    States states;
    for (unsigned i = 0; i < EVENTS; ++i) {
        states[i] = events[i].state;
    }
    return states;
}

void check_events(const States &expected, const char *where)
{
    for (unsigned i = 0; i < EVENTS; ++i) {
        if (events[i].state != expected[i]) {
            std::fprintf(stderr, "%s: event %u went from %u to %u\n", where, i,
                         expected[i], events[i].state);
            std::abort();
        }
    }
}

// Cross the gap in the first room of map 1, to where three foes come up, and
// let them win.
void lose()
{
    jump(-9.2F, 21.5F, true);
    walk(-9.2F, 12);
    walk(-2, 8);
    // A beam half a metre wide leads out over the gap. From a stand at its
    // start the player always stops at the same place on it.
    walk(-1.2F, 7.1F);
    settle();
    walk(2.2F, 7);
    settle();
    // A jump from a run goes further than one from a stand.
    for (int i = 0; i < 70; ++i) {
        auto sample = toward(8.5F, 6.5F);
        sample.bAnalogButtons[a] = i >= 2 && i < 8 ? 255 : 0;
        device_step(sample);
    }
    settle();
    assert(player.position[1] > -26);
    walk(10.4F, 4.2F);
    // They do not follow into the gap. Stay away from it.
    constexpr float x = 10, z = -4;
    const auto frame = map_frame_current;
    unsigned turns = 0;
    for (; map_state != MAP_STATE_OVER; ++turns) {
        if (turns >= 12000) {
            print_state("Nobody beat the player");
            std::abort();
        }
        assert(map_state == MAP_STATE_RUNNING && map_current == down.to &&
               map_frame_current == frame);
        const bool away =
            std::hypot(x - player.position[0], z - player.position[2]) > .5F;
        device_step(away ? toward(x, z) : XINPUT_GAMEPAD{});
    }
    assert(!character_infos[player.record].health_total);
    std::printf("Beaten in stage %u of map %u after %u turns\n", player.stage,
                map_current, turns);
}

// Say yes to the prompt, and wait until the player has control again.
void answer_prompt(unsigned char expected)
{
    step_until("question",
               [] { return end_question.state == QUESTION_ASKING; });
    device_step(button(a));
    step_until("answer", [] { return play_end != 0; });
    assert(play_end == expected);
    step_until("end of play", [] { return map_current == MAP_NONE; });
    assert(map_frame_maps[0] == MAP_NONE && map_frame_maps[1] == MAP_NONE);
    step_until(
        "control",
        [] {
            return game_mode == MODE_PLAY && map_state == MAP_STATE_RUNNING &&
                   player_control;
        },
        [](unsigned turn) {
            return chapter_screen_prompt_step ? accept(turn) : XINPUT_GAMEPAD{};
        });
    assert(map_frame_maps[map_frame_current] == map_current &&
           map_frame_maps[map_frame_current ^ 1] == MAP_NONE);
}
} // namespace

// Four round trips. The player leaves the well of map 1 on every other one, so
// that the files of map 0's stages go and come back.
void check_link_repeat()
{
    ngb::test_drive(count_maps);
    load_game();
    reach_well();
    held("Before the first trip");
    assert(map_reads == 1);
    const Passage ways[] = {down, up};
    States left[2];
    std::array<Held, 2> found[2];
    for (unsigned trip = 0; trip < 4; ++trip) {
        for (unsigned i = 0; i < 2; ++i) {
            const auto &way = ways[i];
            const auto frame = map_frame_current;
            left[way.from] = event_states();
            const auto idle = ride(way);
            assert(map_frame_current == (frame ^ 1) &&
                   map_frame_maps[frame] == way.from &&
                   map_frame_maps[frame ^ 1] == way.to);
            check_control(way, idle);
            if (trip || i) {
                // The map is as the player left it. The events that led out of
                // it are spent, and so is the one that lets the player use the
                // door of map 0 again.
                auto &states = left[way.to];
                const auto &out = ways[i ^ 1];
                states[out.ask] = states[out.follow] = EVENT_SPENT;
                if (i) {
                    states[399] = EVENT_SPENT;
                }
                check_events(states, "After the way back");
            }
            if (way.to == down.to && trip % 2 == 0) {
                visit();
            } else {
                settle();
            }
            const auto now = held(i ? "In map 0" : "In map 1");
            if (trip < 2) {
                found[trip][i] = now;
            } else {
                assert(now == found[trip - 2][i]);
            }
            if (i) {
                walk(24.33F, -24.39F);
                settle();
            }
            // Each map was read once, and nothing has touched the one behind.
            assert(map_reads == 2 && frame_behind() == left_behind);
        }
    }
    ngb::test_drive({});
}

// Load the save, which may be on either side of the link, be beaten in map 1
// and continue. The game has to go back to the map of the save.
void check_link_defeat()
{
    ngb::test_drive(count_maps);
    load_save();
    step_until("control",
               [] { return map_state == MAP_STATE_RUNNING && player_control; });
    const auto map = map_current;
    const auto stage = player.stage;
    const auto at = player.positions[0];
    const auto facts = kept();
    const auto states = event_states();
    const auto files = held("After the load");
    const auto continues = saved_game.game_counts.continues;
    std::printf("The save is in stage %u of map %u\n", stage, map);
    if (map == down.from) {
        reach_well();
        check_control(down, ride(down));
        assert(map_reads == 2);
    }
    lose();
    const auto reads = map_reads;
    answer_prompt(PLAY_END_CONTINUE);

    std::printf("Continued in stage %u of map %u at %.2f %.2f %.2f\n",
                player.stage, map_current, player.position[0],
                player.position[1], player.position[2]);
    assert(map_current == map && player.stage == stage);
    assert(std::hypot(player.position[0] - at.x, player.position[2] - at.z) <
           .1F);
    assert(kept() == facts &&
           saved_game.game_counts.continues == continues + 1);
    check_events(states, "After the defeat");
    assert(held("After the defeat") == files && map_reads == reads + 1);
    // Both frames were given up. The other map has to be read again.
    if (map == down.from) {
        reach_well();
        check_control(down, ride(down));
    } else {
        check_control(up, ride(up));
    }
    assert(map_reads == reads + 2);
    ngb::test_drive({});
}

// A game saved beyond the link.
void make_link_save()
{
    load_game();
    reach_well();
    check_control(down, ride(down));
    settle();
    save_here();
}

// Without a save there is nothing to continue. The game offers to try again,
// and its story then starts over in map 0.
void check_link_retry()
{
    const auto fresh = kept();
    end_chapter();
    const auto facts = kept();
    assert(facts != fresh);
    std::printf("SYNTHETIC: event %u follows the link at once\n", down.follow);
    assert(events[down.follow].state == EVENT_IDLE);
    events[down.follow].state = EVENT_TESTING;
    // Nothing was preloaded. Map 1 runs with the player still in map 0's place,
    // in control, until its stage is there.
    step_until("next map", [] {
        return map_current == down.to && map_state == MAP_STATE_RUNNING &&
               player.stage == down.stage && player_control;
    });
    assert(kept() == facts && saved_game.save_slot == SAVED_GAME_NO_SLOT);
    lose();
    answer_prompt(PLAY_END_RETRY);
    print_kept("After the retry", kept());
    std::printf("Tried again in stage %u of map %u\n", player.stage,
                map_current);
    assert(map_current == down.from && player.stage == 27 && play_retried);
    assert(kept() == fresh && !saved_games());
    assert(events[down.follow].state == EVENT_IDLE);
}
