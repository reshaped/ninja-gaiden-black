#include "disc_files.h"
#include "content/disc.h"
#include "content/map.h"
#include "content/pack.h"
#include "content_placements.h"
#include "event/action_codes.h"
#include "file/directory.h"
#include "file/rows.h"
#include "map/file.h"
#include "map/map.h"
#include "map/placement_codes.h"
#include "scene/blocks.h"
#include "scene/command_codes.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <exception>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>

namespace
{
struct Scan {
    unsigned selectors = 0;
    std::set<unsigned> files;
    unsigned commands = 0;
    unsigned waits = 0;
    unsigned saves = 0, restores = 0;
    unsigned scenes_with_fog = 0, scenes_with_lights = 0,
             scenes_with_programs = 0;
    unsigned placed_sounds = 0;
    size_t placements = 0, most = 0, music = 0;
    std::array<unsigned, SCENE_COMMAND_CODES> uses{};
    std::array<unsigned, SCENE_WAIT_STAGE_FILES + 1> modes{};
    std::set<std::pair<unsigned, unsigned>> pairs;
};

// The saved game has one MapMemory for each ID in the data file's map list.
// Check every difficulty and mission file, including maps shared by rows.
void check_memories(const ngb::content::Disc &disc,
                    const std::vector<size_t> &counts, bool detail)
{
    const DiscTables tables(disc);
    for (const auto &row : tables.load_step_files) {
        auto bytes = disc_file(disc, row[0]);
        auto name = "data file " + std::to_string(row[0]);
        ngb::content::Record data(bytes, name);
        size_t header = data.u32(offsetof(DataFile, header));
        size_t maps = data.u32(header + offsetof(DataHeader, maps));
        size_t tables = data.u32(offsetof(DataFile, row_tables));
        size_t count = 0;
        for (; data.u16(maps + 2 * count) < MAP_NONE; ++count) {
            size_t at = maps + 2 * count;
            if (count == MAP_MEMORIES) {
                data.fail(at, "too many remembered maps");
            }
            unsigned map = data.u16(at);
            bool added = map >= MAP_ROWS_FIXED;
            auto table = added ? ROW_TABLE_MAPS_ADDED : ROW_TABLE_MAPS;
            size_t base = data.u32(tables + 4 * table);
            unsigned index = added ? map - MAP_ROWS_FIXED : map;
            auto file =
                data.u16(base + index * sizeof(MapFileRow) + 2 * MAP_ROW_FILE);
            if (file >= counts.size() || !counts[file]) {
                data.fail(at, "no placements for map " + std::to_string(map));
            }
            if (detail) {
                std::fprintf(stderr, "%s map %u file %u placements %zu\n",
                             name.c_str(), map, file, counts[file]);
            }
        }
        if (!count || data.u16(maps + 2 * count) != MAP_NONE) {
            data.fail(maps, "missing or unterminated map list");
        }
        std::fprintf(stderr, "%s remembers %zu of %u maps\n", name.c_str(),
                     count, MAP_MEMORIES);
    }
}

size_t placements(Scan &scan, ngb::content::Record sections, size_t file,
                  bool detail)
{
    const auto commands = placement_command_offsets(sections);
    size_t row = sections.u32(4 * MAP_SECTION_PLACEMENTS);
    for (auto command : commands) {
        auto test = sections.u32(row);
        if (test >= PLACEMENT_IN_CHAPTER && test <= PLACEMENT_TO_CHAPTER) {
            sections.fail(row, "chapter predicate " + std::to_string(test) +
                                   (command == commands.front()
                                        ? " in the player placement"
                                        : " in a later placement"));
        }
        if (auto start = sections.u32(command)) {
            auto code = sections.u32(start);
            scan.music +=
                code >= PLACEMENT_REGION && code <= PLACEMENT_REGION_MUSIC;
        }
        if (detail) {
            std::fprintf(stderr, "map file %zu row %zu command word %zu\n",
                         file, row / 4, command / 4);
        }
        row = command + 4;
    }
    scan.placements += commands.size();
    scan.most = std::max(scan.most, commands.size());
    return commands.size();
}

// A sound that a script starts at a place. The number of a stream has the
// highest bit, as SOUND_STREAM in sound/play.h. A stream with a place needs a
// buffer that stream_buffer.cpp does not have.
void placed_sound(Scan &scan, const ngb::content::Record &from, size_t at)
{
    if (from.u32(at) >> 31) {
        from.fail(at, "a stream sound with a place");
    }
    ++scan.placed_sounds;
}

void scene(Scan &scan, const ngb::content::Disc &disc, const DiscTables &tables,
           unsigned index, bool detail)
{
    auto file = tables.scene_script_files.at(index);
    if (file == UINT16_MAX) {
        return;
    }
    ++scan.selectors;
    scan.files.insert(file);
    auto bytes = disc_file(disc, file);
    ngb::content::PackView pack(bytes);
    auto block = pack.find(SCENE_BLOCK_COMMANDS);
    if (!block) {
        throw std::runtime_error("missing command block");
    }
    scan.scenes_with_fog += pack.find(SCENE_BLOCK_FOG).has_value();
    scan.scenes_with_lights += pack.find(SCENE_BLOCK_LIGHTING).has_value();
    scan.scenes_with_programs +=
        pack.find(SCENE_BLOCK_STAGED_PROGRAMS).has_value();
    auto &sizes = tables.scene_command_sizes;
    size_t at = 0;
    unsigned prior = SCENE_COMMAND_CODES;
    for (;;) {
        auto code = block->u16(at);
        if (code >= sizes.size() || sizes[code] < 2 || sizes[code] % 2) {
            block->fail(at, "invalid command or size");
        }
        auto cmd = block->slice(at, sizes[code]);
        ++scan.commands;
        ++scan.uses.at(code);
        scan.pairs.emplace(prior, code);
        prior = code;
        if (detail) {
            std::printf("%u\t%u\t%zu\t%u\t%u\t%u\n", index, file, at, code,
                        sizes[code], cmd.size() >= 4 ? cmd.u16(2) : 0);
        }
        if (code == SCENE_COMMAND_WAIT) {
            auto mode = cmd.u16(2);
            if (mode >= scan.modes.size()) {
                block->fail(at, "unrecognized wait mode");
            }
            ++scan.modes[mode];
            ++scan.waits;
        }
        if (code == SCENE_COMMAND_SNAPSHOT) {
            scan.saves += cmd.u16(2) == SCENE_SNAPSHOT_SAVE;
            scan.restores += cmd.u16(2) == SCENE_SNAPSHOT_RESTORE;
        }
        if (code == SCENE_COMMAND_UNIT_SOUND) {
            placed_sound(scan, cmd, 8);
        }
        if (code == SCENE_COMMAND_UNIT_POINT_SOUND) {
            placed_sound(scan, cmd, 12);
        }
        if (code == SCENE_COMMAND_END) {
            break;
        }
        at += sizes[code];
    }
    auto camera = tables.scene_camera_files.at(index);
    if (camera != UINT16_MAX && disc_file(disc, camera).empty()) {
        throw std::runtime_error("empty camera file");
    }
}

void run(const ngb::content::Disc &disc, bool detail)
{
    Scan scan;
    const DiscTables tables(disc);
    for (unsigned i = 0; i < tables.scene_script_files.size(); ++i) {
        try {
            scene(scan, disc, tables, i, detail);
        } catch (const std::exception &error) {
            throw std::runtime_error(
                "scene " + std::to_string(i) + " file " +
                std::to_string(tables.scene_script_files[i]) + " " +
                error.what());
        }
    }
    unsigned distinct = 0;
    for (auto n : scan.uses) {
        distinct += n != 0;
    }
    std::fprintf(stderr,
                 "Decoded %u selectors, %zu files, %u commands, %u codes, "
                 "%zu ordered pairs, %u waits, %u action waits\n",
                 scan.selectors, scan.files.size(), scan.commands, distinct,
                 scan.pairs.size(), scan.waits, scan.modes[SCENE_WAIT_ACTION]);
    std::fprintf(
        stderr, "Snapshot saves=%u restores=%u, fog=%u lighting=%u staged=%u\n",
        scan.saves, scan.restores, scan.scenes_with_fog,
        scan.scenes_with_lights, scan.scenes_with_programs);
    if (!scan.selectors || !scan.waits) {
        throw std::runtime_error("missing script or wait coverage");
    }
    unsigned maps = 0, groups = 0, fogs = 0;
    const auto &files = disc.directory().files;
    std::vector<size_t> counts(files.size());
    for (size_t i = 0; i < files.size(); ++i) {
        if (files[i].kind != FILE_MAP || !files[i].size) {
            continue;
        }
        try {
            auto bytes = disc_file(disc, static_cast<uint16_t>(i));
            auto lights = ngb::content::map_lighting(bytes);
            ++maps;
            groups += lights.groups.size() + lights.unit_groups.size();
            fogs += lights.fog.has_value();
            const ngb::content::PackView pack(bytes);
            counts[i] =
                placements(scan, pack.bounded_entry(0).value(), i, detail);
            // No other word of the sections looks like one of these codes.
            const auto sections = pack.entry(0).value();
            for (size_t at = 0; at + 8 <= sections.size(); at += 4) {
                const auto code = sections.u32(at);
                if (code == EVENT_ACTION_SOUND_PLAY_AT ||
                    code == EVENT_ACTION_SOUND_PLAY_ON_UNIT) {
                    placed_sound(scan, sections, at + 4);
                }
            }
        } catch (const std::exception &error) {
            throw std::runtime_error("map file " + std::to_string(i) + " " +
                                     error.what());
        }
    }
    check_memories(disc, counts, detail);
    std::fprintf(stderr,
                 "%zu placements (%zu music), at most %zu of %u per map, "
                 "no chapter predicates\n",
                 scan.placements, scan.music, scan.most, MAP_MEMORY_PLACEMENTS);
    std::fprintf(stderr,
                 "Decoded %u maps, %u lighting groups and %u default fogs\n",
                 maps, groups, fogs);
    std::fprintf(stderr, "%u sounds of the scripts have a place, no stream\n",
                 scan.placed_sounds);
    if (!maps || !groups || !fogs || !scan.placed_sounds) {
        throw std::runtime_error("missing map, lighting or fog coverage");
    }
}
} // namespace

int main(int argc, char **argv)
{
    if (argc < 2 || argc > 3 ||
        (argc == 3 && std::string_view(argv[2]) != "--details")) {
        std::fprintf(stderr, "usage: content_corpus DISC_ROOT [--details]\n");
        return 2;
    }
    try {
        run(ngb::content::Disc(argv[1]), argc == 3);
    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
