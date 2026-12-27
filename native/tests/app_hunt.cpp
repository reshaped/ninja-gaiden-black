// Look for stops. A pad that presses at random plays the app's own session,
// with every picture drawn and the sound mixed, and no window. The same words
// give the same run, so a stop can be repeated. A script of pad samples can go
// first or stand alone. README.md says how to use it.
#include "app_hunt.h"
#include "app/console.h"
#include "app/disc_folder.h"
#include "app/session.h"
#include "app/teardown.h"
#include "app/watch.h"
#include "archive_device.h"
#include "fiber.h"
#include "game_clock.h"
#include "mac/window.h"
#include "profile.h"
#include "refusal_name.h"
#include "sound/output_queue.h"
#include "stop.h"
#include "app/picture.h"
#include "app/utility_drive.h"
#include "camera/view.h"
#include "character/defeat.h"
#include "character/info.h"
#include "character/move.h"
#include "character/state.h"
#include "frame/frame.h"
#include "file/address.h"
#include "file/install.h"
#include "file/root.h"
#include "flash_step/flash_step.h"
#include "game/chapter.h"
#include "game/mode.h"
#include "game/pads.h"
#include "game/play.h"
#include "item/inventory.h"
#include "item/table.h"
#include "map/data.h"
#include "map/link.h"
#include "map/map.h"
#include "map/play.h"
#include "map/request.h"
#include "math/vector.h"
#include "menu/banner.h"
#include "menu/install_screen.h"
#include "menu/level.h"
#include "menu/request.h"
#include "movie/movie.h"
#include "movie/player.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "scene/scene.h"
#include "screen/screen.h"
#include "screen/shade.h"
#include "screen/tint.h"
#include "stage/stage.h"
#include "system/main.h"
#include "system/task.h"
#include "ui/chapter_screen.h"
#include "ui/text_box.h"
#include "unit/unit.h"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cassert>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <malloc/malloc.h>
#include <map>
#include <pthread.h>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <unistd.h>
#include <vector>

extern void protect_unused_devices();
extern void trace_turn();
extern int map_request_whole;
extern int install_ready_step;

