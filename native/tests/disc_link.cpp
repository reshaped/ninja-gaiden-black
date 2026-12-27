// Follow the first link between two maps, from map 0 to map 1, and come back.
//
// The start is synthetic. make_link_start turns a New Game into what the end of
// chapter 1 leaves, and saves it on the game's own screen. check_link loads
// that save in another process. From there on only the controller drives the
// game. check_link.py runs both.
#include "disc_link.h"
#include "disc_picture.h"
#include "disc_read.h"
#include "disc_starts.h"
#include "observed.h"
#include "profile_storage.h"
#include "character/info.h"
#include "character/move.h"
#include "character/state.h"
#include "character/vitals.h"
#include "event/action_codes.h"
#include "event/actions.h"
#include "event/event.h"
#include "file/block.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/chapter.h"
#include "game/level.h"
#include "game/mode.h"
#include "game/mode_files.h"
#include "game/pads.h"
#include "game/play.h"
#include "game/world.h"
#include "hud/item_get.h"
#include "input/pad.h"
#include "item/inventory.h"
#include "item/table.h"
#include "lighting/fog.h"
#include "lighting/lighting.h"
#include "map/data.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/link.h"
#include "map/map.h"
#include "map/placement.h"
#include "map/play.h"
#include "map/stream.h"
#include "map/suspend.h"
#include "menu/banner.h"
#include "menu/install_screen.h"
#include "menu/request.h"
#include "menu/saves_screen.h"
#include "d3d8/vertex_shader.h"
#include "save/player_state.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "scene/scene.h"
#include "stage/stage.h"
#include "system/main.h"
#include "system/task.h"
#include "ui/chapter_screen.h"
#include "ui/results.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <iterator>
#include <string_view>
#include <vector>

extern int install_ready_step;

