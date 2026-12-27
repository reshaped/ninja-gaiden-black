// Synthetic starts, one map at one entry stage. The test chooses the
// difficulty, chapter, map, stage and place, all from the game's own tables.
// Such a run is not play, not a route and not progress through the campaign.
//
// The title, the menus and New Game run first, from the controller. Once
// play_begin has reset play, the test writes the start over the one that New
// Game chose, and map_change takes it from there. The test also writes what the
// menus of a new profile do not offer: the difficulty, and the seen flags that
// let Start skip a scene or a movie. The saved game stays that of a new game.
// For a place that is not an entrance, the test moves the player's start in the
// loaded map file before the game reads it.
#include "content_placements.h"
#include "disc_files.h"
#include "content/disc.h"
#include "content/map.h"
#include "content/pack.h"
#include "disc_input.h"
#include "disc_read.h"
#include "disc_starts.h"
#include "event/action_codes.h"
#include "event/event.h"
#include "file/block.h"
#include "file/loaded.h"
#include "file/pointer_word.h"
#include "file/rows.h"
#include "game/chapter.h"
#include "game/data_file.h"
#include "game/mode.h"
#include "game/pad_control.h"
#include "game/play.h"
#include "game/world.h"
#include "input/pad.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/link.h"
#include "map/map.h"
#include "map/ids.h"
#include "map/placement.h"
#include "map/play.h"
#include "map/room.h"
#include "math/matrix_stack.h"
#include "menu/install_screen.h"
#include "movie/movie.h"
#include "movie/player.h"
#include "object/state.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "save/watched_totals.h"
#include "scene/list.h"
#include "scene/scene.h"
#include "stage/dispatch.h"
#include "stage/piece.h"
#include "stage/stage.h"
#include "system/task.h"
#include "ui/chapter_screen.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <charconv>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cxxabi.h>
#include <dlfcn.h>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <vector>
#include <sys/ucontext.h>

extern int install_ready_step;
extern StageHandlers stage_handlers[STAGE_IDS];
extern void stage_handlers_fill();
extern int stage_id_handler_none(StageMessage *);
extern int stage_handler_none(Stage *, StageMessage *);
extern int stage_file_handler_none(ModelFile *, StageMessage *);
extern int stage_handler_one(Stage *, StageMessage *);

namespace
{
// Where the player starts: at an entrance of the map, by its number, or
// MAP_NONE for a link that names none. The other two are not entrances. They
// are the place that an event of the entry stage saves the game at, and a place
// beside the first object of a kind in the entry stage.
constexpr unsigned at_save = 0x10000, beside_object = 0x20000;

struct Start {
    unsigned short chapter, map, stage;
    unsigned place;

