// Scenes that play on another map and then give the player's own back.
//
// The game keeps the files of two maps, in two frames. A switch or a preload
// loads into the frame that is not in play, and a switch then puts that one in
// play. A scene's snapshot of play has the number of the player's map and not
// its file. If neither frame has that map any more, play_snapshot_restore loads
// it into one and takes the map's sections from the other, as its own comment
// says.
//
// check_borrowed_maps goes through the scripts for a scene that comes to that.
// check_borrowed_map runs one scene, and can take the map away on purpose.
#include "disc_files.h"
#include "app/session.h"
#include "content/disc.h"
#include "content/pack.h"
#include "disc_read.h"
#include "disc_starts.h"
#include "event/action_codes.h"
#include "event/event.h"
#include "file/block.h"
#include "file/directory.h"
#include "file/loaded.h"
#include "file/rows.h"
#include "game/data_file.h"
#include "game/mode.h"
#include "game/play.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/load.h"
#include "map/map.h"
#include "render/draw_queue.h"
#include "save/saved_game.h"
#include "scene/blocks.h"
#include "scene/command_codes.h"
#include "scene/list.h"
#include "scene/loads.h"
#include "scene/scene.h"
#include "stage/stage.h"
#include "system/task.h"
#include "unit/unit.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <set>
#include <tuple>
#include <utility>

// The records of src/game/attract.cpp, which has no header.
struct AttractTurn {
    unsigned char kind, pad_1;
    unsigned short value;
};
extern AttractTurn attract_turns[18];
extern unsigned short snapshot_map;

namespace
{
using ngb::content::Disc;
constexpr unsigned char demo_turn = 4; // ATTRACT_DEMO
constexpr unsigned short easier_play_scene = 0x88; // from src/map/end.cpp

// Who asks for a scene: the map in play then, and whether the scene's own map
// is loaded first. That puts it in the other frame, even if it is the map in
// play, which then has both.
struct Asked {
    unsigned scene, map;
    bool prepared;

    bool operator<(const Asked &other) const
    {
        return std::tie(scene, map) < std::tie(other.scene, other.map);
    }
};

unsigned place_of(unsigned scene)
{
    unsigned short map = MAP_NONE, stage;
    unsigned char with_characters, with_objects, with_items, unused;
    int reserve;
    scene_place_get(int(scene), &map, &stage, &with_characters, &with_objects,
                    &with_items, &unused, &reserve);
    return map;
}

// The scenes that the events of a map load, and those that they ask for. A few
// maps number their events in another way. No scene has the numbers that this
// finds there.
void read_events(const ngb::content::Record &map, std::set<unsigned> &loads,
                 std::set<unsigned> &asks)
{
    for (size_t list = map.u32(4 * MAP_SECTION_EVENTS);
         const auto offset = map.u32(list); list += 4) {
        for (size_t at = offset; at + 8 <= map.size(); at += 4) {
            const auto code = map.u32(at);
            if (code == EVENT_END) {
                break;
            }
            if (code == EVENT_ACTION_SCENE_FILES_LOAD) {
                loads.insert(map.u32(at + 4));
            } else if (code == EVENT_ACTION_SCENE_PENDING_SET) {
                asks.insert(map.u32(at + 4));
            }
        }
    }
}

// All that asks for a scene, with the data file of one difficulty: the events
// of the maps, the demos of the title and the offer after three defeats.
std::set<Asked> scenes_asked_for(const Disc &disc)
{
    std::set<Asked> asked;
    const auto scripts = DiscTables(disc).scene_script_files;
    for (unsigned short map = 0; map < MAP_IDS + map_rows_added(); ++map) {
        const auto file = map_row_file(map, MAP_ROW_FILE);
        if (file == FILE_KEY_NONE || file_kind(file) != FILE_MAP) {
            continue;
        }
        const auto bytes = disc_file(disc, file);
        std::set<unsigned> loads, asks, places;
        read_events(ngb::content::PackView(bytes).entry(0).value(), loads,
                    asks);
        for (const auto scene : loads) {
            if (scene < scripts.size()) {
                places.insert(place_of(scene));
            }
        }
        for (const auto scene : asks) {
            // One scene is not loaded by an event of its own. It follows
            // another on the same place, which has left the map in both frames.
            if (scene < scripts.size() && scripts[scene] != UINT16_MAX) {
                asked.insert({scene, map, places.count(place_of(scene)) != 0});
            }
        }
    }
    for (const auto &turn : attract_turns) {
        if (turn.kind == demo_turn) {
            asked.insert({turn.value, scene_map(turn.value), true});
        }
    }
    asked.insert({easier_play_scene, scene_map(easier_play_scene), true});
    return asked;
}

struct Walk {
    bool elsewhere = false; // a switch put the frame of another map in play
    bool saves = false, restores = false, lost = false;
};

// Follow the maps of a scene through the two frames.
Walk walk(const Disc &disc, const Asked &asked)
{
    const DiscTables tables(disc);
    const auto bytes =
        disc_file(disc, tables.scene_script_files.at(asked.scene));
    const auto block =
        ngb::content::PackView(bytes).find(SCENE_BLOCK_COMMANDS).value();
    unsigned play = asked.map, saved = MAP_NONE;
    unsigned other = asked.prepared ? place_of(asked.scene) : MAP_NONE;
    Walk result;
    for (size_t at = 0;;) {
        const auto code = block.u16(at);
        const auto size = tables.scene_command_sizes.at(code);
        // No scene on the disc starts another one or loads one's place.
        assert(code != SCENE_COMMAND_SCENE_START);
        if (code == SCENE_COMMAND_END) {
            return result;
        }
        const auto mode = size >= 4 ? block.u16(at + 2) : 0;
        assert(code != SCENE_COMMAND_LOAD || mode != SCENE_LOAD_MODE_PLACE);
        if (code == SCENE_COMMAND_PLACE) {
            const unsigned to = block.u16(at + 4);
            if (mode == SCENE_PLACE_PRELOAD ||
                mode == SCENE_PLACE_PRELOAD_RESERVE) {
                other = to;
            } else {
                // A map that either frame has goes without a load.
                if (to != play && to != other) {
                    other = to;
                }
                std::swap(play, other);
                result.elsewhere |= play != to;
            }
        } else if (code == SCENE_COMMAND_SNAPSHOT) {
            if (mode == SCENE_SNAPSHOT_SAVE) {
                saved = play;
                result.saves = true;
            } else if (mode == SCENE_SNAPSHOT_RESTORE) {
                result.restores = true;
                result.lost = saved != play && saved != other;
            }
        }
        at += size;
    }
}

// What the game has of the map in play.
struct Held {
    unsigned short map, frame_map;
    int frame, file;
    bool bound, events;

