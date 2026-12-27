// Compare two runs by the game state they reach. NGB_TEST_TRACE=n prints one
// line every n turns. Without it nothing here runs.
#include "character/info.h"
#include "event/event.h"
#include "file/load.h"
#include "system/main.h"
#include "unit/unit.h"
#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

extern "C" int ngb_game_rand();
extern "C" void ngb_game_srand(unsigned seed);

namespace
{
// Hash values and indices. Leave out pointers, which change with every
// launch.
struct Hash {
    uint64_t value = 14695981039346656037U;

    void add(const void *data, size_t bytes)
    {
        auto *at = static_cast<const unsigned char *>(data);
        for (size_t i = 0; i < bytes; i += sizeof(uint64_t)) {
            uint64_t word = 0;
            std::memcpy(&word, at + i, (std::min)(sizeof(word), bytes - i));
            value = (value ^ word) * 1099511628211U;
            value ^= value >> 32;
        }
    }

    template <class T> void add(const T &item)
    {
        add(&item, sizeof(item));
    }
};

// The matrices are apart, in hash_poses. The source never sets the fourth
// float of a contact's normal or direction, nor reads it.
uint64_t hash_units()
{
    Hash hash;
    constexpr size_t poses = sizeof(Unit::matrices);
    static_assert(!offsetof(Unit, matrices));
    constexpr size_t contacts = offsetof(Unit, contacts);
    constexpr size_t after = offsetof(Unit, light);
    constexpr size_t pointers = offsetof(Unit, motion_file);
    constexpr size_t rest = offsetof(Unit, scale);
    static_assert(after == contacts + sizeof(Unit::contacts));
    static_assert(rest ==
                  offsetof(Unit, part_nodes) + sizeof(Unit::part_nodes));
    for (const auto &unit : units) {
        hash.add(reinterpret_cast<const char *>(&unit) + poses,
                 contacts - poses);
        for (auto kept : unit.contacts) {
            for (auto &point : kept.points) {
                point.normal.w = 0.0F;
            }
            for (auto &pair : kept.pairs) {
                pair.direction.w = 0.0F;
            }
            hash.add(kept);
        }
        hash.add(&unit.light, pointers - after);
        hash.add(&unit.scale, sizeof(unit) - rest);
    }
    return hash.value;
}

uint64_t hash_poses()
{
    Hash hash;
    for (const auto &unit : units) {
        hash.add(unit.matrices);
    }
    return hash.value;
}

// The two normals below a character have the same unset fourth float.
uint64_t hash_infos()
{
    Hash hash;
    for (auto info : character_infos) {
        info.stage_normal.w = info.unit_normal.w = 0.0F;
        hash.add(info);
    }
    return hash.value;
}

uint64_t hash_events()
{
    Hash hash;
    constexpr size_t rest = offsetof(Event, action_steps);
    for (const auto &event : events) {
        hash.add(event.offset);
        hash.add(&event.action_steps, sizeof(event) - rest);
    }
    return hash.value;
}

uint64_t hash_loads()
{
    Hash hash;
    for (const auto &request : load_queue.requests) {
        hash.add(request.file);
        hash.add(request.state);
        hash.add(request.kind);
    }
    hash.add(load_queue.head);
    hash.add(load_queue.tail);
    hash.add(load_current.file);
    hash.add(load_current.active);
    return hash.value;
}

constexpr unsigned factor = 214013, increment = 2531011;

unsigned interval()
{
    const char *text = std::getenv("NGB_TEST_TRACE");
    return text ? unsigned(std::strtoul(text, nullptr, 10)) : 0;
}
} // namespace

// The source keeps its seed private. Four draws identify the seed they came
// from, except for the top bit, which no draw depends on. Put it back so the
// game's next draw is the one it would have made.
unsigned read_seed()
{
    constexpr unsigned inverse = 3115528533;
    static_assert(factor * inverse == 1);
    unsigned draws[4];
    for (auto &draw : draws) {
        draw = unsigned(ngb_game_rand());
    }
    unsigned found = 0, seed = 0;
    for (unsigned low = 0; low < 0x10000; ++low) {
        const unsigned first = draws[0] << 16 | low;
        unsigned next = first;
        bool same = true;
        for (unsigned i = 1; i < 4 && same; ++i) {
            next = next * factor + increment;
            same = (next >> 16 & 0x7fff) == draws[i];
        }
        if (same) {
            seed = (first - increment) * inverse & 0x7fffffff;
            ++found;
        }
    }
    assert(found == 1);
    ngb_game_srand(seed);
    return seed;
}

// The seed that read_seed finds after one more draw.
unsigned next_seed(unsigned seed)
{
    return (seed * factor + increment) & 0x7fffffff;
}

void trace_turn()
{
    static const unsigned every = interval();
    static unsigned turn;
    if (!every || ++turn % every) {
        return;
    }
    const auto *at = units[0].position;
    std::fprintf(
        stderr,
        "Trace %u seed %08x units %016llx poses %016llx infos %016llx events "
        "%016llx loads %016llx blanks %d busy %g %g player %a %a %a\n",
        turn, read_seed(), (unsigned long long)hash_units(),
        (unsigned long long)hash_poses(), (unsigned long long)hash_infos(),
        (unsigned long long)hash_events(), (unsigned long long)hash_loads(),
        system_state.vertical_blanks, system_state.cpu_load,
        system_state.gpu_load, at[0], at[1], at[2]);
}
