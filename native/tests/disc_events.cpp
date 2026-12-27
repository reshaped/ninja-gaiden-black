#include "disc_files.h"
#include "disc_read.h"
#include "disc_starts.h"
#include "content/disc.h"
#include "content/pack.h"
#include "event/conditions.h"
#include "event/event.h"
#include "file/block.h"
#include "file/directory.h"
#include "file/pack.h"
#include "file/rows.h"
#include "flash_step/numbers.h"
#include "game/play.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/link.h"
#include "map/map.h"
#include "map/volume.h"
#include "pack_bindings.h"
#include "stage/stage.h"
#include "system/task.h"
#include <algorithm>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

// Which map of those that stop a synthetic start takes, counted from 0.
unsigned event_stop_index;

namespace
{
// Where the game's scan for a code ends, just past it, or 0 if the file ends
// first.
size_t scan(const ngb::content::Record &base, size_t at, unsigned code)
{
    for (; at + 4 <= base.size(); at += 4) {
        if (base.u32(at) == code) {
            return at + 4;
        }
    }
    return 0;
}

// The events of a map file that the game's scan would run past the end for, in
// order. base is the file's entry with the sections.
std::vector<unsigned> missed_events(const ngb::content::Record &base)
{
    std::vector<unsigned> missed;
    const size_t list = base.u32(4 * MAP_SECTION_EVENTS);
    assert(list);
    for (size_t at = list; const auto offset = base.u32(at); at += 4) {
        if (!scan(base, offset, EVENT_CONDITIONS) ||
            !scan(base, offset, EVENT_ACTIONS)) {
            missed.push_back(offset);
        }
    }
    return missed;
}

// Every condition of a map's events, and where its operands start.
template <class F> void each_condition(const ngb::content::Record &base, F f)
{
    for (size_t list = base.u32(4 * MAP_SECTION_EVENTS);
         const auto offset = base.u32(list); list += 4) {
        size_t at = scan(base, offset, EVENT_CONDITIONS);
        const size_t end = scan(base, offset, EVENT_ACTIONS);
        for (; at && at < end; at += 4) {
            f(base.u32(at), at + 4);
        }
    }
}

// How far it is on the level from one side to the other of the narrowest place
// that a map watches for units: the boxes that lead to other maps, the volumes
// and the places that events ask about.
float narrowest_place(const ngb::content::Record &base)
{
    float least = 1000;
    const auto number = [&](size_t at) {
        return std::bit_cast<float>(base.u32(at));
    };
    // Its size is here, and then its turns about x, y and z. If it is tilted,
    // no side of it is upright.
    const auto box = [&](size_t at) {
        least = (std::min)({least, number(at), number(at + 8)});
        if (number(at + 12) || number(at + 20)) {
            least = (std::min)(least, number(at + 4));
        }
    };
    const auto boxes = [&](int section, unsigned code, unsigned end) {
        const size_t from = base.u32(4 * size_t(section));
        for (size_t at = from; at && base.u32(at) != end; at += 4) {
            if (base.u32(at) == code) {
                box(at + 16);
            }
        }
    };
    boxes(MAP_SECTION_SPACE, SPACE_COMMAND_EXIT_BOX, SPACE_COMMAND_END);
    boxes(MAP_SECTION_SPACE, SPACE_COMMAND_PRELOAD_BOX, SPACE_COMMAND_END);
    boxes(MAP_SECTION_VOLUMES, VOLUME_COMMAND_NEXT, VOLUME_COMMAND_END);
    each_condition(base, [&](unsigned code, size_t at) {
        if (code == CONDITION_UNITS_IN_BOX) {
            box(at + 16);
        } else if (code == CONDITION_UNITS_NEAR_POINT) {
            least = (std::min)(least, 2 * std::sqrt(number(at + 16)));
        } else if (code == CONDITION_UNITS_NEAR_LISTED_POINT) {
            const size_t record =
                base.u32(at + 4) + CONDITION_RECORD_SIZE * base.u32(at + 8);
            least = (std::min)(least, 2 * number(record + 12));
        }
    });
    return least;
}

// The most places that Flash Step can have to keep on a map: each one that its
// events can ask whether the player is in, and the boxes that have the next map
// loaded.
int most_places(const ngb::content::Record &base)
{
    std::set<std::vector<unsigned>> places;
    each_condition(base, [&](unsigned code, size_t at) {
        // The first word can turn the question around. Then it is about all
        // that is outside.
        const auto add = [&](int words) {
            std::vector<unsigned> place{code};
            for (int i = 0; i < words; ++i) {
                place.push_back(base.u32(at + 4 * size_t(i)));
            }
            places.insert(place);
        };
        const bool within = base.u8(at);
        if (code == CONDITION_UNITS_IN_BOX && within) {
            add(10);
        } else if (code == CONDITION_UNITS_NEAR_POINT && within) {
            add(5);
        } else if (code == CONDITION_UNITS_NEAR_LISTED_POINT && within) {
            add(3);
        } else if (code == CONDITION_UNITS_HIT_BY_SEGMENT) {
            add(7);
        } else if (code == CONDITION_UNITS_VOLUME ||
                   code == CONDITION_UNITS_ROOM) {
            add(1);
        }
    });
    return int(places.size()) + LINK_BOXES;
}

void release_events()
{
    events_reset();
    map_file = nullptr;
    std::fill_n(map_sections, MAP_SECTIONS, nullptr);
}
} // namespace

