// Save at the first save point, then go on from that save in a new process.
// Controller input alone drives every step. check_save.py runs the processes.
// The numbers of events, levels and rooms belong to map 0 of the real disc.
#include "disc_files.h"
#include "disc_input.h"
#include "disc_picture.h"
#include "disc_read.h"
#include "app/utility_drive.h"
#include "disc_walk.h"
#include "observed.h"
#include "profile.h"
#include "profile_storage.h"
#include "content/disc.h"
#include "content_placements.h"
#include "character/info.h"
#include "event/actions.h"
#include "event/event.h"
#include "file/block.h"
#include "game/level.h"
#include "game/mode.h"
#include "game/pads.h"
#include "game/play.h"
#include "game/world.h"
#include "input/pad.h"
#include "item/table.h"
#include "map/data.h"
#include "map/file.h"
#include "map/map.h"
#include "map/play.h"
#include "menu/banner.h"
#include "menu/end_prompt.h"
#include "menu/install_screen.h"
#include "menu/request.h"
#include "menu/save_summary.h"
#include "menu/saves_screen.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "system/main.h"
#include "system/task.h"
#include "ui/chapter_screen.h"
#include "ui/text_box.h"
#include "unit/unit.h"
#include <cri_adxf.h>
#include <sqlite3.h>

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <type_traits>

extern int install_ready_step;
extern ADX_FS *install_copy_adxf; // the archive that the install copies last

