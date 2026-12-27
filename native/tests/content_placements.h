#pragma once

#include "content/pack.h"
#include "event/action_codes.h"
#include "map/file.h"
#include "map/memory.h"
#include "map/placement_codes.h"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace ngb::content
{

// Advance past one complete instruction. Every consumer sees the same
// boundary, even when it ignores the instruction's effects.
struct MapCommand {
    uint32_t code;
    Record operands;
};

struct ChapterRange {
    int32_t first = INT32_MIN, last = INT32_MAX;
    bool contains(int32_t chapter) const
    {
        return first <= chapter && chapter <= last;
    }
};

struct Placement {
    bool start;
    uint16_t stage;
    ChapterRange chapters;
    Record bounds;
    uint32_t commands;
};

inline MapCommand instruction(Record data, size_t &at, uint32_t code,
                              unsigned words)
{
    auto operands = data.slice(at + 4, 4 * words);
    at += 4 + operands.size();
    return {code, operands};
}

inline MapCommand space_command(Record data, size_t &at)
{
    // src/map/file.h and room.cpp. Local and linked areas share a
    // stream with piece transforms. Even the unused direction has four words.
    static constexpr uint8_t sizes[] = {0, 2, 2, 2, 0, 2, 3, 3, 3, 4, 1, 1, 1,
                                        9, 1, 2, 2, 1, 9, 1, 9, 1, 9, 1, 0};
    static_assert(std::size(sizes) == (SPACE_COMMAND_END & 255) + 1);
    auto code = data.u32(at);
    if (code < SPACE_COMMAND_PIECE || code > SPACE_COMMAND_END) {
        data.fail(at, "unknown space command");
    }
    return instruction(data, at, code, sizes[code & 255]);
}

inline MapCommand placement_command(Record data, size_t &at)
{
    static constexpr uint8_t sizes[] = {0, 0, 0, 0, 0, 6, 9, 1, 2, 2, 1,
                                        1, 1, 3, 2, 3, 2, 7, 1, 2, 1, 1,
                                        2, 1, 1, 3, 2, 1, 4, 1, 1, 0};
    static_assert(std::size(sizes) == (PLACEMENT_END & 255) + 1);
    auto code = data.u32(at);
    switch (code) {
    case EVENT_ACTION_TEMPLATE_COLORING_SET:
        code = PLACEMENT_COLORING;
        break;
    case EVENT_ACTION_TEMPLATE_START_MOVE_SET:
        code = PLACEMENT_START_MOVE;
        break;
    case EVENT_ACTION_TEMPLATE_PLACE_AT:
        // Map 97 embeds this instruction at the starting position.
        return instruction(data, at, code, 3);
    case 0x84000001:
    case 0x8400000e:
        // Camera box and eye records can prefix a room placement.
        return instruction(data, at, code, 6);
    }
    if (code < PLACEMENT_REGION || code > PLACEMENT_END) {
        data.fail(at, "unknown placement");
    }
    return instruction(data, at, code, sizes[code & 255]);
}

// Pass zero for the player start. Later rows serve rooms, music and AI.
inline std::optional<Placement> next_placement(Record sections, size_t &at)
{
    bool start = at == 0;
    if (start) {
        at = sections.u32(4 * MAP_SECTION_PLACEMENTS);
    }
    if (!at || sections.i32(at) == PLACEMENT_TEST_END) {
        return {};
    }
    auto test = sections.u32(at);
    auto stage = sections.u16(at + 4);
    at += 4 * PLACEMENT_HEAD_WORDS;
    ChapterRange chapters;
    // The optional chapter precedes the box in map/placement.cpp.
    if (test >= PLACEMENT_IN_CHAPTER && test <= PLACEMENT_TO_CHAPTER) {
        int chapter = sections.i32(at);
        if (test != PLACEMENT_TO_CHAPTER) {
            chapters.first = chapter;
        }
        if (test != PLACEMENT_FROM_CHAPTER) {
            chapters.last = chapter;
        }
        at += 4;
    }
    auto bounds = sections.slice(at, 4 * PLACEMENT_BOX_WORDS);
    auto commands = sections.u32(at + bounds.size());
    at += 4 * PLACEMENT_TAIL_WORDS;
    return Placement{start, stage, chapters, bounds, commands};
}

} // namespace ngb::content

// Read the command positions in the serialized map independently of the
// fixed stride in map_memory_save and map_memory_restore_placements. Return
// byte offsets from the start of pack entry zero.
inline std::vector<size_t>
placement_command_offsets(ngb::content::Record sections)
{
    std::vector<size_t> offsets;
    size_t at = 0;
    while (ngb::content::next_placement(sections, at)) {
        if (offsets.size() == MAP_MEMORY_PLACEMENTS) {
            sections.fail(at - 4, "too many placements for map memory");
        }
        offsets.push_back(at - 4);
    }
    if (offsets.empty()) {
        sections.fail(at, "map memory requires a player placement");
    }
    return offsets;
}

struct PlacementCounts {
    unsigned total = 0, changed = 0;
};

// Only command offsets are mutable. Check every intervening word against
// the original data, even if the changed word could pass for a command.
inline PlacementCounts
read_placement_commands(ngb::content::Record original,
                        ngb::content::Record live,
                        std::span<int, MAP_MEMORY_PLACEMENTS> commands)
{
    PlacementCounts count;
    size_t word = original.u32(4 * MAP_SECTION_PLACEMENTS);
    for (auto command : placement_command_offsets(original)) {
        for (; word < command; word += 4) {
            if (live.u32(word) != original.u32(word)) {
                live.fail(word, "placement test, stage or bounds changed");
            }
        }
        const int value = live.i32(command);
        commands[count.total++] = value;
        count.changed += value != original.i32(command);
        word = command + 4;
    }
    if (live.i32(word) != original.i32(word)) {
        live.fail(word, "placement terminator changed");
    }
    return count;
}