namespace link_test
{
// The events that end chapter 1. The first readies those that light the way
// back. The second shows the results and the next chapter's name. The third
// opens the way back. The last lights the stage of the door as the player comes
// in from there, with the fog and the lights that event 398 also sets.
constexpr unsigned fight_ends = 254, chapter_ends = 344, way_opens = 345,
                   way_lit = 54;
constexpr int door_fog = 3, door_lights = 16;
// No event of either map asks for the count of this level.
constexpr unsigned marked_level = 20;
// The item beside the well, and the unit that lies there until it is taken. The
// hatch over the well opens then.
constexpr unsigned short well_item = ITEM_ONIBI, well_item_unit = 213;
constexpr unsigned short hatch_open = 3; // a move of the bucket
// The bucket hangs in the well between the two maps. Each map has one.
constexpr unsigned short bucket_kind = 146;
constexpr unsigned char bucket_number = 1;

XINPUT_GAMEPAD button(unsigned index)
{
    XINPUT_GAMEPAD sample{};
    sample.bAnalogButtons[index] = 255;
    return sample;
}

void print_state(const char *what)
{
    std::fprintf(stderr,
                 "%s: mode %d, map %u state %d, stage %u room %u, at %.2f %.2f "
                 "%.2f, move %u, control %u, menu %d, message %x, install %u, "
                 "chapter screen %u, results %d, preload step %u\n",
                 what, game_mode, map_current, map_state, player.stage,
                 player.room, player.position[0], player.position[1],
                 player.position[2], player.move, player_control,
                 menu_task_request, saves_message.id, install_screen_state,
                 chapter_screen_state, results_state, map_preload_step);
}

void Wait::check() const
{
    const unsigned turns = system_state.frame_count - first;
    if (turns > 20000 && Clock::now() - began > std::chrono::seconds(300)) {
        std::fprintf(stderr, "No %s after %u turns\n", what, turns);
        print_state("Gave up");
        std::abort();
    }
}

void press(unsigned index)
{
    device_step(button(index));
    device_step({});
}

XINPUT_GAMEPAD accept(unsigned turn)
{
    return turn % 40 == 39 ? button(a) : XINPUT_GAMEPAD{};
}

// Wait for a screen's banner to slide in. The screen takes no press before.
void wait_screen(int request, int banner)
{
    step_until("menu screen", [&] {
        return task_state(TASK_MENUS) && menu_task_request == request &&
               menu_banner.images.middle == banner &&
               menu_banner.progress.state.mode == PROGRESS_REST &&
               menu_banner.progress.state.value == 1;
    });
    device_step({});
}

// Wait for a question to show in full. The screen takes no answer before.
void read_message(int text)
{
    step_until("message", [&] {
        return saves_message.id == text && !saves_message.steps;
    });
    device_step({});
}

int64_t saved_games()
{
    return stored("SELECT count(*) FROM games");
}

// Run the groups of an event that only write event states, placements, map
// marks, fog and light. A save keeps those. The rest belongs to the room of the
// event. It moves the player, the camera and the foe, starts the music, opens
// rooms to the view and loads the room's files.
void run_kept_writes(unsigned index)
{
    constexpr unsigned writes[] = {EVENT_ACTION_TIME,
                                   EVENT_ACTION_EVENT_STATE_SET,
                                   EVENT_ACTION_PLACEMENT_WORDS_REPLACE,
                                   EVENT_ACTION_HOLD_BY_KEYS,
                                   EVENT_ACTION_MAP_MARK_SET,
                                   EVENT_ACTION_FOG_CHANGE_ASK,
                                   EVENT_ACTION_LIGHTING_MOVE_START};
    auto &event = events[index];
    assert(event.offset &&
           (event.state == EVENT_IDLE || event.state == EVENT_TESTING));
    event.action_steps = 60; // past the last of the deadlines
    unsigned ran = 0, left = 0;
    for (auto *group = event.actions;;) {
        auto *end = group + 1;
        bool writes_only = true;
        for (; *end != EVENT_ACTIONS && *end != EVENT_END; ++end) {
            writes_only &= *end >> 24 != EVENT_ACTIONS >> 24 ||
                           std::find(std::begin(writes), std::end(writes),
                                     *end) != std::end(writes);
        }
        if (writes_only) {
            unsigned *next = nullptr;
            const bool done = event_actions_run(&event, index, group, &next);
            assert(done && next == end);
        }
        ++(writes_only ? ran : left);
        if (*end == EVENT_END) {
            break;
        }
        group = end + 1;
    }
    event.action_steps = EVENT_STEPS_NONE;
    event.state = EVENT_SPENT;
    std::printf("SYNTHETIC: event %u wrote %u groups, %u left out\n", index,
                ran, left);
}

void end_chapter()
{
    require_synthetic(Synthetic::Story);
    std::puts("SYNTHETIC: a New Game turns into the end of chapter 1");
    assert(map_current == 0 && player.stage == 27 && player_control);
    assert(!chapter && !chapter_current && !saved_games());

    run_kept_writes(fight_ends);
    // The game itself shows the results of chapter 1 and the name of the next.
    // The event belongs to the last room of the chapter. Let it run in this
    // one.
    auto &event = events[chapter_ends];
    assert(event.offset && event.state == EVENT_IDLE);
    event.stages[0] = player.stage;
    event.state = EVENT_TESTING;
    step_until(
        "next chapter",
        [&] {
            return event.state == EVENT_SPENT &&
                   results_state == RESULTS_IDLE &&
                   chapter_screen_state == CHAPTER_SCREEN_IDLE &&
                   play_hold == PLAY_TASKS_RUNNING && player_control;
        },
        accept);
    assert(chapter == 1 && chapter_current == 1 && saved_game.score);

    run_kept_writes(way_opens);
    run_kept_writes(way_lit);
    step_until("fog and light", [] {
        return fog_state.reached == door_fog && lighting.reached == door_lights;
    });
    // A fresh value must not pass for a kept one. Hurt the player, pay the
    // player and count a level.
    const int whole = character_infos[player.record].health_total;
    unit_health_add(&units[0], 0, -whole / 4);
    money_add(1234);
    saved_game.level_counts[marked_level] = 3;
    assert(character_infos[player.record].health_total < whole);
}

void write_save()
{
    const bool over = saved_games() != 0;
    press(a);
    read_message(over ? SAVES_ASK_SAVE_OVER_TEXT_ID
                      : SAVES_ASK_SAVE_NEW_TEXT_ID);
    press(a);
    step_until("saved message", [&] {
        return saves_message.id ==
               (over ? SAVES_SAVED_OVER_TEXT_ID : SAVES_SAVED_NEW_TEXT_ID);
    });
    assert(saved_games() == 1);
    step_until("end of the message", [] { return !saves_message.id; });
    press(b);
    step_until("control", [] { return player_control != 0; });
}

void save_here(bool follows)
{
    require_synthetic(Synthetic::Story);
    const auto &at = player.positions[0];
    const auto &m = player.matrices[0];
    const int turned =
        int(std::lround(std::atan2(m._31, m._33) * 32768 / M_PI));
    assert(action_save_request(ACTION_NOW, 0, PLAYER_START_SLOT_NONE, at.x,
                               at.y, at.z, 0, turned, 0, EVENTS));
    wait_screen(MENU_TASK_SAVE_GAME, SAVE_BANNER_IMAGE);
    if (follows) {
        // The screen writes this copy of the events, which the game has made.
        auto &memory = saved_game.map_memories[data_map_index(map_current)];
        assert(memory.event_states[down.follow] == EVENT_IDLE);
        memory.event_states[down.follow] = EVENT_TESTING;
        std::printf("SYNTHETIC: event %u follows the link at once in this "
                    "save\n",
                    down.follow);
    }
    write_save();
    std::printf("SYNTHETIC: saved at %.2f %.2f %.2f in stage %u, health %u, "
                "score %u, money %d\n",
                at.x, at.y, at.z, player.stage,
                character_infos[player.record].health_total, saved_game.score,
                saved_game.money);
}

// From the main menu. Its cursor rests on Load Game when a game is saved.
void load_save()
{
    assert(saved_games() == 1 && system_save.save_order.count == 1);
    press(a);
    wait_screen(MENU_TASK_LOAD_GAME, LOAD_BANNER_IMAGE);
    press(a);
    read_message(SAVES_ASK_LOAD_TEXT_ID);
    press(a);
    step_until(
        "chapter prompt",
        [] { return chapter_screen_prompt_step && pad_notice_allowed_in_play; },
        [&](unsigned turn) {
            return install_screen_state == INSTALL_SCREEN_PROMPT &&
                           install_ready_step
                       ? accept(turn)
                       : XINPUT_GAMEPAD{};
        });
    press(a);
}

void load_game()
{
    load_save();
    step_until("control",
               [] { return map_state == MAP_STATE_RUNNING && player_control; });
    assert(map_current == 0 && player.stage == 27 && chapter == 1 &&
           chapter_current == 1);
}

// A push four turns after the press makes a long jump of it. After six the
// player goes straight up and only drifts.
void jump(float x, float z, bool far)
{
    settle();
    for (int i = 0; i < 60; ++i) {
        const bool over =
            std::hypot(x - player.position[0], z - player.position[2]) < .3F;
        const bool push = i >= (far ? 4 : 6) && !over;
        auto sample = push ? toward(x, z) : XINPUT_GAMEPAD{};
        sample.bAnalogButtons[a] = i < 6 ? 255 : 0;
        device_step(sample);
    }
    settle();
}

const Unit &bucket()
{
    const auto index = unit_find(UNIT_OBJECT, bucket_kind, bucket_number);
    assert(index < UNITS);
    return units[index];
}

Kept kept()
{
    assert(player.family == UNIT_CHARACTER && player.record < CHARACTERS);
    const auto &info = character_infos[player.record];
    Kept all{};
    all.vitals = {info.health_total, info.health_max_total, info.points,
                  info.points_max};
    std::copy_n(info.slot_items, CHARACTER_SLOTS, all.slots.begin());
    for (unsigned i = 0; i < INVENTORY_ENTRIES; ++i) {
        const auto &entry = saved_game.inventory[i];
        all.items[i] = unsigned(entry.item) << 8 | entry.count;
    }
    std::copy_n(saved_game.level_counts, LEVELS, all.level_counts.begin());
    std::copy_n(saved_game.level_tries, LEVELS, all.level_tries.begin());
    std::copy_n(saved_game.level_states, LEVELS, all.level_states.begin());
    all.totals = {saved_game.score,
                  unsigned(saved_game.money),
                  unsigned(saved_game.difficulty),
                  saved_game.chapter_counts.defeats,
                  unsigned(chapter),
                  unsigned(chapter_current)};
    return all;
}

std::vector<char> left_behind;

std::vector<char> frame_behind()
{
    const auto *data = static_cast<const char *>(
        loaded_files[LOADED_MAP_FILES + (map_frame_current ^ 1)].data);
    return {data, data + LOADED_MAP_FILE_SIZE};
}

void print_kept(const char *what, const Kept &all)
{
    std::printf("%s: health %u of %u, points %u of %u, score %u, money %u, "
                "chapter %u, items",
                what, all.vitals[0], all.vitals[1], all.vitals[2],
                all.vitals[3], all.totals[0], all.totals[1], all.totals[5]);
    for (const auto item : all.items) {
        if (item & 0xff && item >> 8 != ITEM_NONE) {
            std::printf(" %u x%u", item >> 8, item & 0xff);
        }
    }
    std::printf(", level counts");
    for (unsigned i = 0; i < LEVELS; ++i) {
        if (all.level_counts[i]) {
            std::printf(" %u:%u", i, all.level_counts[i]);
        }
    }
    std::puts("");
}

unsigned draws_between(unsigned from, unsigned to)
{
    unsigned count = 0;
    for (; from != to; ++count) {
        assert(count < 10000);
        from = next_seed(from);
    }
    return count;
}

// Where the live map's own start data puts a player who comes in by
// map_entrance.
MapPlacementPoint entrance()
{
    const auto base = map_file_base();
    const auto &start = *reinterpret_cast<const MapPlacement *>(
        map_sections[MAP_SECTION_PLACEMENTS]);
    const auto *at = reinterpret_cast<const unsigned *>(base + start.commands);
    for (; *at != PLACEMENT_POSITION_LISTED; ++at) {
        assert(*at != PLACEMENT_END);
    }
    assert(at[1] == PLACEMENT_FIXED);
    const auto *points =
        reinterpret_cast<const MapPlacementPoint *>(base + at[2]);
    unsigned count = 0;
    while (points[count].w != PLACEMENT_POINTS_END) {
        ++count;
    }
    return points[map_entrance % count];
}

void check_quiet()
{
    assert(movie_playing == MOVIE_NONE && !scene_is_playing() &&
           scene_current == SCENE_NONE && scene_pending == SCENE_NONE);
    assert(chapter_screen_state == CHAPTER_SCREEN_IDLE &&
           results_state == RESULTS_IDLE &&
           install_screen_state == INSTALL_SCREEN_OFF && !saves_message.id);
    assert(play_step_ran && play_hold == PLAY_TASKS_RUNNING && !world_paused &&
           !load_cover_active);
}

void print_stages()
{
    std::printf("Stages in play");
    for (const auto &stage : stages) {
        if (stage.used) {
            std::printf(" %u", stage.id);
        }
    }
    std::puts("");
}

// Every stage in play and every unit's stage belongs to the map entered. The
// files of the old map are another matter, see visit.
void check_roster(const Passage &way)
{
    assert(stage_find(way.stage) < STAGES);
    for (const auto &stage : stages) {
        assert(!stage.used || stage.map == way.to);
    }
    for (const auto &unit : units) {
        if (unit.family != UNIT_NO_FAMILY && unit.stage != STAGE_ID_NONE) {
            const auto at = stage_find(unit.stage);
            assert(at < STAGES && stages[at].used);
        }
    }
}

void check_change(const Passage &way, unsigned draws)
{
    assert(map_state == MAP_STATE_STARTED && map_entrance == way.exit &&
           map_frame_maps[map_frame_current] == way.to);
    assert(!followed_link.active && player.stage == way.stage);
    check_roster(way);
    const auto start = entrance();
    const auto &at = player.positions[0];
    std::printf("Map %u by entrance %u, start data %.2f %.2f %.2f, player %.2f "
                "%.2f %.2f, %u random numbers on this turn\n",
                way.to, map_entrance, start.x, start.y, start.z, at.x, at.y,
                at.z, draws);
    print_stages();
    assert(std::hypot(at.x - start.x, at.z - start.z) < .01F &&
           std::abs(at.y - start.y) < .25F);
    assert(events[way.receive].state == EVENT_RUNNING);
}

// Press X in the bucket and ride it through the link. The stick is pushed long
// before the game gives control back. Return the move that the player stood in
// until then.
unsigned short ride(const Passage &way)
{
    constexpr unsigned lift = 180; // turns, by the event that receives
    enum { asking, loading, arrived } phase = asking;
    assert(map_current == way.from && map_state == MAP_STATE_RUNNING);
    const auto before = kept();
    const auto left = player.stage;
    const auto frame = map_frame_current;
    std::printf("Map %u, stage %u, random state %08x\n", map_current, left,
                read_seed());
    print_kept("Before the change", before);
    print_stages();
    assert(stage_find(left) < STAGES);
    for (const auto &stage : stages) {
        assert(!stage.used || stage.map == way.from);
    }
    use_bucket();
    assert(events[way.lower].state == EVENT_RUNNING);

    unsigned lowering = 0, preload = 0, after = 0, moved = 0, fell = 0;
    unsigned short idle = MOVE_NONE;
    const Wait wait("control on the other side");
    while (!player_control) {
        const auto seed = read_seed();
        const auto time = saved_game.play_time;
        const auto at = player.positions[0];
        idle = player.move;
        const bool loaded = preload_done_map == way.to &&
                            map_preload_step == MAP_PRELOAD_STEP_TAKE &&
                            !load_queue_busy_inline();
        wait.turn(phase == arrived && after >= lift / 2 ? toward(way.x, way.z)
                                                        : XINPUT_GAMEPAD{});
        const auto draws = draws_between(seed, read_seed());
        check_quiet();
        assert(kept() == before && saved_game.play_time == time + 1);
        if (phase == arrived) {
            ++after;
            assert(map_current == way.to && map_frame_current != frame &&
                   map_state == MAP_STATE_RUNNING);
            check_roster(way);
            const bool rests =
                character_states[player.record].surroundings.found;
            assert(rests || player.position[1] < at.y);
            fell += !rests;
            assert(player_control ||
                   std::hypot(player.position[0] - at.x,
                              player.position[2] - at.z) < .001F);
        } else if (map_current == way.to) {
            assert(phase == loading && loaded && map_frame_current != frame);
            check_change(way, draws);
            left_behind = frame_behind();
            phase = arrived;
        } else {
            // The old map runs until the next one is there, and no longer.
            assert(!(phase == loading && loaded) && map_current == way.from &&
                   map_frame_current == frame &&
                   map_state == MAP_STATE_RUNNING && player.stage == left &&
                   stages[stage_find(left)].used);
            moved += player.position[1] != at.y;
            ++lowering;
            if (phase == asking && events[way.lower].state == EVENT_SPENT) {
                assert(events[way.ask].state == EVENT_SPENT);
                phase = loading;
            }
            if (phase == loading) {
                assert(events[way.follow].state == EVENT_TESTING);
                ++preload;
            }
        }
    }
    std::printf("Map %u ran %u turns after X, %u of them in motion and %u "
                "during the preload. Control in map %u after %u turns, %u of "
                "them in a fall\n",
                way.from, lowering, moved, preload, way.to, after, fell);
    assert(phase == arrived && after == lift && preload && moved > 1);
    assert(frame_behind() == left_behind);
    return idle;
}

// Count what the next turn draws of each stage in play.
std::array<unsigned, STAGES> stage_strips;

void count_stage_strips()
{
    for (unsigned i = 0; i < STAGES; ++i) {
        stage_strips[i] +=
            stages[i].used && stages[i].model &&
            belongs_to_model(*stages[i].model, vertex_streams[0].buffer);
    }
}

// Take a turn and keep its picture, if this run draws any. The turn must draw
// the stage that the player is in.
void show(const XINPUT_GAMEPAD &sample)
{
    if (pictures_enabled()) {
        picture_begin(system_state.frame_count + 1);
    }
    stage_strips = {};
    observe_strip = count_stage_strips;
    device_step(sample);
    observe_strip = nullptr;
    std::printf("Turn %u drew", unsigned(system_state.frame_count));
    for (unsigned i = 0; i < STAGES; ++i) {
        if (stage_strips[i]) {
            std::printf(" %u strips of stage %u of map %u", stage_strips[i],
                        stages[i].id, stages[i].map);
        }
    }
    std::puts("");
    assert(stage_strips[stage_find(player.stage)]);
}

// The stick was pushed before the game gave control back. The player has to
// follow it on that very turn, and go on.
void check_control(const Passage &way, unsigned short idle)
{
    assert(player_control && player.stage == way.stage);
    const auto first = player.move;
    const auto from = player.positions[0];
    for (unsigned i = 1; i <= 30; ++i) {
        const auto sample = toward(way.x, way.z);
        i == 12 ? show(sample) : device_step(sample);
    }
    const float moved =
        std::hypot(player.position[0] - from.x, player.position[2] - from.z);
    std::printf("Control in stage %u, held stick took move %u to %u, %.2f "
                "metres in 30 turns\n",
                way.stage, idle, first, moved);
    assert(first != idle && moved > .3F);
}

// Leave the well and come back to its edge. Two events that hand over to each
// other stand in the way. The files of map 0 stay loaded as long as the player
// stands in the box that asks for map 0 again, and go when another stage needs
// their place.
void visit()
{
    constexpr unsigned inward = 9, outward = 8;
    constexpr unsigned short next_stage = 94;
    assert(events[inward].state == EVENT_TESTING &&
           events[outward].state != EVENT_TESTING);
    jump(-9.2F, 21.5F, true);
    walk(-9.2F, 13.8F);
    settle();
    assert(events[inward].state == EVENT_SPENT &&
           events[outward].state == EVENT_TESTING);
    step_until("next stage", [] {
        return load_record_done(next_stage, 0, 1) && !load_queue_busy_inline();
    });
    for (const auto &record : load_records) {
        assert(record.state == LOAD_RECORD_FREE || record.map == 1);
    }
    for (const auto &block : file_blocks) {
        assert(!block.used || block.map == MAP_NONE || block.map == 1);
    }
    walk(-9.2F, 15.3F);
    settle();
    assert(events[inward].state == EVENT_TESTING &&
           events[outward].state == EVENT_SPENT);
    std::printf("Events %u and %u ran. No file of a stage of map 0 is left\n",
                inward, outward);
    // The bucket stands on the floor. Push against its edge, so that the jump
    // over it always starts from the same place.
    walk(-9.2F, 22.4F);
    for (int i = 0; i < 40; ++i) {
        device_step(toward(-9.2F, 24.4F));
    }
    jump(-9.2F, 24.4F, false);
    const auto &at = bucket().position;
    std::printf(
        "Back in the bucket, %.2f metres from its middle\n",
        std::hypot(player.position[0] - at[0], player.position[2] - at[2]));
    assert(std::hypot(player.position[0] - at[0], player.position[2] - at[2]) <
           .8F);
}

void use_bucket()
{
    use(bucket().position[0], bucket().position[2]);
}

void reach_well()
{
    // The way back that event 345 opened, down to the item beside the well.
    constexpr float way[][2] = {{10, 10},   {17.5F, 6},      {25, 1.5F},
                                {30, -.8F}, {35, -2.9F},     {36.9F, -4.8F},
                                {36, -7},   {34.6F, -11},    {32.3F, -13.2F},
                                {30, -16},  {27.5F, -19.5F}, {26.5F, -20.9F}};
    for (const auto &point : way) {
        walk(point[0], point[1]);
    }
    assert(!inventory_count(well_item));
    use(25.8F, -22);
    step_until(
        "open hatch",
        [] { return player_control && bucket().move == hatch_open; },
        [](unsigned turn) {
            return item_get_state == ITEM_GET_SCRIPT_HELD ? accept(turn)
                                                          : XINPUT_GAMEPAD{};
        });
    assert(inventory_count(well_item) == 1);
    walk(24.33F, -24.39F);
    settle();
}

void follow_link()
{
    reach_well();
    show({});
    // The save keeps the fog and the lights, and so does the way back.
    const auto check_lit = [] {
        assert(fog_state.reached == door_fog &&
               lighting.reached == door_lights);
    };
    check_lit();
    std::array<unsigned char, EVENTS> left;
    for (unsigned i = 0; i < EVENTS; ++i) {
        left[i] = events[i].state;
    }

    check_control(down, ride(down));
    for (const unsigned event : {3, 4, 5}) {
        assert(events[event].state == EVENT_TESTING);
    }
    visit();

    const auto idle = ride(up);
    // Map 0 has to be as the player left it. Only the events that lead through
    // the door are spent now. Control came back with event 399, which lets the
    // door be used again.
    for (unsigned i = 0; i < EVENTS; ++i) {
        const bool door = i == down.ask || i == down.follow || i == 399;
        if (events[i].state != (door ? EVENT_SPENT : left[i])) {
            std::fprintf(stderr, "Event %u of map 0 went from %u to %u\n", i,
                         left[i], events[i].state);
            std::abort();
        }
    }
    assert(inventory_count(well_item) == 1 &&
           unit_find(UNIT_ITEM, well_item_unit, 0) >= UNITS);
    check_control(up, idle);
    check_lit();
    assert(bucket().move == hatch_open &&
           events[down.lower].state == EVENT_TESTING);
    if (pictures_enabled()) {
        check_pictures();
    }
}
} // namespace link_test