namespace
{
const Unit &player = units[0];
constexpr unsigned a = 0, b = 1; // the pad's analog buttons
constexpr unsigned save_stage = 32, save_room = 49;
// The statue speaks once, and saves on every press.
constexpr unsigned statue_speaks = 440, statue_saves = 443, statue_asks = 444;
// Two soldiers wait above the stairs. They come with an event of their own.
constexpr unsigned guards_come = 261, guard_kind = 68;

// What the live game held while the save screen was open. The save must give
// it back to whichever process loads it.
struct Kept {
    Vector position;
    Matrix rotation;
    unsigned short map, stage, health, health_most, points, points_most;
    // A blow takes its loss from the words. The game adds the total up again.
    unsigned short health_words[HEALTH_WORDS], health_most_words[HEALTH_WORDS];
    unsigned short slot_items[CHARACTER_SLOTS];
    InventoryEntry inventory[INVENTORY_ENTRIES];
    unsigned char level_counts[LEVELS], level_tries[LEVELS];
    unsigned char level_states[LEVELS];
    unsigned char event_flags[EVENT_FLAGS];
    unsigned char map_marks[MAP_MARK_ROWS][MAP_MARK_COLUMNS];
    unsigned char difficulty;
    unsigned play_time, score, chapter_defeats, game_defeats;
    int money, continues;
    unsigned char events[EVENTS];
    int placements[MAP_MEMORY_PLACEMENTS];
    unsigned placement_count, changed_placements;
};
static_assert(std::is_trivially_copyable_v<Kept>);

// What shows that a wait gets somewhere: the game's modes and screens, and how
// much of an archive a new process has copied.
struct Progress {
    int mode, menu, message, map, copied;
    unsigned install, chapter;
    bool operator==(const Progress &) const = default;
};

Progress progress()
{
    return {game_mode,
            menu_task_request,
            saves_message.id,
            map_state,
            install_copy_adxf ? install_copy_adxf->rdsct : 0,
            install_screen_state,
            chapter_screen_state};
}

// Reads finish in their own time, and a Debug build that draws every turn takes
// minutes to copy the map's archive. So a wait fails only when nothing has
// moved for two minutes. CTest limits the total.
template <class Done, class Input>
unsigned step_until(const char *what, Done done, Input input)
{
    using Clock = std::chrono::steady_clock;
    auto moved = Clock::now();
    auto last = progress();
    unsigned turns = 0;
    for (; !done(); ++turns) {
        if (const auto now = progress(); now != last) {
            last = now;
            moved = Clock::now();
        }
        if (Clock::now() - moved > std::chrono::seconds(120)) {
            std::fprintf(stderr,
                         "No %s. Mode %d, menu %d, message %x, install %u, "
                         "chapter %u, map state %d, %d sectors copied\n",
                         what, game_mode, menu_task_request, saves_message.id,
                         install_screen_state, chapter_screen_state, map_state,
                         progress().copied);
            std::abort();
        }
        device_step(input(turns));
    }
    return turns;
}

template <class Done> unsigned step_until(const char *what, Done done)
{
    return step_until(what, done, [](unsigned) { return XINPUT_GAMEPAD{}; });
}

XINPUT_GAMEPAD button(unsigned index)
{
    XINPUT_GAMEPAD sample{};
    sample.bAnalogButtons[index] = 255;
    return sample;
}

void press(unsigned index)
{
    device_step(button(index));
    device_step({});
}

// Keep this turn's picture for a person to look at.
void show(const char *label)
{
    if (pictures_enabled()) {
        picture_screen(label, system_state.frame_count + 1);
    }
    device_step({});
}

// Read the original pack to find each command word. The live section can
// change its commands, but the tests, stages and box dimensions must survive
// both the save and its restoration.
void observe_placements(Kept &now)
{
    const auto block = std::find_if(
        std::begin(file_blocks), std::end(file_blocks), [](const auto &b) {
            return b.used && b.file != FILE_KEY_NONE &&
                   b.start == FileAddress(map_file);
        });
    assert(block != std::end(file_blocks));
    const auto bytes = disc_file(*mounted_disc, block->file);
    const ngb::content::PackView file(bytes);
    const auto original = file.bounded_entry(0).value();
    assert(map_file_base() == block->start + file.offset(0));
    assert(map_file_base() + original.size() <= block->end);
    const ngb::content::Record live(
        {reinterpret_cast<const std::byte *>(map_file_base()), original.size()},
        "live map");
    assert(FileAddress(map_sections[MAP_SECTION_PLACEMENTS]) ==
           map_file_base() + original.u32(4 * MAP_SECTION_PLACEMENTS));
    auto count = read_placement_commands(original, live, now.placements);
    now.placement_count = count.total;
    now.changed_placements = count.changed;
}

Kept observe()
{
    Kept now{};
    const auto &info = character_infos[player.record];
    now.map = map_current;
    now.stage = player.stage;
    now.position = player.positions[0];
    now.rotation = player.matrices[0];
    now.health = info.health_total;
    now.health_most = info.health_max_total;
    std::copy_n(info.health, HEALTH_WORDS, now.health_words);
    std::copy_n(info.health_max, HEALTH_WORDS, now.health_most_words);
    now.points = info.points;
    now.points_most = info.points_max;
    std::copy_n(info.slot_items, CHARACTER_SLOTS, now.slot_items);
    std::copy_n(saved_game.inventory, INVENTORY_ENTRIES, now.inventory);
    std::copy_n(saved_game.level_counts, LEVELS, now.level_counts);
    std::copy_n(saved_game.level_tries, LEVELS, now.level_tries);
    std::copy_n(saved_game.level_states, LEVELS, now.level_states);
    std::copy_n(saved_game.event_flags, EVENT_FLAGS, now.event_flags);
    std::memcpy(now.map_marks, saved_game.map_marks, sizeof now.map_marks);
    now.difficulty = saved_game.difficulty;
    now.play_time = saved_game.play_time;
    now.score = saved_game.score;
    now.chapter_defeats = saved_game.chapter_counts.defeats;
    now.game_defeats = saved_game.game_counts.defeats;
    now.money = saved_game.money;
    now.continues = saved_game.game_counts.continues;
    for (unsigned i = 0; i < EVENTS; ++i) {
        now.events[i] = events[i].state;
    }
    observe_placements(now);
    return now;
}

std::string observations()
{
    return std::string(profile_path) + ".observed";
}

Kept read_kept()
{
    Kept kept;
    std::ifstream file(observations(), std::ios::binary);
    file.read(reinterpret_cast<char *>(&kept), sizeof kept);
    assert(file && file.peek() == std::ifstream::traits_type::eof());
    return kept;
}

// The turns since the game began to load. The clock runs on through them.
class Loading
{
    unsigned began = system_state.frame_count;