namespace
{
using Clock = std::chrono::steady_clock;

// The words of the command line, each a name and a value.
std::map<std::string, std::string> words;
long number(const char *name, long otherwise)
{
    const auto at = words.find(name);
    return at == words.end() ? otherwise : std::stol(at->second);
}
std::string word(const char *name)
{
    const auto at = words.find(name);
    return at == words.end() ? "" : at->second;
}

int turn;
std::atomic<int64_t> turn_began;
std::map<std::string, unsigned> visits;
// Where the presses for Flash Step came, and why some did nothing.
std::map<std::string, unsigned> steps_tried, steps_kept;
FILE *pad_log;

enum Analog { A, B, X, Y, BLACK, WHITE, LEFT, RIGHT };
const char *const analog_names[] = {"A", "B", "X", "Y", "BK", "WH", "LT", "RT"};
struct Digital {
    const char *name;
    unsigned short bit;
};
constexpr Digital digital_names[] = {{"U", XINPUT_GAMEPAD_DPAD_UP},
                                     {"D", XINPUT_GAMEPAD_DPAD_DOWN},
                                     {"L", XINPUT_GAMEPAD_DPAD_LEFT},
                                     {"R", XINPUT_GAMEPAD_DPAD_RIGHT},
                                     {"S", XINPUT_GAMEPAD_START},
                                     {"K", XINPUT_GAMEPAD_BACK},
                                     {"LC", 0x40},
                                     {"RC", 0x80},
                                     {"FS", ngb::mac::flash_step_button}};

std::string pad_text(const XINPUT_GAMEPAD &pad)
{
    std::string text;
    const auto add = [&](const std::string &part) {
        text += text.empty() ? part : " " + part;
    };
    for (const auto &[name, bit] : digital_names) {
        if (pad.wButtons & bit) {
            add(name);
        }
    }
    for (int i = 0; i < 8; ++i) {
        if (pad.bAnalogButtons[i]) {
            add(analog_names[i]);
        }
    }
    const auto stick = [&](const char *name, int x, int y) {
        if (x || y) {
            add(name + std::to_string(x) + "," + std::to_string(y));
        }
    };
    stick("l", pad.sThumbLX, pad.sThumbLY);
    stick("r", pad.sThumbRX, pad.sThumbRY);
    return text.empty() ? "-" : text;
}

void pad_word(XINPUT_GAMEPAD &pad, const std::string &name)
{
    for (const auto &[known, bit] : digital_names) {
        if (name == known) {
            pad.wButtons |= bit;
            return;
        }
    }
    for (int i = 0; i < 8; ++i) {
        if (name == analog_names[i]) {
            pad.bAnalogButtons[i] = 255;
            return;
        }
    }
    int x = 0, y = 0;
    if (std::sscanf(name.c_str() + 1, "%d,%d", &x, &y) == 2) {
        (name[0] == 'l' ? pad.sThumbLX : pad.sThumbRX) = short(x);
        (name[0] == 'l' ? pad.sThumbLY : pad.sThumbRY) = short(y);
    } else if (name != "-") {
        throw std::invalid_argument("no such word: " + name);
    }
}

bool menu_settled()
{
    const auto &menus = menu_levels;
    return task_state(TASK_MENUS) && menus.current >= 0 &&
           menus.current < MENU_LEVELS && !menus.levels[0].flags &&
           !menus.levels[menus.current].flags;
}

bool in_play()
{
    return (game_mode_running == MODE_PLAY ||
            game_mode_running == MODE_MISSION_PLAY) &&
           map_state == MAP_STATE_RUNNING;
}

// Whether the player can be steered now.
bool in_control()
{
    return in_play() && player_control && !world_paused &&
           !task_state(TASK_MENUS) && scene_current == SCENE_NONE &&
           !movie_running;
}

// Where the player is, for the counts at the end.
std::string step_place()
{
    if (movie_running) {
        return "in a movie";
    }
    if (scene_current != SCENE_NONE) {
        return "in a scene";
    }
    if (!in_play()) {
        return "outside of play";
    }
    const auto &player = units[0];
    if (player.family != UNIT_CHARACTER || player.record >= CHARACTERS) {
        return "without a player";
    }
    if (character_states[player.record].defeat != DEFEAT_NONE) {
        return "defeated";
    }
    if (!in_control()) {
        return "without control";
    }
    static const char *const classes[] = {
        "on the ground", "in the air",   "held by a pole, a wire or an edge",
        "at rest",       "on the water", "under water"};
    return player.move_class < std::size(classes) ? classes[player.move_class]
                                                  : "in another class";
}

struct Condition {
    const char *name;
    bool (*holds)();
};
const Condition conditions[] = {
    {"title",
     [] {
         return game_mode == MODE_ATTRACT &&
                menu_banner.title.mode == TITLE_ENTERING &&
                menu_banner.title.steps >=
                    title_screen_rise_steps + title_screen_enter_steps;
     }},
    {"main",
     [] {
         static int since;
         const bool now =
             game_mode_running == MODE_MAIN_MENU && task_state(TASK_MENUS);
         since = now ? since + 1 : 0;
         return since > 40;
     }},
    {"play", [] { return in_control(); }},
    {"menu", [] { return menu_settled(); }},
    {"menus", [] { return task_state(TASK_MENUS) != 0; }},
    {"nomenus", [] { return !task_state(TASK_MENUS); }},
    {"movie", [] { return movie_running != 0; }},
    {"nomovie", [] { return !movie_running; }},
    {"scene", [] { return scene_current != SCENE_NONE; }},
    {"noscene", [] { return scene_current == SCENE_NONE; }},
    {"install", [] { return install_screen_state != INSTALL_SCREEN_OFF; }},
    {"chapter", [] { return chapter_screen_state == CHAPTER_SCREEN_WAITING; }},
    {"text", [] { return text_boxes[MAIN_BOX].open != 0; }},
    {"over", [] { return map_state == MAP_STATE_OVER; }},
    {"demo",
     [] {
         return game_mode_running == MODE_ATTRACT &&
                scene_current != SCENE_NONE;
     }},
};

// Where the game is, for the list of what a run has visited.
std::string place()
{
    char text[160];
    int at = std::snprintf(text, sizeof text, "mode %u", game_mode_running);
    const auto add = [&](const char *form, auto... values) {
        at += std::snprintf(text + at, sizeof text - at, form, values..., 0);
    };
    if (task_state(TASK_MENUS)) {
        const auto &level = menu_levels.levels;
        add(" menu %d page %u/%u state %u", menu_task_request, level[0].page,
            menu_levels.current == 1 ? level[1].page : 0,
            menu_levels.current == 1 ? level[1].state : level[0].state);
    }
    if (movie_running) {
        add(" movie %d", movie_playing_index);
    }
    if (scene_current != SCENE_NONE && scene_state != SCENE_IDLE) {
        add(" scene %u", scene_current);
    }
    if (install_screen_state != INSTALL_SCREEN_OFF) {
        add(" install %u", install_screen_state);
    }
    if (chapter_screen_state) {
        add(" chapter screen %u", chapter_screen_state);
    }
    if (map_state) {
        add(" map %u state %x", map_current, map_state);
        if (player_stage_index < STAGES && stages[player_stage_index].used) {
            add(" stage %u", stages[player_stage_index].id);
        }
    }
    if (text_boxes[MAIN_BOX].open) {
        add(" text");
    }
    return text;
}

XINPUT_GAMEPAD tilt(float x, float z, float length)
{
    XINPUT_GAMEPAD pad{};
    const auto *view = camera_matrices.view.m;
    const float heading =
        std::atan2(x - units[0].position[0], z - units[0].position[2]) -
        std::atan2(view[2], view[10]);
    pad.sThumbLY = short(32000 * length * std::cos(heading));
    pad.sThumbLX = short(-32000 * length * std::sin(heading));
    return pad;
}

class Pads
{
    std::mt19937 random;
    XINPUT_GAMEPAD held{};
    int left = 0;
    bool rest = false;
    const Unit *goal = nullptr;
    int goal_left = 0;
    // What to press next, and for how many turns.
    std::deque<std::pair<XINPUT_GAMEPAD, int>> planned;