    bool whole() const
    {
        return bound && events && frame_map == map &&
               file == map_row_file(map, MAP_ROW_FILE);
    }
};

Held held()
{
    const auto *data = loaded_files[LOADED_MAP_FILES + map_frame_current].data;
    Held now{map_current,       map_frame_maps[map_frame_current],
             map_frame_current, -1,
             map_file == data,  true};
    for (const auto &block : file_blocks) {
        if (block.used && block.start == FileAddress(data)) {
            now.file = block.file;
            for (const auto &event : events) {
                const auto at = FileAddress(event.actions);
                now.events &=
                    !event.offset || (at >= block.start && at < block.end);
            }
        }
    }
    return now;
}

void print(const char *when, const Held &now)
{
    std::printf("%s: map %u, frame %d of map %u with file %d, %s, events %s\n",
                when, now.map, now.frame, now.frame_map, now.file,
                now.bound ? "bound" : "not bound",
                now.events ? "inside it" : "outside it");
}

bool stage_loaded(unsigned short id)
{
    return std::any_of(
        std::begin(stages), std::end(stages),
        [id](const Stage &stage) { return stage.used && stage.id == id; });
}

template <class Done> void step_until(Done done)
{
    for (int turn = 0; !done(); ++turn) {
        assert(turn < 5000 && game_mode == MODE_PLAY);
        device_step({});
    }
}

// The third map, and a task that loads it as a switch would.
unsigned short third_map;
bool third_loaded;
void load_third_map()
{
    other_map_load(third_map);
    third_loaded = true;
    task_end_current_inline();
}
} // namespace