  public:
    unsigned turns() const
    {
        return system_state.frame_count - began;
    }
};

float apart(const Vector &from, const Vector &to)
{
    return std::hypot(from.x - to.x, from.y - to.y, from.z - to.z);
}

// Print a difference and count it, so that a failed test names them all.
class Differences
{
    const char *when;
    unsigned count = 0;

  public:
    explicit Differences(const char *when) : when(when)
    {
    }
    bool none() const
    {
        return !count;
    }
    void same(const char *what, long long was, long long is)
    {
        if (was != is) {
            std::fprintf(stderr, "%s: %s %lld, not %lld\n", when, what, is,
                         was);
            ++count;
        }
    }
    template <class Row>
    void row(const char *what, const Row &was, const Row &is)
    {
        if (std::memcmp(&was, &is, sizeof was)) {
            std::fprintf(stderr, "%s: other %s\n", when, what);
            ++count;
        }
    }
    void near(const char *what, float is, float limit)
    {
        if (!(is < limit)) {
            std::fprintf(stderr, "%s: %s %.4f, limit %.4f\n", when, what, is,
                         limit);
            ++count;
        }
    }
};

// What the player has and has done. Neither the save, nor the load, nor the
// first turns after it may give or take any of it.
void check_belongings(Differences &found, const Kept &was, const Kept &is)
{
    found.same("map", was.map, is.map);
    found.same("stage", was.stage, is.stage);
    found.same("health", was.health, is.health);
    found.same("full health", was.health_most, is.health_most);
    found.row("health words", was.health_words, is.health_words);
    found.row("full health words", was.health_most_words, is.health_most_words);
    found.same("points", was.points, is.points);
    found.same("most points", was.points_most, is.points_most);
    found.row("slot items", was.slot_items, is.slot_items);
    found.row("items", was.inventory, is.inventory);
    found.same("money", was.money, is.money);
    found.same("score", was.score, is.score);
    found.same("difficulty", was.difficulty, is.difficulty);
    found.same("chapter defeats", was.chapter_defeats, is.chapter_defeats);
    found.same("game defeats", was.game_defeats, is.game_defeats);
    found.row("level counts", was.level_counts, is.level_counts);
    found.row("level tries", was.level_tries, is.level_tries);
    found.row("level states", was.level_states, is.level_states);
    found.row("event flags", was.event_flags, is.event_flags);
    found.row("map marks", was.map_marks, is.map_marks);
    found.same("placement count", was.placement_count, is.placement_count);
    for (unsigned i = 0; i < was.placement_count; ++i) {
        if (was.placements[i] != is.placements[i]) {
            std::fprintf(stderr, "Placement %u, ", i);
            found.same("commands", was.placements[i], is.placements[i]);
        }
    }
}

// The restored world before any event runs. The clock comes from the save, or
// from the defeat that the settings remember.
void check_restored(const Kept &kept, int continues, unsigned clock,
                    const Loading &loading)
{
    const auto now = observe();
    Differences found("Restored");
    check_belongings(found, kept, now);
    // No address survives the save. player_start_place must have rebound
    // the equipped items to motion tables in this process's resident files.
    for (int slot = 0; slot < CHARACTER_SLOTS; ++slot) {
        auto item = kept.slot_items[slot];
        if (item != ITEM_NONE) {
            assert(FileAddress(saved_game.slot_blocks[slot]) ==
                   data_item_motion_block(slot, item));
        }
    }
    found.same("continues", continues, now.continues);
    for (unsigned i = 0; i < EVENTS; ++i) {
        if (kept.events[i] != now.events[i]) {
            std::fprintf(stderr, "Event %u, ", i);
            found.same("state", kept.events[i], now.events[i]);
        }
    }
    found.near("distance", apart(now.position, kept.position), .001F);
    const float facing = now.rotation._31 * kept.rotation._31 +
                         now.rotation._33 * kept.rotation._33;
    found.near("turn", 1 - facing, .001F);
    if (now.play_time < clock || now.play_time > clock + loading.turns()) {
        std::fprintf(stderr, "%u turns to load, ", loading.turns());
        found.same("play time", clock, now.play_time);
    }
    assert(found.none());
}

// The player has control again and the events have run. Nothing may be given a
// second time. Only the events that the map marks may differ from the save.
void check_resumed(const Kept &kept)
{
    const auto now = observe();
    Differences found("At control");
    check_belongings(found, kept, now);
    for (unsigned i = 0; i < EVENTS; ++i) {
        if (kept.events[i] != now.events[i] && !events[i].saved_testing) {
            std::fprintf(stderr, "Event %u, ", i);
            found.same("state", kept.events[i], now.events[i]);
        }
    }
    found.near("distance", apart(now.position, kept.position), .25F);
    assert(found.none());
}

// Wait for a screen's banner to slide in. The screen comes with it and takes
// no press before that.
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

const Unit &statue()
{
    const auto *object =
        std::find_if(std::begin(units), std::end(units), [](const Unit &u) {
            return u.family == UNIT_OBJECT && u.kind == 232 && !u.number;
        });
    assert(object != std::end(units) && object->stage == save_stage);
    return *object;
}

// Use the statue as a player does. Return whether it spoke before it opened
// the save screen.
bool open_save_screen()
{
    const auto &object = statue();
    use(object.position[0], object.position[2]);
    bool spoke = false;
    step_until(
        "save screen",
        [] {
            return task_state(TASK_MENUS) &&
                   menu_task_request == MENU_TASK_SAVE_GAME;
        },
        [&](unsigned turn) {
            spoke |= text_boxes[MAIN_BOX].open != 0;
            return text_boxes[MAIN_BOX].open && turn % 40 == 39
                       ? button(a)
                       : XINPUT_GAMEPAD{};
        });
    // The event has asked for the save and tests for the next press. The map's
    // task waits inside the save for as long as the screen is open.
    assert(!player_control && events[statue_saves].state == EVENT_TESTING);
    wait_screen(MENU_TASK_SAVE_GAME, SAVE_BANNER_IMAGE);
    show("save-screen");
    return spoke;
}

void leave_save_screen()
{
    press(b);
    wait_control();
    assert(!task_state(TASK_MENUS) && !world_paused);
    check_standing("Back from the save screen", save_stage, save_room);
    check_events({statue_speaks}, {statue_saves, statue_asks});
}

int64_t games()
{
    return stored("SELECT count(*) FROM games");
}

int64_t game_revision()
{
    return stored("SELECT revision FROM games WHERE slot=0");
}

// A new process copies the map's files first and asks for a press of its own.
// Then the chapter's name asks for one. The restored world waits behind it, and
// no event has run in it yet.
void enter_chapter(const Kept &kept, int continues, unsigned clock,
                   const Loading &loading)
{
    unsigned installs = 0;
    step_until(
        "chapter prompt",
        [] { return chapter_screen_prompt_step && pad_notice_allowed_in_play; },
        [&](unsigned turn) {
            if (install_screen_state != INSTALL_SCREEN_PROMPT ||
                !install_ready_step || turn % 40 != 39) {
                return XINPUT_GAMEPAD{};
            }
            ++installs;
            return button(a);
        });
    assert(chapter_screen_state == CHAPTER_SCREEN_WAITING);
    assert(map_state == MAP_STATE_STARTING && game_mode == MODE_PLAY);
    check_restored(kept, continues, clock, loading);
    press(a);
    step_until("control",
               [] { return map_state == MAP_STATE_RUNNING && player_control; });
    check_resumed(kept);
    assert(events[guards_come].state == EVENT_TESTING);
    assert(std::none_of(std::begin(units), std::end(units), [](const Unit &u) {
        return u.family == UNIT_CHARACTER && &u != &player;
    }));
    std::printf("Restored in %u turns, %u presses for the install\n",
                loading.turns(), installs);
    // At the source's own rate the archives alone take longer.
    assert(!played_copy() || loading.turns() < 2000);
}

// From the main menu. Its cursor rests on Load Game when a game is saved.
void load_game(const Kept &kept)
{
    assert(games() == 1 && game_revision() >= 1);
    assert(system_save.save_order.count == 1 && !saved_game.player_kept);
    press(a);
    wait_screen(MENU_TASK_LOAD_GAME, LOAD_BANNER_IMAGE);
    assert(game_mode == MODE_LOAD_GAME);
    show("load-screen");
    press(a);
    read_message(SAVES_ASK_LOAD_TEXT_ID);
    show("load-question");
    const Loading loading;
    press(a);
    enter_chapter(kept, kept.continues, kept.play_time, loading);
    assert(!saved_game.save_slot);
}

// The next action counts on the turn it comes, and the floor holds the player
// through the walk that follows. The statue is in the way of check_movement.
void play_on(const char *label)
{
    check_standing(label, save_stage, save_room);
    const auto start = player.positions[0];
    const auto rest = player.move;
    device_step(toward(-12.50F, -34.60F));
    constexpr unsigned stick = PAD_LEFT_STICK_UP | PAD_LEFT_STICK_DOWN |
                               PAD_LEFT_STICK_LEFT | PAD_LEFT_STICK_RIGHT;
    assert(pads[player_pads[0]].pressed & stick);
    const float moved = std::hypot(player.positions[0].x - start.x,
                                   player.positions[0].z - start.z);
    assert(player.move != rest && moved > 0);
    walk(-12.50F, -34.60F, true);
    settle();
    assert(std::abs(player.positions[0].y - start.y) < .1F);
    check_standing("After the first steps", save_stage, save_room);
}

// The wall that fell on the way here must not stand again. Go out through the
// gap and come back.
void pass_wall(const Kept &kept)
{
    assert(kept.changed_placements >= 2);
    walk(-10.40F, -33.40F, true);
    walk(-8.00F, -33.40F, true);
    assert(player.position[0] > -8.6F);
    walk(-10.40F, -33.40F, true);
    assert(events[253].state == EVENT_SPENT);
    std::printf("Through the gap in the wall and back, %u placements changed\n",
                kept.changed_placements);
}

unsigned guards()
{
    return unsigned(
        std::count_if(std::begin(units), std::end(units), [](const Unit &u) {
            return u.family == UNIT_CHARACTER && u.kind == guard_kind;
        }));
}

void climb_stairs()
{
    walk(-12.50F, -34.60F, true);
    walk(-12.50F, -38.90F, true);
    walk(-12.40F, -39.50F, true);
    walk(-6.40F, -39.50F, true);
    assert(events[guards_come].state == EVENT_SPENT && guards() == 2);
    std::printf("Up the stairs, health %d, two soldiers wait\n",
                character_infos[player.record].health_total);
}

// Walk up to the soldiers and never answer them.
void lose()
{
    constexpr float way[][2] = {
        {-6.4F, -42.2F}, {-3.5F, -46.6F}, {-2.0F, -51.5F}};
    unsigned at = 0, turns = 0;
    for (; map_state != MAP_STATE_OVER; ++turns) {
        assert(turns < 12000 && map_state == MAP_STATE_RUNNING);
        const float x = way[at][0], z = way[at][1];
        const float left =
            std::hypot(x - player.position[0], z - player.position[2]);
        if (left < .6F && at + 1 < std::size(way)) {
            ++at;
        }
        device_step(left < .6F ? XINPUT_GAMEPAD{} : head_for(x, z));
    }
    assert(!character_infos[player.record].health_total);
    std::printf("Defeated after %u turns, stage %u room %u\n", turns,
                player.stage, player.room);
}

// Defeat asks its question, and the first answer is Continue.
void wait_question()
{
    step_until("question", [] {
        assert(!play_end);
        return end_question.state == QUESTION_ASKING;
    });
    show("continue");
    assert(end_question.state == QUESTION_ASKING && !end_question.choice);
}

void take_continue()
{
    device_step(button(a));
    assert(end_question.state == QUESTION_TAKEN);
    step_until("answer", [] { return play_end != 0; });
    assert(play_end == PLAY_END_CONTINUE && !saved_game.save_slot);
}

// Go on from the save.
void continue_game(const Kept &kept)
{
    const auto revision = game_revision();
    wait_question();
    // The time played since the save still counts. Defeat keeps it with the
    // settings.
    const auto clock = system_save.slot_play_times[0];
    assert(clock > kept.play_time);
    std::printf("Played %u steps since the save\n", clock - kept.play_time);
    const Loading loading;
    take_continue();
    // Defeat keeps the settings. It never writes a game.
    assert(games() == 1 && game_revision() == revision);
    step_until("end of play", [] { return game_mode != MODE_PLAY; });
    enter_chapter(kept, kept.continues + 1, clock, loading);
    assert(games() == 1 && game_revision() == revision);
}

// Hold the file as another program would, so that the next write fails.
class HeldFile
{
    sqlite3 *db = nullptr;

