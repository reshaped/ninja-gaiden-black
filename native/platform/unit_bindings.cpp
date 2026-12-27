#include "unit_bindings.h"
#include "bound.h"
#include "content/unit.h"
#include "character/file.h"
#include "character/keyed_record.h"
#include "character/reaction.h"
#include "character/rule.h"
#include "file/pack.h"
#include <algorithm>
#include <memory>
#include <stdexcept>
#include <unordered_map>

namespace ngb
{
namespace
{
using content::Record;
using content::UnitView;
static_assert(sizeof(UnitFile) == UNIT_SECTIONS * sizeof(void *));
static_assert(sizeof(Move) == 12 && sizeof(MoveClass) == 4);
static_assert(sizeof(UnitRule) == 32 && sizeof(ListedAction) == 2);
static_assert(sizeof(Reaction) == 16 &&
              offsetof(ReactionGroup, reactions) == 8);
static_assert(sizeof(ReactionGroup) == sizeof(GroupReactions));
static_assert(offsetof(GroupReactionsTable, groups) == 8);

// Only pointer directories expand. Programs and records remain in the
// original writable allocation, including repeated references to one record.
struct Character {
    UnitFile file{};
    std::array<UnitRuleRange, UNIT_RULE_KINDS> ranges{};
    std::array<unsigned char **, UNIT_TRANSITION_LISTS> lists{};
    std::array<std::vector<unsigned char *>, UNIT_TRANSITION_LISTS> programs;
    std::vector<unsigned short *> moves;
    std::vector<ListedAction *> actions;
    std::vector<ReactionGroup> groups;
    std::array<void *, UNIT_FILE_TABLES> tables{};
    std::vector<unsigned char *> decisions;
    std::unordered_map<void *, void *> origins;

    template <class T> static T *pointer(Record raw, uint32_t offset)
    {
        if (!offset) {
            return nullptr;
        }
        auto *p = const_cast<std::byte *>(
            raw.slice(offset, sizeof(T)).bytes().data());
        if (uintptr_t(p) % alignof(T)) {
            raw.fail(offset, "misaligned character record");
        }
        return reinterpret_cast<T *>(p);
    }

    template <class T>
    T **directory(Record raw, uint32_t table,
                  const std::vector<uint32_t> &entries, std::vector<T *> &out)
    {
        if (!table) {
            return nullptr;
        }
        out.reserve(entries.size() + 1);
        for (auto offset : entries) {
            out.push_back(pointer<T>(raw, offset));
        }
        out.push_back(nullptr);
        origins.emplace(out.data(), pointer<unsigned>(raw, table));
        return out.data();
    }

    explicit Character(Record raw)
    {
        UnitView view(raw.bytes());
        const auto &s = view.sections;
        file.moves = pointer<Move>(raw, s[UNIT_MOVES]);
        file.move_classes = pointer<MoveClass>(raw, s[UNIT_MOVE_CLASSES]);
        file.slot_moves = pointer<unsigned short>(raw, s[UNIT_SLOT_MOVES]);
        file.rules = pointer<UnitRule>(raw, s[UNIT_RULES]);
        if (file.rules) {
            auto rules = view.program(s[UNIT_RULES]);
            for (size_t i = 0; rules.u8(i); i += sizeof(UnitRule)) {
                rules.slice(i, sizeof(UnitRule));
            }
        }
        if (s[UNIT_RULE_RANGES]) {
            file.rule_ranges = ranges.data();
        }
        file.traits = pointer<unsigned char>(raw, s[UNIT_TRAITS]);
        if (file.traits) {
            auto traits = view.program(s[UNIT_TRAITS]);
            for (size_t i = 0; traits.u8(i); ++i) {
            }
        }
        if (auto start = s[UNIT_TRANSITIONS]) {
            for (size_t i = 0; i < lists.size(); ++i) {
                auto offset = view.transition_tables[i];
                auto previous =
                    std::find(view.transition_tables.begin(),
                              view.transition_tables.begin() + i, offset);
                auto j = size_t(previous - view.transition_tables.begin());
                lists[i] = j < i ? lists[j]
                                 : directory(raw, offset, view.transitions[i],
                                             programs[i]);
            }
            file.transitions = lists.data();
            origins.emplace(file.transitions, pointer<unsigned>(raw, start));
        }
        file.move_lists = directory(raw, s[UNIT_MOVE_LISTS], view.moves, moves);
        file.action_lists =
            directory(raw, s[UNIT_ACTION_LISTS], view.actions, actions);
        file.strikes = pointer<Strike>(raw, s[UNIT_STRIKES]);
        if (auto start = s[UNIT_REACTION_GROUPS]) {
            groups.reserve(view.groups.size() + 1);
            for (const auto &g : view.groups) {
                groups.push_back({g.part_key, g.side, g.stance, g.unit_class,
                                  g.condition, g.value,
                                  pointer<Reaction>(raw, g.offset)});
            }
            groups.emplace_back();
            file.reaction_groups = groups.data();
            origins.emplace(file.reaction_groups,
                            pointer<unsigned>(raw, start));
        }
        file.hits = pointer<UnitHit>(raw, s[UNIT_HITS]);
        file.hold_rules = reinterpret_cast<HoldRule *>(
            pointer<unsigned>(raw, s[UNIT_HOLD_RULES]));
        file.state_scales = pointer<UnitStateScale>(raw, s[UNIT_STATE_SCALES]);
        file.keyed_records = pointer<KeyedRecord>(raw, s[UNIT_KEYED_RECORDS]);
        if (s[UNIT_TABLES]) {
            for (size_t i = 0; i < tables.size(); ++i) {
                tables[i] = pointer<unsigned char>(raw, view.tables[i]);
            }
            file.tables = tables.data();
        }
        file.decisions = reinterpret_cast<int *>(
            directory(raw, s[UNIT_DECISIONS], view.decisions, decisions));
    }
};

struct MountedCharacter {
    std::optional<Record> data;
    std::unique_ptr<Character> live;
};

thread_local std::unordered_map<Pack *, MountedCharacter> characters;
} // namespace

void bind_character(Pack *pack, const content::PackView &view)
{
    auto data = view.bounded_entry(UNIT_OWN_FILE_DATA_FILE);
    if (!characters.try_emplace(pack, MountedCharacter{data, nullptr}).second) {
        throw std::runtime_error("character file is still bound");
    }
}

void release_character(Pack *pack)
{
    if (!characters.erase(pack)) {
        throw std::runtime_error("releasing an unbound character file");
    }
}

UnitFile *unit_data_file(Pack *pack, bool *first)
{
    auto &entry = find_bound(characters, pack, "character");
    *first = !entry.live;
    if (!entry.data) {
        return nullptr;
    }
    if (*first) {
        entry.live = std::make_unique<Character>(*entry.data);
    }
    return &entry.live->file;
}

// Source validators compare program addresses with the original directory,
// never with the separate allocation that now holds its native pointers.
void *packed_directory(void *native)
{
    for (auto &[pack, entry] : characters) {
        if (entry.live) {
            const auto &origins = entry.live->origins;
            if (auto found = origins.find(native); found != origins.end()) {
                return found->second;
            }
        }
    }
    throw std::runtime_error("unbound character directory");
}
} // namespace ngb