    int below(int most)
    {
        return int(random() % unsigned(most));
    }
    bool chance(int percent)
    {
        return below(100) < percent;
    }
    void press(XINPUT_GAMEPAD &pad, int index)
    {
        if (index < 8) {
            pad.bAnalogButtons[index] = 255;
        } else {
            pad.wButtons |= digital_names[index - 8].bit;
        }
    }
    int pick(std::initializer_list<int> weights)
    {
        int total = 0;
        for (int weight : weights) {
            total += weight;
        }
        int at = below(total), index = 0;
        for (int weight : weights) {
            if ((at -= weight) < 0) {
                break;
            }
            ++index;
        }
        return index;
    }
    void stick(XINPUT_GAMEPAD &pad, bool right)
    {
        const float turned = float(below(16)) * 3.14159265F / 8;
        (right ? pad.sThumbRX : pad.sThumbLX) = short(32000 * std::cos(turned));
        (right ? pad.sThumbRY : pad.sThumbLY) = short(32000 * std::sin(turned));
    }
    // Flash Step's own button, once or a few times in a row. Sometimes another
    // button follows while he may still be away.
    void plan_step()
    {
        XINPUT_GAMEPAD aim{};
        if (chance(60)) {
            stick(aim, false);
        }
        const auto plan = [&](int button, int turns) {
            auto pad = aim;
            if (button >= 0) {
                press(pad, button);
            }
            planned.emplace_back(pad, turns);
        };
        if (chance(35)) {
            plan(A, 3);
            plan(-1, 2 + below(14));
        }
        for (int more = chance(40) ? 1 + below(6) : 0; more >= 0; --more) {
            aim.wButtons |= ngb::mac::flash_step_button;
            plan(-1, 1 + below(4));
            aim.wButtons &= ~ngb::mac::flash_step_button;
            plan(-1, 1 + below(8));
        }
        if (chance(30)) {
            plan(-1, 1 + below(16));
            plan(pick({20, 0, 20, 20, 0, 0, 5, 5, 0, 0, 0, 0, 30, 10}), 2);
        }
        plan(-1, 1 + below(24));
        ++steps_tried[step_place()];
    }
    void choose_menu()
    {
        //               A  B  X  Y  BK WH LT RT U   D   L   R   S  K  LC RC
        press(held,
              pick({30, 9, 5, 5, 2, 2, 3, 3, 12, 16, 10, 12, 3, 2, 1, 1}));
        if (chance(4)) {
            press(held, below(16));
        }
        left = 1 + (chance(20) ? below(30) : below(3));
    }
    void choose_play()
    {
        const long menus = number("menus", 6);
        if (chance(int(menus))) {
            press(held, chance(65) ? 12 : 13);
            left = 2;
            return;
        }
        const int kind = below(100);
        if (goal_left <= 0 && kind < 25) {
            goal = &units[1 + below(UNITS - 1)];
            goal_left = goal->family == UNIT_NO_FAMILY ? 0 : 6;
        }
        if (goal_left > 0 && goal->family != UNIT_NO_FAMILY) {
            --goal_left;
            held = tilt(goal->position[0], goal->position[2], 1);
            if (goal_left < 3) {
                press(held, chance(70) ? X : Y);
            }
            left = goal_left < 3 ? 3 : 10 + below(30);
            return;
        }
        if (chance(80)) {
            stick(held, false);
        }
        if (chance(10)) {
            stick(held, true);
        }
        if (chance(75)) {
            press(held,
                  pick({20, 8, 25, 18, 1, 2, 14, 2, 1, 1, 1, 1, 0, 0, 1, 1}));
        }
        if (chance(15)) {
            press(held, pick({20, 20, 20, 20, 2, 2, 20, 5}));
        }
        left = chance(25) ? 20 + below(60) : 3 + below(14);
    }
    void choose_wait()
    {
        press(held, below(16));
        if (chance(30)) {
            press(held, below(16));
        }
        if (chance(20)) {
            stick(held, chance(50));
        }
        left = 1 + below(12);
    }