  public:
    HeldFile()
    {
        assert(sqlite3_open(ngb::Profile::filename(), &db) == SQLITE_OK);
        assert(sqlite3_exec(db, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) ==
               SQLITE_OK);
    }
    ~HeldFile()
    {
        assert(sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr) ==
               SQLITE_OK);
        assert(sqlite3_close(db) == SQLITE_OK);
    }
    HeldFile(const HeldFile &) = delete;
    HeldFile &operator=(const HeldFile &) = delete;
};

// Note what the live game holds while the save screen is open, for the process
// that loads the save. The player held the same before the statue was used.
Kept keep(const Kept &before)
{
    auto kept = observe();
    Differences lost("At the save screen");
    check_belongings(lost, before, kept);
    assert(lost.none());
    // The save puts the player where the statue's event says: a meter in front
    // of the statue and turned to it, not where the player used it from.
    kept.position = save_request.position;
    kept.rotation = save_request.rotation;
    const auto &object = statue();
    const float x = object.position[0] - kept.position.x;
    const float z = object.position[2] - kept.position.z;
    const float from_statue = std::hypot(x, z);
    std::printf("The save stands the player %.4f m from the statue and %.4f m "
                "from here\n",
                from_statue, apart(kept.position, before.position));
    const float facing =
        (x * kept.rotation._31 + z * kept.rotation._33) / from_statue;
    Differences place("Saved place");
    place.near("distance from the player",
               apart(kept.position, before.position), .4F);
    place.near("distance from a meter before the statue",
               std::abs(from_statue - 1), .01F);
    place.near("turn from the statue", 1 - facing, .01F);
    assert(place.none());
    // The map marks two events that run again after a load, even when they are
    // spent.
    unsigned again = 0;
    for (unsigned i = 0; i < EVENTS; ++i) {
        if (events[i].saved_testing) {
            kept.events[i] = EVENT_TESTING;
            ++again;
        }
    }
    assert(again == 2 && events[445].saved_testing &&
           events[446].saved_testing);
    assert(kept.changed_placements >= 2);
    std::ofstream file(observations(), std::ios::binary);
    file.write(reinterpret_cast<const char *>(&kept), sizeof kept);
    file.close();
    assert(file);
    return kept;
}
} // namespace