    bool operator<(const Start &other) const
    {
        return std::tie(chapter, map, stage, place) <
               std::tie(other.chapter, other.map, other.stage, other.place);
    }
};

int start_difficulty;
Start start;
// The scene that the test asks for in place of the pattern of turns, and
// whether to take the player's map away during it.
std::optional<unsigned short> asked_scene;
bool evict_map;

// What ran, by kind and name. The first of each is printed as it happens, so
// that a run which stops has still said what ran before.
std::map<std::string, std::map<std::string, unsigned long>> ran;

unsigned long &counter(const char *kind, const std::string &name)
{
    auto &names = ran[kind];
    const auto [at, added] = names.try_emplace(name);
    if (added) {
        std::printf("ran\t%s\t%s\n", kind, name.c_str());
        std::fflush(stdout);
    }
    return at->second;
}

void note(const char *kind, unsigned number)
{
    ++counter(kind, std::to_string(number));
}

std::string number_or_none(unsigned number, unsigned none)
{
    return number == none ? "none" : std::to_string(number);
}

std::string place_name(unsigned place)
{
    return place >= beside_object
               ? "object-" + std::to_string(place - beside_object)
           : place == at_save ? "saved"
                              : number_or_none(place, MAP_NONE);
}

template <class Function> std::string name_of(Function *function)
{
    Dl_info found{};
    if (!dladdr(reinterpret_cast<void *>(function), &found) ||
        !found.dli_sname) {
        return "unnamed";
    }
    int status;
    std::unique_ptr<char, decltype(&std::free)> plain(
        abi::__cxa_demangle(found.dli_sname, nullptr, nullptr, &status),
        std::free);
    std::string name = plain ? plain.get() : found.dli_sname;
    return name.substr(0, name.find('('));
}

// Count the calls through the game's two tables of handlers. Each function here
// stands in for the entries of a table, counts the call and makes it.
StageHandlers own_handlers[STAGE_IDS];
PieceHandler own_pieces[PIECE_KINDS];

template <auto column>
std::string handler_name(unsigned stage, const char *call)
{
    return std::to_string(stage) + " " + call + " " +
           name_of(own_handlers[stage].*column);
}

template <auto column> const char *call_name;

template <auto column, class... Thing>
int watched_stage(Thing *...thing, StageMessage *message)
{
    static unsigned long *counts[STAGE_IDS];
    const unsigned stage = message->id;
    if (!counts[stage]) {
        counts[stage] = &counter(
            "stage handler", handler_name<column>(stage, call_name<column>));
    }
    ++*counts[stage];
    return (own_handlers[stage].*column)(thing..., message);
}

void watched_piece(StagePiece *pieces, int stage, int index)
{
    static unsigned long *counts[PIECE_KINDS];
    const unsigned kind = pieces[index].kind;
    if (pieces[index].used) {
        if (!counts[kind]) {
            counts[kind] =
                &counter("piece kind", std::to_string(kind) + " " +
                                           name_of(own_pieces[kind]));
        }
        ++*counts[kind];
    }
    own_pieces[kind](pieces, stage, index);
}

// List the handlers in one column of the table, or watch them. Leave out those
// that do nothing.
template <auto column, class... Thing>
void take_column(bool watch, const char *call,
                 int (*none)(Thing *..., StageMessage *))
{
    call_name<column> = call;
    for (unsigned stage = 0; stage < STAGE_IDS; ++stage) {
        auto &handler = stage_handlers[stage].*column;
        if (handler == none) {
            continue;
        }
        if constexpr (std::is_same_v<decltype(none), StageHandler>) {
            if (handler == stage_handler_one) {
                continue;
            }
        }
        if (watch) {
            handler = watched_stage<column, Thing...>;
        } else {
            std::printf("handler\tstage handler\t%s\n",
                        handler_name<column>(stage, call).c_str());
        }
    }
}

// Leave out the reset handlers. The dispatch has called every one of them by
// the time begin_play returns, whatever the start.
void take_handlers(bool watch)
{
    stage_handlers_fill();
    std::copy(std::begin(stage_handlers), std::end(stage_handlers),
              own_handlers);
    take_column<&StageHandlers::enter, Stage>(watch, "enter",
                                              stage_handler_none);
    take_column<&StageHandlers::leave>(watch, "leave", stage_id_handler_none);
    take_column<&StageHandlers::update, Stage>(watch, "update",
                                               stage_handler_none);
    take_column<&StageHandlers::step, Stage>(watch, "step", stage_handler_none);
    take_column<&StageHandlers::after_step>(watch, "after step",
                                            stage_id_handler_none);
    take_column<&StageHandlers::draw, Stage>(watch, "draw", stage_handler_none);
    take_column<&StageHandlers::loaded, ModelFile>(watch, "loaded",
                                                   stage_file_handler_none);
    take_column<&StageHandlers::start, Stage>(watch, "start",
                                              stage_handler_none);
    take_column<&StageHandlers::end, Stage>(watch, "end", stage_handler_none);
    take_column<&StageHandlers::released, ModelFile>(watch, "released",
                                                     stage_file_handler_none);
    for (unsigned kind = 0; kind < PIECE_KINDS; ++kind) {
        own_pieces[kind] = piece_handlers[kind];
        if (name_of(own_pieces[kind]) == "piece_handler_none") {
            continue;
        }
        if (watch) {
            piece_handlers[kind] = watched_piece;
        } else {
            std::printf("handler\tpiece kind\t%u %s\n", kind,
                        name_of(own_pieces[kind]).c_str());
        }
    }
}

struct Place {
    ngb::content::Triple at;
    std::optional<std::array<int, 3>> turn;
};

// The file of a map as it is on the disc. Its offsets are also those from
// map_file_base in the loaded file.
class MapOnDisc
{
  public:
    MapOnDisc(const ngb::content::Disc &disc, unsigned short map)
        : bytes(disc_file(disc, map_row_file(map, MAP_ROW_FILE))),
          file(ngb::content::PackView(bytes).entry(0).value())
    {
    }

    std::set<unsigned short> stages() const
    {
        std::set<unsigned short> found;
        for (size_t at = file.u32(4 * MAP_SECTION_SPACE);;) {
            const auto command = ngb::content::space_command(file, at);
            if (command.code == SPACE_COMMAND_END) {
                return found;
            }
            if (command.code == SPACE_COMMAND_PIECE ||
                command.code == SPACE_COMMAND_KEPT_PIECE) {
                found.insert(command.operands.u16(0));
            }
        }
    }