// Load the events of every map on the disc. Nine files hold events in another
// numbering, with lower codes for EVENT_ACTIONS and EVENT_END, so the game's
// scan can miss them. Put another map's words after each file, as the heap can
// have them. The game must stop at such an event and take nothing from those
// words.
//
// Flash Step asks at points along its way whether a place would have noticed
// him, as the game does step by step. No place may fit between two of them, and
// it must have room for all of them.
void check_disc_events(const ngb::content::Disc &disc)
{
    constexpr unsigned after[] = {EVENT_CONDITIONS, EVENT_ACTIONS,
                                  EVENT_GROUP_UNRUN, EVENT_END};
    unsigned maps = 0, loaded = 0, missed = 0;
    float least = 1000;
    int most = 0;
    std::string names;
    const auto &files = disc.directory().files;
    for (size_t id = 0; id < files.size(); ++id) {
        if (files[id].kind != FILE_MAP || !files[id].size) {
            continue;
        }
        const auto source = disc_file(disc, id);
        auto base = ngb::content::PackView(source).entry(0).value();
        auto live = source;
        live.resize(source.size() + sizeof(after));
        std::memcpy(live.data() + source.size(), after, sizeof(after));
        auto *pack = reinterpret_cast<Pack *>(live.data());
        assert(map_file_relocate(pack, int(source.size())));
        map_file = reinterpret_cast<MapFile *>(pack);
        map_file_sections_resolve(map_sections, map_file);
        auto *offsets = map_sections[MAP_SECTION_EVENTS];
        assert(offsets);
        unsigned count = 0;
        for (; offsets[count]; ++count) {
            assert(count < EVENTS);
        }
        const size_t bad = missed_events(base).size();
        // Not one event of the other numbering reaches this game's end code.
        assert(!bad == !!scan(base, offsets[0], EVENT_END));
        bool complete = true;
        try {
            events_load(offsets);
        } catch (const std::runtime_error &) {
            complete = false;
        }
        assert(complete == !bad);
        for (unsigned i = 0; complete && i < count; ++i) {
            auto place = [&](const unsigned *words) {
                return FileAddress(words) - map_file_base();
            };
            assert(unsigned(events[i].offset) == offsets[i]);
            assert(place(events[i].conditions) ==
                   scan(base, offsets[i], EVENT_CONDITIONS));
            assert(place(events[i].actions) ==
                   scan(base, offsets[i], EVENT_ACTIONS));
        }
        if (complete) {
            least = (std::min)(least, narrowest_place(base));
            most = (std::max)(most, most_places(base));
            loaded += count;
            ++maps;
        } else {
            missed += bad;
            names += " " + std::to_string(id);
        }
        release_events();
        ngb::release_pack(pack);
    }
    std::printf("Loaded %u events from %u maps. Stopped at map files%s, where "
                "the scan finds no actions for %u events\n",
                loaded, maps, names.c_str(), missed);
    assert(loaded && missed);
    std::printf("The narrowest place that a map watches is %.2f m across, and "
                "no map watches more than %d\n",
                least, most);
    assert(least > ngb::flash::sample_step / ngb::flash::place_points);
    assert(most <= ngb::flash::areas_most);
}

// Synthetic. Start play on one of the maps that name such a file. map_change
// loads it, and the run must stop with a report that names the file and the
// event. check_stops.py reads the expected one from this output and goes
// through the maps.
void choose_event_start()
{
    struct Stop {
        unsigned short map;
        unsigned file, event;
    };
    std::vector<Stop> stops;
    for (unsigned short map = 0; map < MAP_IDS; ++map) {
        row_choices_reset();
        const auto file = map_row_file(map, MAP_ROW_FILE);
        if (file == FILE_KEY_NONE || file_kind(file) != FILE_MAP) {
            continue;
        }
        const auto bytes = disc_file(*mounted_disc, file);
        const auto missed =
            missed_events(ngb::content::PackView(bytes).entry(0).value());
        if (!missed.empty()) {
            stops.push_back({map, unsigned(file), missed.front()});
        }
    }
    const auto &stop = stops.at(event_stop_index);
    std::printf("Event stop %u of %zu: map %u, file %u, event %u\n",
                event_stop_index, stops.size(), stop.map, stop.file,
                stop.event);
    write_start(stop.map, STAGE_ID_NONE);
}

void check_event_stop()
{
    std::puts("The game ran on");
}