void check_save()
{
    const bool streaming = stream_pictures;
    stream_pictures = pictures_enabled();
    assert(!games() && saved_game.save_slot == SAVED_GAME_NO_SLOT);
    const auto before = observe();
    const bool spoke = open_save_screen();
    assert(spoke && events[statue_speaks].state == EVENT_SPENT);
    const auto kept = keep(before);

    press(a);
    read_message(SAVES_ASK_SAVE_NEW_TEXT_ID);
    show("save-question");
    assert(!games());
    press(a);
    step_until("saved message",
               [] { return saves_message.id == SAVES_SAVED_NEW_TEXT_ID; });
    assert(saves_made == 1 && !saved_game.save_slot);
    assert(system_save.save_order.count == 1);
    assert(games() == 1 && game_revision() == 1);
    show("saved");
    step_until("end of the message", [] { return !saves_message.id; });
    leave_save_screen();
    play_on("After the save");
    if (pictures_enabled()) {
        check_screen_pictures();
    }
    std::printf("Saved a new game, health %u\n", kept.health);
    stream_pictures = streaming;
}

void check_continue()
{
    const bool streaming = stream_pictures;
    stream_pictures = pictures_enabled();
    const auto kept = read_kept();
    load_game(kept);
    play_on("After the load");
    pass_wall(kept);
    climb_stairs();
    lose();
    continue_game(kept);
    play_on("After the continue");
    // The encounter that this run spent after the save starts over.
    climb_stairs();
    if (pictures_enabled()) {
        check_screen_pictures();
    }
    stream_pictures = streaming;
}