    // The place that each stage has for a save. An event saves the game there
    // when it asks for the save screen. If more than one does in a stage, take
    // the first.
    std::map<unsigned short, Place> saves() const
    {
        std::map<unsigned short, Place> found;
        for (size_t entry = file.u32(4 * MAP_SECTION_EVENTS); file.u32(entry);
             entry += 4) {
            std::set<unsigned short> stages;
            size_t at = file.u32(entry);
            for (; file.u32(at) != EVENT_CONDITIONS; at += 4) {
                if (file.u32(at) == EVENT_STAGE) {
                    at += 4;
                    stages.insert(file.u16(at));
                }
            }
            for (; file.u32(at) != EVENT_END; at += 4) {
                // The install list comes first, then perhaps a start slot.
                const auto code = file.u32(at);
                const size_t place =
                    code == EVENT_ACTION_SAVE_REQUEST                 ? at + 12
                    : code == EVENT_ACTION_SAVE_REQUEST_NO_START_SLOT ? at + 8
                                                                      : 0;
                if (place) {
                    for (auto stage : stages) {
                        found.try_emplace(
                            stage,
                            Place{triple(place),
                                  {{file.i32(place + 12), file.i32(place + 16),
                                    file.i32(place + 20)}}});
                    }
                }
            }
        }
        return found;
    }

    // The place of the first object of a kind that a stage puts down in the
    // chapter.
    std::optional<Place> object(unsigned short stage, unsigned kind,
                                unsigned short chapter) const
    {
        size_t row = 0;
        while (const auto placement = ngb::content::next_placement(file, row)) {
            if (placement->start || !placement->commands ||
                placement->stage != stage ||
                !placement->chapters.contains(chapter)) {
                continue;
            }
            bool wanted = false;
            for (size_t at = placement->commands;;) {
                const auto command = ngb::content::placement_command(file, at);
                if (command.code == PLACEMENT_END) {
                    break;
                }
                if (command.code == PLACEMENT_UNIT) {
                    wanted = command.operands.u32(0) == UNIT_OBJECT &&
                             command.operands.u32(4) == kind;
                } else if (command.code == PLACEMENT_POSITION && wanted) {
                    return Place{triple(at - 12), {}};
                }
            }
        }
        return {};
    }

    // Where the map's start puts the player at an entrance. Call change with
    // the offset of each position and each turn that the start may take.
    template <class Function> void start(Function change) const
    {
        size_t row = 0;
        const auto placement = ngb::content::next_placement(file, row).value();
        for (size_t at = placement.commands;;) {
            const auto command = ngb::content::placement_command(file, at);
            switch (command.code) {
            case PLACEMENT_END:
                return;
            case PLACEMENT_POSITION:
            case PLACEMENT_TURN:
                change(command.code, at - 12);
                break;
            case PLACEMENT_POSITION_LISTED:
            case PLACEMENT_TURN_LISTED: {
                const bool turn = command.code == PLACEMENT_TURN_LISTED;
                const int end = turn ? PLACEMENT_ANGLES_END
                                     : std::bit_cast<int>(PLACEMENT_POINTS_END);
                size_t entry = command.operands.u32(4);
                for (; file.i32(entry + 12) != end; entry += 16) {
                    change(turn ? PLACEMENT_TURN : PLACEMENT_POSITION, entry);
                }
                break;
            }
            }
        }
    }

    ngb::content::Triple triple(size_t at) const
    {
        return {file.f32(at), file.f32(at + 4), file.f32(at + 8)};
    }