  public:
    explicit Pads(unsigned seed) : random(seed)
    {
    }
    XINPUT_GAMEPAD next()
    {
        if (left-- > 0) {
            return held;
        }
        if (planned.empty() && !task_state(TASK_MENUS) && number("flash", 0) &&
            chance(int(number("flash", 0)))) {
            plan_step();
        }
        if (!planned.empty()) {
            std::tie(held, left) = planned.front();
            planned.pop_front();
            --left;
            return held;
        }
        held = {};
        rest = !rest;
        const bool menus = task_state(TASK_MENUS) || !in_play();
        if (rest && (menus || chance(50))) {
            left = chance(80) ? below(menus ? 5 : 8) : below(40);
            return held;
        }
        if (in_control()) {
            choose_play();
        } else if (task_state(TASK_MENUS)) {
            choose_menu();
        } else {
            choose_wait();
        }
        --left;
        return held;
    }
};

std::string shot_wanted;
bool drawing;

// The samples of a script, one line each: how many turns, then what is down.
// "until NAME MOST" waits for a condition, "tap WORDS until NAME MOST" presses
// and lets go until it holds, "random TURNS" lets the pad press at random.
// "control TURNS WORDS" counts only the turns in which the player has control.
// "item ID COUNT" is synthetic. A line that does not come true ends the run.
class Script
{
    std::vector<std::vector<std::string>> lines;
    size_t at = 0;
    int spent = 0;
    bool steered = false;

    static bool holds(const std::string &name)
    {
        for (const auto &condition : conditions) {
            if (name == condition.name) {
                return condition.holds();
            }
        }
        throw std::invalid_argument("no such condition: " + name);
    }