// Go through every scene that something asks for. In the campaign each must
// find the player's map in a frame at its end, and each switch must put the map
// in play that it names.
void check_borrowed_maps(const Disc &disc)
{
    // As play has it. The game knows fewer scenes before that.
    scene_count = SCENES_IN_PLAY;
    const DiscTables tables(disc);
    const auto &scripts = tables.scene_script_files;
    unsigned followed = 0, borrowed = 0, outside = 0;
    std::set<unsigned> idle;
    for (unsigned scene = 0; scene < scripts.size(); ++scene) {
        if (scripts[scene] != UINT16_MAX) {
            idle.insert(scene);
        }
    }
    for (int difficulty = 0; difficulty < DIFFICULTIES; ++difficulty) {
        auto data =
            disc_file(disc, tables.load_step_files.at(difficulty).at(0));
        loaded_files[LOADED_DATA_FILE].data = data.data();
        std::set<unsigned> campaign;
        for (const auto *maps = reinterpret_cast<const unsigned short *>(
                 FileAddress(DATA_FILE) + data_header()->maps);
             *maps != MAP_NONE; ++maps) {
            campaign.insert(*maps);
        }
        for (const auto &asked : scenes_asked_for(disc)) {
            const auto found = walk(disc, asked);
            idle.erase(asked.scene);
            if (!campaign.count(asked.map)) {
                outside += found.elsewhere || found.lost;
                continue;
            }
            if (!asked.prepared || found.elsewhere || found.lost ||
                found.saves != found.restores) {
                std::printf("Scene %u from map %u, difficulty %d\n",
                            asked.scene, asked.map, difficulty);
                assert(false);
            }
            ++followed;
            borrowed += found.restores;
        }
        loaded_files[LOADED_DATA_FILE].data = nullptr;
    }
    unsigned lost = 0;
    for (const auto scene : idle) {
        lost += walk(disc, {scene, MAP_NONE + 1, true}).lost;
    }
    std::printf("Over all difficulties the campaign asks for a scene %u times. "
                "%u borrow a map and find the player's again. Maps outside "
                "the campaign ask %u times for one that does not, and %u such "
                "scenes are never asked for\n",
                followed, borrowed, outside, lost);
    assert(borrowed);
}

void check_borrowed_map(unsigned short scene, bool evict)
{
    require_synthetic(Synthetic::Start);
    step_until([] { return scene_current == SCENE_NONE && play_step_ran; });
    // As an event does: load the scene's place, wait for it, then ask.
    scene_place_load(scene);
    step_until([&] { return scene_ready(scene); });
    const auto before = held();
    const auto unit = units[0];
    print("Before the scene", before);
    assert(before.whole() && stage_loaded(unit.stage));
    std::printf("SYNTHETIC: ask for scene %u\n", scene);
    scene_pending = scene;
    step_until([&] { return map_frame_current != before.frame; });
    const auto during = held();
    print("In the scene", during);
    assert(scene_current == scene && snapshot_map == before.map &&
           during.whole());
    if (evict) {
        while (third_map == before.map || third_map == during.map) {
            ++third_map;
        }
        std::printf("SYNTHETIC: load map %u into the other frame\n", third_map);
        int slot = SCENE_TASK;
        while (task_state(slot)) {
            ++slot;
        }
        assert(slot < DRAW_TASK);
        task_start(slot, load_third_map);
        step_until([] { return third_loaded; });
        assert(scene_current == scene &&
               map_frame_maps[before.frame] == third_map);
    }
    // The scene puts the snapshot back and ends in the same turn. The map's
    // events run in the next one.
    step_until([] { return scene_current == SCENE_NONE; });
    const auto after = held();
    print("After the scene", after);
    assert(after.map == before.map);
    if (evict && during.map != before.map) {
        // The fault that the comment in src/scene/snapshot.cpp describes.
        assert(!after.whole() && after.frame_map == third_map);
        std::puts("Neither frame had the player's map. The game took another "
                  "map's file for it");
        return;
    }
    assert(after.whole());
    assert(after.frame == (evict ? during.frame : before.frame));
    const auto near = [&](float most) {
        const auto &now = units[0];
        return now.stage == unit.stage && now.room == unit.room &&
               std::hypot(now.position[0] - unit.position[0],
                          now.position[1] - unit.position[1],
                          now.position[2] - unit.position[2]) < most;
    };
    assert(near(0.01F));
    // The scene may have needed the room of the stage's files. Play goes on
    // when they are back. A player without a floor would fall in this time.
    step_until([&] { return stage_loaded(unit.stage) && play_step_ran; });
    for (int turn = 0; turn < 60; ++turn) {
        device_step({});
        assert(stage_loaded(unit.stage) && near(0.5F) && held().whole());
    }
    std::puts("The player stands on the floor of the map again");
}