  private:
    std::vector<std::byte> bytes;
    ngb::content::Record file;
};

struct SeenEvent {
    unsigned short map = MAP_NONE;
    int offset;
    bool begun;
    signed char runs_done;
    bool own_actions;
} seen_events[EVENTS];

unsigned turns, play_turns, placed_turns, most_units;

// A free place in stages has the id 0, which is a stage's too.
bool stage_loaded(unsigned short id)
{
    return std::any_of(
        std::begin(stages), std::end(stages),
        [id](const Stage &stage) { return stage.used && stage.id == id; });
}

// Some events on the disc end without actions. The game's scan for them then
// goes on to those of the next event, which is harmless while the event idles.
// An event without conditions takes those of the next in the same way and still
// has its own actions, before them. During a map change these are the events of
// the map before.
bool has_own_actions(const Event &event)
{
    return event.conditions > event.actions ||
           std::find(event.conditions, event.actions, EVENT_END) ==
               event.actions;
}

// Count the events whose actions began since the last turn. The first word of
// the actions tells, and a repeating event has counted its run by the time it
// clears that word. The state alone does not, because an event may mark another
// as spent. A map puts its own events in the same places.
void observe_events()
{
    for (unsigned i = 0; i < EVENTS; ++i) {
        const auto &event = events[i];
        auto &seen = seen_events[i];
        if (!event.offset) {
            seen = {};
            continue;
        }
        if (seen.map != map_current || seen.offset != event.offset) {
            seen = {map_current, event.offset, false, event.runs_done,
                    has_own_actions(event)};
        }
        if (!seen.own_actions &&
            (event.state == EVENT_TESTING || event.state == EVENT_RUNNING)) {
            throw std::runtime_error("event " + std::to_string(i) +
                                     " runs into the words of the next");
        }
        const bool begun = event.actions[0] != EVENT_GROUP_UNRUN;
        if (begun > seen.begun ||
            (begun == seen.begun && event.runs_done > seen.runs_done)) {
            ++counter("event", "map " + std::to_string(map_current) +
                                   " event " + std::to_string(i));
        }
        seen.begun = begun;
        seen.runs_done = event.runs_done;
    }
}

// How far a point is from the nearest loaded room, 0 inside one, or INFINITY
// while none is loaded.
float distance_from_rooms(const float *point)
{
    float nearest = INFINITY;
    for (const auto &room : rooms) {
        const auto &size = room.bounds.size;
        if (!room.loaded || (!size.x && !size.y && !size.z)) {
            continue;
        }
        const int frame = map_frame_current ^ (room.other_room != ROOM_NONE);
        float local[4] = {point[0], point[1], point[2], 1};
        matrix_push(&map_frames[frame].from_world);
        matrix_current_transform_point_in_place(local);
        matrix_pop(1);
        const float *low = &room.bounds.corner.x, *length = &size.x;
        float square = 0;
        for (unsigned i = 0; i < 3; ++i) {
            const float past =
                (std::max)({low[i] - local[i], local[i] - low[i] - length[i],
                            0.0F});
            square += past * past;
        }
        nearest = (std::min)(nearest, std::sqrt(square));
    }
    return nearest;
}

// Keep how far each kind of unit has been from every loaded room, the player
// apart from its kind. A turn without a room tells nothing. A place that is not
// a number stops the run.
std::map<std::string, float> farthest;

void observe_place(unsigned i, const std::string &name)
{
    const auto &unit = units[i];
    const auto finite = [](const float *at, unsigned count) {
        return std::all_of(at, at + count,
                           [](float x) { return std::isfinite(x); });
    };
    if (!finite(unit.position, 3) || !finite(unit.velocity, 3) ||
        !finite(&unit.direction.x, 3) || !finite(unit.matrices[0].m, 16)) {
        throw std::runtime_error("unit " + std::to_string(i) + ", " + name +
                                 ", is at no finite place on turn " +
                                 std::to_string(turns));
    }
    auto &most = farthest.try_emplace(i ? name : "player", -1.0F).first->second;
    const float distance = distance_from_rooms(unit.position);
    if (std::isfinite(distance)) {
        most = (std::max)(most, distance);
    }
}

void observe()
{
    static const char *const families[] = {"character", "object", "item"};
    ++turns;
    play_turns += play_step_ran;
    note("map in use", map_current);
    unsigned count = 0;
    for (unsigned i = 0; i < UNITS; ++i) {
        if (units[i].family < std::size(families)) {
            const auto name = families[units[i].family] +
                              (" " + std::to_string(units[i].kind));
            ++count;
            ++counter("unit", name);
            observe_place(i, name);
        }
    }
    most_units = (std::max)(most_units, count);
    for (const auto &stage : stages) {
        if (stage.used) {
            note("stage in use", stage.id);
        }
    }
    // player_stage_index keeps the last one while the player is in none.
    if (stage_loaded(units[0].stage)) {
        ++placed_turns;
        note("player's stage", units[0].stage);
    }
    if (scene_current != SCENE_NONE) {
        note("scene", scene_current);
    }
    if (movie_running) {
        note("movie", unsigned(movie_playing_index));
    }
    observe_events();
    if (turns % 30 == 0) {
        std::printf("at\t%u\t%u\t%u\n", turns, play_turns, placed_turns);
        std::fflush(stdout);
    }
}

struct Draws {
    unsigned strips, points, triangles, quads, casters, receivers, mirrored;
} draws_before;

Draws draws()
{
    const auto shadow = stage_shadow();
    return {submitted_strips(),
            submitted_draws(D3DPT_POINTLIST),
            submitted_draws(D3DPT_TRIANGLESTRIP),
            submitted_draws(D3DPT_QUADLIST),
            shadow.casters,
            shadow.receivers,
            submitted_mirrored_strips()};
}

bool in_play()
{
    return game_mode == MODE_PLAY && map_state < MAP_STATE_OVER;
}

XINPUT_GAMEPAD start_button(bool down)
{
    XINPUT_GAMEPAD pad{};
    pad.wButtons = down ? XINPUT_GAMEPAD_START : 0;
    return pad;
}

// Choose New Game from the main menu and stop where play_begin has just ended.
void begin_play()
{
    require_synthetic(Synthetic::Start);
    using Clock = std::chrono::steady_clock;
    const auto begun = Clock::now();
    assert(game_mode == MODE_MAIN_MENU && task_state(TASK_MENUS));
    XINPUT_GAMEPAD pad{};
    pad.bAnalogButtons[0] = 255; // A
    while (game_mode != MODE_PLAY || !task_state(MAP_TASK) ||
           !task_state(play_tasks[0].task)) {
        assert(Clock::now() - begun < std::chrono::minutes(5));
        device_step(pad);
        pad = {};
        // New Game loads the files of this difficulty next. A new profile
        // offers only one, so the test chooses in the menu's place.
        if (game_mode == MODE_PLAYER_SET_SELECT || game_mode == MODE_NEW_GAME) {
            saved_game.difficulty = start_difficulty;
        }
    }
    FileAddress data, end;
    const auto file =
        DiscTables(*mounted_disc).load_step_files.at(start_difficulty).at(0);
    assert(file_range(file, &data, &end) && data == FileAddress(DATA_FILE));
    assert(saved_game.difficulty == start_difficulty &&
           !saved_game.player_kept && map_current == MAP_NONE &&
           map_next == MAP_YASIKI_00 && map_next_stage == STAGE_ID_NONE);
}

// The place that the start names. The game picks an entrance from the list in
// the map's start.
Place find_place(const MapOnDisc &file)
{
    if (start.place == at_save) {
        return file.saves().at(start.stage);
    }
    if (start.place >= beside_object) {
        auto place = file.object(start.stage, start.place - beside_object,
                                 start.chapter);
        if (!place) {
            throw std::invalid_argument("the entry stage has no such object");
        }
        // The player falls the last bit to the floor.
        place->at[0] += 2;
        place->at[1] += 0.5F;
        return *place;
    }
    std::vector<ngb::content::Triple> entrances;
    file.start([&](unsigned code, size_t at) {
        if (code == PLACEMENT_POSITION) {
            entrances.push_back(file.triple(at));
        }
    });
    const unsigned entrance = start.place == MAP_NONE ? 0 : start.place;
    return {entrances.at(entrance % entrances.size()), {}};
}

// Put the player's start in the loaded map file at a place that is not an
// entrance. player_start_place has not read it yet.
void move_start(const MapOnDisc &file, const Place &place)
{
    file.start([&](unsigned code, size_t at) {
        auto *words = reinterpret_cast<float *>(map_file_base() + at);
        const auto before = file.triple(at);
        assert(!std::memcmp(words, before.data(), sizeof(before)));
        if (code == PLACEMENT_POSITION) {
            std::memcpy(words, place.at.data(), sizeof(place.at));
        } else if (place.turn) {
            std::memcpy(words, place.turn->data(), sizeof(*place.turn));
        }
    });
}

// Give map_change the start, and the controller to its prompts, until it hands
// over play.
void enter_map()
{
    require_synthetic(Synthetic::Start);
    using Clock = std::chrono::steady_clock;
    const auto begun = Clock::now();
    const MapOnDisc file(*mounted_disc, start.map);
    const auto place = find_place(file);
    // play_state_restore sets these words for a game that was saved, with the
    // flags that keep the game's own check from taking them for tampering. No
    // saved game is behind them here. A link between maps does not come this
    // way at all: map_switch_run changes the map without map_change.
    chapter = start.chapter;
    chapter_current = chapter_current_of(chapter);
    watched_changed[WATCHED_CHAPTER] = 1;
    watched_changed[WATCHED_CHAPTER_CURRENT] = 1;
    map_next = start.map;
    map_next_stage = start.stage;
    // Start skips only what the player has seen before.
    std::fill(std::begin(system_save.movies_seen),
              std::end(system_save.movies_seen), 1);
    std::fill(std::begin(system_save.scenes_seen),
              std::end(system_save.scenes_seen), 1);
    bool entered = false, moved = false, built = false;
    unsigned short first = STAGE_ID_NONE;
    for (bool down = false; map_state != MAP_STATE_STARTED;) {
        assert(Clock::now() - begun < std::chrono::minutes(5) &&
               game_mode == MODE_PLAY);
        const bool prompt = (movie_running && pad_notice_allowed_in_play) ||
                            (install_screen_state == INSTALL_SCREEN_PROMPT &&
                             install_ready_step) ||
                            (chapter_screen_state == CHAPTER_SCREEN_WAITING &&
                             chapter_screen_prompt_step && !install_waiting);
        down = prompt && !down;
        device_step(start_button(down));
        // map_change has cleared the entrance, and the files are still loading.
        if (!entered && map_current == start.map) {
            assert(map_state == MAP_STATE_STARTING &&
                   units[0].family == UNIT_NO_FAMILY);
            map_entrance = start.place < MAP_NONE ? start.place : 0;
            entered = true;
        }
        if (entered && map_sections[MAP_SECTION_STAGE] && !moved) {
            if (start.place > MAP_NONE) {
                assert(units[0].family == UNIT_NO_FAMILY);
                move_start(file, place);
            }
            moved = true;
        }
        if (entered && map_sections[MAP_SECTION_STAGE] && !built) {
            first = start.stage == STAGE_ID_NONE
                        ? POINTER_AS_WORD(unsigned short,
                                          map_sections[MAP_SECTION_STAGE])
                        : start.stage;
            built = stage_loaded(first);
        }
    }
    assert(entered && map_current == start.map && chapter == start.chapter);
    if (!built) {
        throw std::runtime_error("the game did not build the entry stage");
    }
    assert(units[0].family == UNIT_CHARACTER);
    // map_change runs into the first turn, whose streaming may already have
    // unloaded the entry stage because the player stands in another.
    const auto *at = units[0].position;
    const float away = std::hypot(at[0] - place.at[0], at[1] - place.at[1],
                                  at[2] - place.at[2]);
    std::printf("handover\t%u\t%s\t%s\t%.3f %.3f %.3f\t%.3f\n", first,
                stage_loaded(first) ? "kept" : "dropped",
                number_or_none(units[0].stage, STAGE_ID_NONE).c_str(), at[0],
                at[1], at[2], away);
    draws_before = draws();
}

struct Input {
    unsigned turns;
    int forward, right;
    int button = -1;
};
enum Button {
    jump,
    throw_star,
    attack,
    strong,
    block = 6,
    cancel = throw_star
};

constexpr unsigned neutral_turns = 240, most_turns = 1500;
// About six seconds. Run, turn, tap each attack, jump, block and turn back.
constexpr Input pattern[] = {{60, 1, 0},        {24, 1, 1},
                             {6, 0, 0, attack}, {10, 0, 0},
                             {6, 0, 0, attack}, {10, 0, 0},
                             {6, 0, 0, attack}, {24, 0, 0},
                             {6, 0, 0, strong}, {30, 0, 0},
                             {12, 1, 0, jump},  {30, 1, 0},
                             {30, 0, 0, block}, {6, 0, 0, throw_star},
                             {24, 0, 0},        {36, -1, 0},
                             {24, 0, -1},       {16, 0, 0}};

XINPUT_GAMEPAD sample(const Input &input)
{
    auto pad = test_sample(input.forward, input.right, false);
    if (input.button >= 0) {
        pad.bAnalogButtons[input.button] = 255;
    }
    return pad;
}

// The mirror of the pyramid's stage shows the scene in one move of the pyramid,
// which a puzzle leads to, while the player is in a box of the stage. The test
// asks for that move in place of the puzzle. A jump takes the player there.
void show_pyramid_mirror()
{
    constexpr unsigned char mirrored = 6;
    const auto pyramid =
        std::find_if(std::begin(units), std::end(units), [](const Unit &unit) {
            return unit.family == UNIT_OBJECT && unit.kind == SOBJ_PY_PYRMD;
        });
    assert(pyramid != std::end(units));
    const auto before = submitted_mirrored_strips();
    for (unsigned i = 0; i < 120; ++i) {
        auto &state = object_states[pyramid->record];
        if (pyramid->move != mirrored) {
            state.next_move = mirrored;
            state.move_requested = 1;
        }
        XINPUT_GAMEPAD pad{};
        pad.bAnalogButtons[jump] = i % 40 < 8 ? 255 : 0;
        device_step(pad);
        observe();
    }
    assert(submitted_mirrored_strips() > before);
}

// Leave the controller alone for a while, then follow the pattern whenever the
// player can be steered.
void take_turns()
{
    while (turns < neutral_turns && in_play()) {
        device_step({});
        observe();
    }
    if (start.place == beside_object + SOBJ_PY_MIROR) {
        show_pyramid_mirror();
    }
    const auto *input = pattern;
    unsigned held = 0, steered = 0;
    while (turns < most_turns && input != std::end(pattern) && in_play()) {
        const bool tap = turns % 8 == 0;
        XINPUT_GAMEPAD pad{};
        if ((movie_running && pad_notice_allowed_in_play) ||
            (scene_current != SCENE_NONE && scene_skip == SCENE_SKIP_ON)) {
            pad = start_button(tap);
        } else if (task_state(TASK_MENUS)) {
            // An attack beside a save opens the save screen. B leaves it, and
            // that attack is over.
            pad.bAnalogButtons[cancel] = tap ? 255 : 0;
            if (held) {
                held = 0;
                ++input;
            }
        } else if (scene_current == SCENE_NONE && play_step_ran &&
                   player_control && !world_paused) {
            pad = sample(*input);
            ++steered;
            if (++held == input->turns) {
                held = 0;
                ++input;
            }
        } else if (scene_current == SCENE_NONE && tap) {
            pad.bAnalogButtons[jump] = 255; // A answers a message box
        }
        device_step(pad);
        observe();
    }
    const char *outcome = game_mode != MODE_PLAY           ? "left play"
                          : map_state == MAP_STATE_OVER    ? "defeat"
                          : map_state == MAP_STATE_CLEARED ? "cleared"
                          : input != std::end(pattern)     ? "turn limit"
                                                           : "whole pattern";
    for (const auto &[kind, names] : ran) {
        for (const auto &[name, count] : names) {
            std::printf("count\t%s\t%s\t%lu\n", kind.c_str(), name.c_str(),
                        count);
        }
    }
    for (const auto &[name, distance] : farthest) {
        if (distance < 0) {
            std::printf("farthest\t%s\tnone\n", name.c_str());
        } else {
            std::printf("farthest\t%s\t%.1f\n", name.c_str(), distance);
        }
    }
    const auto now = draws();
    std::printf(
        "draws\tstrips %u\tpoint lists %u\ttriangle strips %u\tquad "
        "lists %u\tshadow casters %u\tshadow receivers %u\tmirror strips %u\n",
        now.strips - draws_before.strips, now.points - draws_before.points,
        now.triangles - draws_before.triangles, now.quads - draws_before.quads,
        now.casters - draws_before.casters,
        now.receivers - draws_before.receivers,
        now.mirrored - draws_before.mirrored);
    std::printf("ended\t%s\t%u\t%u\t%u\t%u\t%u\n", outcome, turns, play_turns,
                steered, placed_turns, most_units);
    std::fflush(stdout);
}

[[noreturn]] void stop_on_bad_access(void *address)
{
    std::fprintf(stderr, "Bad memory access at %p\n", address);
    std::abort();
}

// Go on in stop_on_bad_access, as though the faulting instruction had called
// it. The run then ends as any other stop does, with the game's place and the
// functions that led there.
void on_bad_access(int, siginfo_t *info, void *context)
{
    auto &state = static_cast<ucontext_t *>(context)->uc_mcontext->__ss;
    __darwin_arm_thread_state64_set_lr_fptr(
        state, reinterpret_cast<void *>(
                   __darwin_arm_thread_state64_get_pc(state) + 4));
    __darwin_arm_thread_state64_set_pc_fptr(
        state, reinterpret_cast<void *>(stop_on_bad_access));
    state.__x[0] = reinterpret_cast<uintptr_t>(info->si_addr);
}

// Find every start in the loaded data file and the disc's maps, and name its
// kind. A default start is on the stage that the map's own file names. A link
// is a chapter's link that places the player at an entrance, and a crossing is
// one that leaves the player in place. A saved start is on a stage where an
// event saves the game, at the place that the event names. Continue enters the
// map on that stage. Listed is any stage in the map's file. Mission is a map
// outside the campaign's list, which only Mission mode sets up.
//
// Default, crossing and listed starts put the player at the map's first
// entrance. For the last two that is often in another stage than the entry
// stage.
std::map<Start, const char *> find_starts(const ngb::content::Disc &disc)
{
    std::map<Start, const char *> found;
    std::map<unsigned short, unsigned short> chapters;
    const auto base = FileAddress(DATA_FILE);
    const auto *maps =
        reinterpret_cast<const unsigned short *>(base + data_header()->maps);
    for (; *maps != MAP_NONE; ++maps) {
        chapters[*maps] = map_chapter(*maps);
    }
    const auto *lists =
        reinterpret_cast<const int *>(base + data_header()->links);
    for (unsigned short i = 0; i < CHAPTERS; ++i) {
        const auto *link = reinterpret_cast<const DataLink *>(base + lists[i]);
        for (; link->to != MAP_NONE; ++link) {
            if (link->to < MAP_IDS + map_rows_added()) {
                found.try_emplace({i, link->to, link->stage, link->exit},
                                  !chapters.count(link->to) ? "mission"
                                  : link->exit == MAP_NONE  ? "crossing"
                                                            : "link");
            }
        }
    }
    for (const auto &[map, chapter] : chapters) {
        found.try_emplace({chapter, map, STAGE_ID_NONE, 0}, "default");
        const MapOnDisc file(disc, map);
        const auto saves = file.saves();
        for (const auto stage : file.stages()) {
            if (saves.count(stage)) {
                found.try_emplace({chapter, map, stage, at_save}, "saved");
            }
            found.try_emplace({chapter, map, stage, 0}, "listed");
        }
    }
    return found;
}
} // namespace