// While this session plays, another one saves a newer game in the slot, and the
// name stays the same. Continue must end on the game's own failure screen. From
// there the player comes to the main menu and loads the newer game.
void check_stale_continue()
{
    auto kept = read_kept();
    load_game(kept);
    const auto revision = game_revision();
    const int newer = kept.money + 111;
    save_in_another_session(newer);
    assert(game_revision() == revision + 1);
    assert(saved_game.money == kept.money);
    climb_stairs();
    lose();
    wait_question();
    kept.play_time = system_save.slot_play_times[0];
    take_continue();

    // The screen waits for A in the game's own task.
    step_until("end of play", [] { return game_mode != MODE_PLAY; });
    for (int turn = 0; turn < 120; ++turn) {
        device_step({});
        assert(game_mode == MODE_PLAY_END && !game_restarting &&
               !task_state(MAP_TASK));
    }
    spoil_image_bank();
    unsigned turns = 0;
    for (device_step(button(a)); !game_restarting; device_step({})) {
        assert(++turns < 40);
    }
    check_restarted(MODE_PLAY_END, 0);
    assert(games() == 1 && game_revision() == revision + 1);

    assert(save_summaries[0].money == newer);
    kept.money = newer;
    load_game(kept);
    play_on("After the newer save's load");
    assert(game_revision() == revision + 1);
    std::printf("Revision %lld was refused to a session that had listed %lld, "
                "and loaded from the list\n",
                (long long)revision + 1, (long long)revision);
}