  public:
    explicit Script(const std::string &path)
    {
        std::ifstream file(path);
        if (!file) {
            throw std::invalid_argument("no script " + path);
        }
        for (std::string line; std::getline(file, line);) {
            std::istringstream in(line.substr(0, line.find('#')));
            std::vector<std::string> parts;
            for (std::string part; in >> part;) {
                parts.push_back(part);
            }
            if (!parts.empty()) {
                lines.push_back(parts);
            }
        }
    }
    // False once the script is over.
    bool next(XINPUT_GAMEPAD &pad, Pads &pads)
    {
        while (at < lines.size()) {
            const auto &line = lines[at];
            const auto done = [&] {
                ++at;
                spent = 0;
            };
            if (line[0] == "item") {
                inventory_add(static_cast<unsigned short>(std::stoi(line[1])),
                              std::stoi(line[2]));
                done();
                continue;
            }
            if (line[0] == "control") {
                spent += std::exchange(steered, false) && player_control;
                if (spent >= std::stoi(line[1])) {
                    done();
                    continue;
                }
                steered = player_control != 0;
                for (size_t i = 2; steered && i < line.size(); ++i) {
                    pad_word(pad, line[i]);
                }
                return true;
            }
            if (line[0] == "end") {
                play_request = std::stoi(line[1]);
                done();
                continue;
            }
            if (line[0] == "mode") {
                game_mode = std::stoi(line[1]);
                done();
                continue;
            }
            if (line[0] == "whole") {
                map_request_whole = std::stoi(line[1]);
                done();
                continue;
            }
            if (line[0] == "request") {
                map_request = std::stoi(line[1]);
                map_request_value = std::stoi(line[2]);
                done();
                continue;
            }
            if (line[0] == "shot") {
                drawing = true;
                if (spent++ < 12) {
                    for (size_t i = 2; i < line.size(); ++i) {
                        pad_word(pad, line[i]);
                    }
                    if (spent == 12) {
                        shot_wanted = line[1];
                    }
                    return true;
                }
                drawing = false;
                done();
                continue;
            }
            if (line[0] == "say") {
                std::printf("%d: %s, %s\n", turn, line[1].c_str(),
                            place().c_str());
                done();
                continue;
            }
            const auto until =
                std::find(line.begin(), line.end(), std::string("until"));
            if (until != line.end()) {
                if (holds(until[1])) {
                    done();
                    continue;
                }
                if (spent++ >= std::stoi(until[2])) {
                    std::printf("%d: script line %zu, no %s. %s\n", turn,
                                at + 1, until[1].c_str(), place().c_str());
                    std::fflush(stdout);
                    throw std::runtime_error("the script found no " + until[1]);
                }
                if (spent % 16 < 3) {
                    for (auto part = line.begin() + 1; part < until; ++part) {
                        pad_word(pad, *part);
                    }
                }
                return true;
            }
            const bool any = line[0] == "random";
            const int turns = std::stoi(line[any ? 1 : 0]);
            if (spent++ >= turns) {
                done();
                continue;
            }
            if (any) {
                pad = pads.next();
            } else {
                for (size_t i = 1; i < line.size(); ++i) {
                    pad_word(pad, line[i]);
                }
            }
            return true;
        }
        return false;
    }
};

// Synthetic. Begin play on another map, over the one that play_begin asks for.
void write_start()
{
    static const std::string start = word("start");
    unsigned chapter_wanted, map, stage;
    if (start.empty() || game_mode != MODE_PLAY ||
        tasks[MAP_TASK].function != map_task || map_state != MAP_STATE_NONE ||
        map_current != MAP_NONE || map_next != MAP_YASIKI_00 ||
        map_next_stage != STAGE_ID_NONE ||
        std::sscanf(start.c_str(), "%u-%u-%u", &chapter_wanted, &map, &stage) !=
            3) {
        return;
    }
    chapter = static_cast<unsigned char>(chapter_wanted);
    chapter_current = chapter_current_of(chapter);
    watched_changed[WATCHED_CHAPTER] = 1;
    watched_changed[WATCHED_CHAPTER_CURRENT] = 1;
    map_next = static_cast<unsigned short>(map);
    map_next_stage = static_cast<unsigned short>(stage);
    std::printf("%d: SYNTHETIC start, chapter %u, map %u, stage %u\n", turn,
                chapter_wanted, map, stage);
}

// Whether the player can come to hold an item. Weapons that only others use
// have no motions for the player.
bool for_player(const Item &item, int id)
{
    switch (item.inventory_list) {
    case INVENTORY_LIST_SLOT_0:
        return data_item_motion_file(static_cast<unsigned short>(id)) !=
               FILE_KEY_NONE;
    case INVENTORY_LIST_SLOT_1:
    case INVENTORY_LIST_SLOT_2:
    case INVENTORY_LIST_SLOT_7:
    case INVENTORY_LIST_USABLE:
        return true;
    }
    return item.category == ITEM_CATEGORY_WORD_LIST ||
           item.category == ITEM_CATEGORY_DESCRIBED;
}

// Synthetic. Give the player one of each item that the inventory can list, or
// only the one that the word names.
void give_items()
{
    static bool given;
    if (given || (!number("items", 0) && word("give").empty()) ||
        !in_control()) {
        return;
    }
    given = true;
    unsigned added = 0;
    for (int id = 0; id < item_count; ++id) {
        const auto *item = item_at(id);
        if (!item || inventory_find(static_cast<unsigned short>(id)) >= 0) {
            continue;
        }
        if (const long only = number("give", id); only != id) {
            continue;
        }
        if (for_player(*item, id) || !word("give").empty() ||
            (number("items", 0) == 2 &&
             item->inventory_list == INVENTORY_LIST_SLOT_0)) {
            added += inventory_add(static_cast<unsigned short>(id), 1) != 0;
            std::printf("%d: item %d in list %d, motions %d\n", turn, id,
                        item->inventory_list,
                        data_item_motion_file(static_cast<unsigned short>(id)));
        }
    }
    std::printf("%d: SYNTHETIC, %u items given\n", turn, added);
}

// Say what the player has in hand, so that a stop names it.
void say_slots()
{
    static unsigned short held[CHARACTER_SLOTS];
    if (!in_play() || units[0].family != UNIT_CHARACTER) {
        return;
    }
    const auto &now = character_infos[units[0].record].slot_items;
    if (std::memcmp(held, now, sizeof held)) {
        std::memcpy(held, now, sizeof held);
        std::printf("%d: slots", turn);
        for (const auto item : held) {
            std::printf(" %d", item == ITEM_NONE ? -1 : item);
        }
        std::puts("");
        std::fflush(stdout);
    }
}

// Say which tints lie over the screen, and whether a shade flashes with them.
void say_tints()
{
    static int before;
    int now = 0;
    for (int i = 0; i < SCREEN_TINTS; ++i) {
        now |= (screen_tints[i].steps_left != 0) << i;
    }
    if (!(screen_flags & SCREEN_TINTED)) {
        now = 0;
    }
    now |= (screen_shade.tracks.count != 0) << SCREEN_TINTS;
    if (now != before) {
        before = now;
        std::printf("%d: tints %x, steps left %d %d %d, %s\n", turn, now,
                    screen_tints[0].steps_left, screen_tints[1].steps_left,
                    screen_tints[2].steps_left, place().c_str());
        std::fflush(stdout);
    }
}

void count_steps()
{
    static unsigned refused, interrupted;
    const auto &steps = ngb::flash::counts();
    const std::string why = refusal_name(steps.why);
    if (std::exchange(refused, steps.refused) != steps.refused) {
        ++steps_kept["refused, " + why];
    }
    if (std::exchange(interrupted, steps.interrupted) != steps.interrupted) {
        ++steps_kept["interrupted, " + why];
    }
}

// Count how often the player came to a wall, to water and so on.
void count_places()
{
    static std::string before;
    if (in_control()) {
        const auto now = step_place();
        if (now != before) {
            ++visits["player " + now];
            before = now;
        }
    }
}

void end_of_turn(const DeviceCalls &)
{
    count_places();
    if (number("flash", 0)) {
        count_steps();
    }
    if (number("tints", 0)) {
        say_tints();
    }
    say_slots();
    write_start();
    give_items();
    trace_turn();
}

// Stop the game's thread where it is once a turn takes too long.
void watch_turns()
{
    std::thread([] {
        for (;;) {
            sleep(1);
            const int64_t began = turn_began;
            const auto now = Clock::now().time_since_epoch().count();
            if (began &&
                now - began > int64_t(number("hang", 40)) * 1000000000) {
                std::fprintf(stderr, "HANG: turn %d has taken too long\n",
                             turn);
                pthread_kill(ngb::game_thread(), SIGABRT);
                return;
            }
        }
    }).detach();
}

void say_memory(double milliseconds)
{
    malloc_statistics_t use{};
    malloc_zone_statistics(nullptr, &use);
    std::printf("%d: memory %u blocks %zu bytes, %.2f ms a turn, %s\n", turn,
                use.blocks_in_use, use.size_in_use, milliseconds,
                place().c_str());
    std::fflush(stdout);
}

// A way to draw the pictures, and how long the GPU took for each.
struct Look {
    std::string name;
    std::unique_ptr<HuntPictures> pictures;
    std::vector<double> times{};
    unsigned lines = 0;
};

// "original", "sharp", or a sharp look with an anisotropy, a number of samples
// and perhaps a number of lines, like "a8s4h2160". That one has finer textures
// only with an "f" at the end. "steady" is the sharp one with fewer pixels
// where the GPU is late, as in the app.
ngb::RenderQuality look_quality(const std::string &name)
{
    if (name == "original") {
        return {};
    }
    auto quality = ngb::sharp_quality();
    quality.steady = name == "steady";
    quality.display = {unsigned(number("width", 3024)),
                       unsigned(number("height", 1964))};
    if (name != "sharp" && name != "steady") {
        unsigned lines = 0;
        quality.fine_textures = name.back() == 'f';
        if (std::sscanf(name.c_str(), "a%us%uh%u", &quality.anisotropy,
                        &quality.samples, &lines) == 3) {
            quality.display = {4 * lines, lines};
        }
    }
    return quality;
}

void run(std::vector<Look> &looks)
{
    auto &pictures = *looks[0].pictures;
    Pads pads(unsigned(number("seed", 1)));
    std::optional<Script> script;
    if (!word("script").empty()) {
        script.emplace(word("script"));
    }
    const long turns = number("turns", 3000);
    const bool draws = stream_pictures;
    const long first_drawn = number("draw", 0);
    const long look = stream_pictures ? number("look", 30) : 0;
    const long stays = number("stays", 1200);
    const long memory = number("memory", 5000);
    const auto shots = word("shots");
    const long shot_every = number("every", 600);
    // These turns as a window of this size shows them.
    std::set<long> kept;
    std::istringstream listed(word("at"));
    for (std::string part; std::getline(listed, part, ',');) {
        long from = 0, to = 0;
        if (std::sscanf(part.c_str(), "%ld-%ld", &from, &to) < 2) {
            to = from;
        }
        for (; from <= to; ++from) {
            kept.insert(from);
        }
    }
    std::array<unsigned, 4> part{};
    std::sscanf(word("part").c_str(), "%u,%u,%u,%u", &part[0], &part[1],
                &part[2], &part[3]);
    // The same for a picture that a script names.
    const auto keep = [&](const std::string &name) {
        for (const auto &each : looks) {
            const auto path = shots + "/" + each.name + "-" + name + ".png";
            if (part[2]) {
                each.pictures->write_part(path.c_str(), part[0], part[1],
                                          part[2], part[3]);
            } else {
                each.pictures->write_shown(path.c_str(),
                                           unsigned(number("width", 3024)),
                                           unsigned(number("height", 1964)));
            }
        }
    };
    const bool sparse = number("sparse", 0) != 0;
    const bool unplugs = number("unplug", 0) != 0;
    std::mt19937 pulls(unsigned(number("seed", 1)));
    ngb::mac::PortSample port;
    XINPUT_GAMEPAD last{};
    std::string at;
    int same = 0, plain = 0, still = 0;
    long line = 0;
    auto lap = Clock::now();
    for (turn = 0;; ++turn) {
        XINPUT_GAMEPAD pad{};
        if (script && !script->next(pad, pads)) {
            script.reset();
            if (!number("after", 0)) {
                break;
            }
        }
        if (!script) {
            if (turn >= turns) {
                break;
            }
            pad = pads.next();
        }
        if (std::memcmp(&pad, &last, sizeof pad)) {
            line = std::ftell(pad_log);
            same = 0;
            last = pad;
        }
        // Write the line again each turn, so that a stop leaves it whole.
        std::fseek(pad_log, line, SEEK_SET);
        std::fprintf(pad_log, "%d %s\n", ++same, pad_text(last).c_str());
        std::fflush(pad_log);
        port.pad = std::bit_cast<ngb::mac::RawPad>(pad);
        if (unplugs && !script && pulls() % 900 == 0) {
            port.connected = !port.connected;
            port.losses += !port.connected;
        } else if (!port.connected && pulls() % 90 == 0) {
            port.connected = true;
        }
        if (!port.connected) {
            port.pad = {};
        }
        stream_pictures = sparse ? drawing : draws && turn >= first_drawn;
        turn_began = Clock::now().time_since_epoch().count();
        port_step({[&] { return port; }, nullptr});
        turn_began = 0;
        if (game_left()) {
            std::printf("%d: the game left for another program\n", turn);
            break;
        }
        if (const auto now = place(); now != at) {
            at = now;
            still = 0;
            if (!visits[at]++ || number("verbose", 0)) {
                std::printf("%d: %s\n", turn, at.c_str());
                std::fflush(stdout);
            }
        }
        if (++still == 7200) {
            std::printf("%d: STILL for %d turns, %s\n", turn, still,
                        at.c_str());
        }
        if (look && turn >= first_drawn && turn % look == 0) {
            const auto levels = pictures.levels();
            const bool blank = levels.high < 12 || levels.low > 243;
            plain = blank ? plain + int(look) : 0;
            if (plain >= stays && plain < stays + look) {
                std::printf("%d: PLAIN picture for %d turns, %d to %d, %s\n",
                            turn, plain, levels.low, levels.high, at.c_str());
                std::fflush(stdout);
            }
        }
        if (!shot_wanted.empty()) {
            keep(std::exchange(shot_wanted, {}));
        }
        if (!shots.empty() && shot_every && turn % shot_every == 0) {
            pictures.write(
                (shots + "/" + std::to_string(turn) + ".png").c_str());
        }
        if (kept.contains(turn)) {
            keep(std::to_string(turn));
        }
        if (turn % memory == memory - 1) {
            const auto now = Clock::now();
            say_memory(
                std::chrono::duration<double, std::milli>(now - lap).count() /
                double(memory));
            lap = now;
        }
    }
    for (const auto &each : looks) {
        std::ofstream out(word("saves") + "." + each.name + ".times");
        for (const double time : each.times) {
            out << time << '\n';
        }
    }
}

int play(const ngb::content::Disc &disc, ngb::mac::Window &window)
{
    protect_unused_devices();
    console_widescreen = number("wide", 1) != 0;
    if (number("flash", 0)) {
        ngb::flash::turn_on();
    }
    std::strcpy(game_root, "d:\\");
    std::optional<ngb::ReadPace> pace;
    if (number("polls", 2) >= 0) {
        pace = ngb::ReadPace{unsigned(number("polls", 2)), {}};
        if (number("polls", 2) > 2) {
            pace->seed = unsigned(number("pace", number("seed", 1)));
        }
    }
    const ngb::ArchiveDevice mounted(disc, pace);
    const ngb::Profile saves(word("saves").c_str());
    std::vector<Look> looks;
    std::istringstream listed(word("looks").empty() ? "original"
                                                    : word("looks"));
    for (std::string name; std::getline(listed, name, ',');) {
        looks.push_back({name, std::make_unique<HuntPictures>(
                                   NGB_SHADER_DIRECTORY, look_quality(name))});
    }
    const bool timed = number("times", 0) != 0;
    size_t first = 0;
    uint64_t tick = 0;
    show_picture = [&](std::shared_ptr<const ngb::frame::Frame> frame) {
        if (number("window", 0)) {
            window.submit(frame, ++tick);
        }
        // Each look takes its turn to be first, so that they share the load of
        // the machine.
        ++first;
        for (size_t i = 0; i < looks.size(); ++i) {
            auto &look = looks[(first + i) % looks.size()];
            look.pictures->draw(*frame);
            if (const auto lines = look.pictures->lines();
                lines != std::exchange(look.lines, lines)) {
                std::printf("%d: %s has %u lines\n", turn, look.name.c_str(),
                            lines);
            }
            if (timed) {
                look.times.push_back(look.pictures->drawing_time());
            }
        }
    };
    stream_pictures = number("pictures", 1) != 0;
    session_watch.turn = end_of_turn;
    connect_display();
    boot_game();
    if (number("fast-copy", 0)) {
        play_copy();
    }
    {
        ngb::sound::OutputQueue speaker;
        const Heard heard(&speaker);
        run(looks);
    }
    std::printf("%d: leaving, %s\n", turn, place().c_str());
    std::fflush(stdout);
    release_game();
    stream_pictures = false;
    show_picture = nullptr;
    if (number("flash", 0)) {
        const auto &steps = ngb::flash::counts();
        std::printf("Flash Step: %u left, %u returned, %u interrupted, %u "
                    "refused\n",
                    steps.left, steps.returned, steps.interrupted,
                    steps.refused);
        for (const auto &counts : {steps_tried, steps_kept}) {
            for (const auto &[what, count] : counts) {
                std::printf("Flash Step: %u %s\n", count, what.c_str());
            }
        }
    }
    for (const auto &[at, count] : visits) {
        std::printf("visit %u %s\n", count, at.c_str());
    }
    std::puts("ENDED WELL");
    std::fflush(stdout);
    return 0;
}
} // namespace

int main(int argc, char **argv)
{
    if (argc < 3) {
        return 2;
    }
    for (int i = 2; i < argc; ++i) {
        const std::string text = argv[i];
        const auto split = text.find('=');
        if (split == std::string::npos) {
            return 2;
        }
        words[text.substr(0, split)] = text.substr(split + 1);
    }
    if (word("saves").empty()) {
        return 2;
    }
    ngb::report_stops();
    ngb::supply_game_clock(number("clock", 1127174400));
    pad_log = std::fopen((word("saves") + ".pad").c_str(), "w");
    watch_turns();
    return ngb::mac::run_unshown(
        NGB_SHADER_DIRECTORY, [&](ngb::mac::Window &window) {
            return play(ngb::app::open_disc(argv[1]), window);
        });
}