void check_link()
{
    link_test::load_game();
    link_test::follow_link();
}

// The save has none of the events that lead to the door, only what they leave.
void make_link_start()
{
    link_test::end_chapter();
    link_test::save_here();
}

// The same, with the event that follows the link ready to do so.
void make_change_start()
{
    link_test::end_chapter();
    link_test::save_here(true);
}

void (*link_run)();
const char *const *link_test::link_arguments;

std::optional<LinkBegin> choose_link_run(int argc, char **argv)
{
    struct Run {
        std::string_view option;
        LinkBegin begin;
        void (*run)();
        int words = 0; // after the profile
    };
    static constexpr Run runs[] = {
        {"--synthetic-link-start", LinkBegin::NewGame, make_link_start},
        {"--synthetic-change-start", LinkBegin::NewGame, make_change_start},
        {"--synthetic-link", LinkBegin::Menu, check_link},
        {"--synthetic-link-fault", LinkBegin::Menu, check_link_fault, 2},
        {"--synthetic-change-fault", LinkBegin::Menu, check_change_fault, 2},
        {"--synthetic-link-repeat", LinkBegin::Menu, check_link_repeat},
        {"--synthetic-link-save", LinkBegin::Menu, make_link_save},
        {"--synthetic-link-defeat", LinkBegin::Menu, check_link_defeat},
        {"--synthetic-link-retry", LinkBegin::NewGame, check_link_retry},
        {"--fortress-key", LinkBegin::Menu, check_fortress_key},
        {"--fortress-chapter-2", LinkBegin::Menu, check_fortress_chapter_2},
        {"--fortress-well", LinkBegin::Menu, check_fortress_well},
        {"--village-river", LinkBegin::Menu, check_village_river},
        {"--village-yard", LinkBegin::Menu, check_village_yard},
    };
    for (const auto &run : runs) {
        if (argc >= 4 + run.words && run.option == argv[2]) {
            if (run.option.starts_with("--synthetic-")) {
                declare_synthetic(Synthetic::Story);
            }
            link_run = run.run;
            profile_path = argv[3];
            link_test::link_arguments = argv + 4;
            return run.begin;
        }
    }
    return {};
}