// Look at the game as a synthetic start does after each of its turns.
void observe_synthetic_turn()
{
    observe();
}

// Read a difficulty, a chapter, a map, a stage and a place, and perhaps a
// scene.
bool choose_synthetic_start(char **words)
{
    if (words[5]) {
        const std::string_view word = words[5];
        const auto number =
            word.substr((std::min)(word.find('-'), word.size()));
        const auto *end = word.data() + word.size();
        unsigned scene = 0;
        const auto read =
            number.empty()
                ? std::from_chars_result{end, std::errc::invalid_argument}
                : std::from_chars(number.data() + 1, end, scene);
        evict_map = word.starts_with("evict-");
        if ((!evict_map && !word.starts_with("scene-")) ||
            read.ec != std::errc{} || read.ptr != end || scene >= SCENE_LISTS) {
            return false;
        }
        asked_scene = static_cast<unsigned short>(scene);
    }
    unsigned numbers[5];
    const unsigned most[] = {DIFFICULTIES - 1, CHAPTERS - 1, MAP_NONE - 1,
                             STAGE_ID_NONE, MAP_NONE};
    for (unsigned i = 0; i < 5; ++i) {
        const std::string_view word = words[i], object = "object-";
        const bool beside = i == 4 && word.starts_with(object);
        const char *end = word.data() + word.size();
        const auto read = std::from_chars(
            word.data() + (beside ? object.size() : 0), end, numbers[i]);
        if (i >= 3 && word == "none") {
            numbers[i] = most[i];
        } else if (i == 4 && word == "saved") {
            numbers[i] = at_save;
        } else if (read.ec != std::errc{} || read.ptr != end ||
                   numbers[i] > most[i]) {
            return false;
        } else if (beside) {
            numbers[i] += beside_object;
        }
    }
    start_difficulty = numbers[0];
    start = {static_cast<unsigned short>(numbers[1]),
             static_cast<unsigned short>(numbers[2]),
             static_cast<unsigned short>(numbers[3]), numbers[4]};
    return true;
}