void check_refused_save()
{
    const auto kept = read_kept();
    load_game(kept);
    const auto revision = game_revision();
    const bool spoke = open_save_screen();
    assert(!spoke); // it spoke before the save, and that stays spent
    press(a);
    read_message(SAVES_ASK_SAVE_OVER_TEXT_ID);
    {
        const HeldFile held;
        press(a);
        read_message(SAVES_SAVE_FAILED_TEXT_ID);
    }
    assert(!saves_made && system_save.save_order.count == 1);
    assert(games() == 1 && game_revision() == revision);
    press(a);
    step_until("end of the message", [] { return !saves_message.id; });
    leave_save_screen();
    play_on("After the refused save");
    assert(games() == 1 && game_revision() == revision);
    std::printf("The refused write left revision %lld\n", (long long)revision);
}

// The refused write left the first save, and that is what this process loads.
// Nothing holds the file now, so the same statue saves over it.
void check_save_over()
{
    const auto old = read_kept();
    load_game(old);
    const auto revision = game_revision();
    const auto before = observe();
    assert(!open_save_screen());
    const auto kept = keep(before);
    assert(kept.play_time > old.play_time);
    press(a);
    read_message(SAVES_ASK_SAVE_OVER_TEXT_ID);
    assert(game_revision() == revision);
    press(a);
    step_until("saved message",
               [] { return saves_message.id == SAVES_SAVED_OVER_TEXT_ID; });
    assert(saves_made == 1 && !saved_game.save_slot);
    assert(system_save.save_order.count == 1);
    assert(games() == 1 && game_revision() == revision + 1);
    step_until("end of the message", [] { return !saves_message.id; });
    leave_save_screen();
    play_on("After saving over");
    std::printf("Saved over revision %lld, %u steps later\n",
                (long long)revision, kept.play_time - old.play_time);
}