// Continue from the main menu, which check_title has just reached.
void run_synthetic_start()
{
    require_synthetic(Synthetic::Start);
    std::printf("Synthetic start, not play. Difficulty %d, chapter %u, map %u, "
                "stage %s, place %s\n",
                start_difficulty, start.chapter, start.map,
                number_or_none(start.stage, STAGE_ID_NONE).c_str(),
                place_name(start.place).c_str());
    struct sigaction action{};
    action.sa_sigaction = on_bad_access;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigaction(SIGSEGV, &action, nullptr);
    sigaction(SIGBUS, &action, nullptr);
    begin_play();
    // A place beside an object is not in the list, but its stage has to be.
    const auto starts = find_starts(*mounted_disc);
    if (std::none_of(starts.begin(), starts.end(), [](const auto &row) {
            auto listed = row.first;
            if (start.place >= beside_object) {
                listed.place = start.place;
            }
            return !(listed < start) && !(start < listed);
        })) {
        throw std::invalid_argument("the game's tables have no such start");
    }
    take_handlers(true);
    enter_map();
    if (asked_scene) {
        check_borrowed_map(*asked_scene, evict_map);
    } else {
        take_turns();
    }
    // The device still holds the vertices of the last draw, which the game may
    // have copied into a pool. The caller takes that pool down next.
    D3DDevice_SetStreamSource(0, nullptr, 0);
}

// Read a difficulty's data file and list its starts, every map that has a file
// and every handler that a run counts.
void list_synthetic_starts(const ngb::content::Disc &disc, int difficulty)
{
    auto data =
        disc_file(disc, DiscTables(disc).load_step_files.at(difficulty).at(0));
    loaded_files[LOADED_DATA_FILE].data = data.data();
    for (const auto &[start, kind] : find_starts(disc)) {
        std::printf("start\t%s\t%u\t%u\t%s\t%s\n", kind, start.chapter,
                    start.map,
                    number_or_none(start.stage, STAGE_ID_NONE).c_str(),
                    place_name(start.place).c_str());
    }
    for (unsigned short map = 0; map < MAP_IDS + map_rows_added(); ++map) {
        if (map_row_file(map, MAP_ROW_FILE) != FILE_KEY_NONE) {
            std::printf("map\t%u\n", map);
        }
    }
    loaded_files[LOADED_DATA_FILE].data = nullptr;
    take_handlers(false);
}
