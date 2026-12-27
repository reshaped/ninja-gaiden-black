#include "disc_files.h"
#include "camera/rig.h"
#include "camera/script.h"
#include "camera/settings.h"
#include "content/disc.h"
#include "content/unit.h"
#include "character/file.h"
#include "character/blow.h"
#include "character/rule.h"
#include "character/reaction.h"
#include "character/transition_commands.h"
#include "content/pack.h"
#include "file/directory.h"
#include "file/load.h"
#include "game/world.h"
#include "math/matrix_stack.h"
#include "model/file.h"
#include "contact/mark.h"
#include "motion/motion.h"
#include "motion_bindings.h"
#include "object/state.h"
#include "object/command.h"
#include "object/drive.h"
#include "object/object.h"
#include "pack_bindings.h"
#include <cassert>
#include <cstdio>
#include <stdexcept>
#include <unordered_map>

extern unsigned short **motion_key_set_find(short key_set, unsigned char index);
extern short *motion_commands_find(unsigned short number, unsigned char index);
extern int request_script_start(Unit *, CameraRig *, unsigned short);
extern unsigned check_swarm_records(std::span<const std::byte> disc,
                                    ModelFile *file);

namespace
{
using ngb::content::PackView;
using ngb::content::Record;
struct Counts {
    unsigned objects{}, headers{}, bare{}, inherited{}, swarms{}, swarm_files{};
    unsigned packed{}, plain{}, sets{}, aliases{}, commands{}, units{},
        cameras{}, requests{}, contact_lists{}, absent_lists{}, characters{},
        present{}, absent{}, programs{}, groups{}, matched{}, traits{};
};

void check_character(Unit &slot, const PackView &source, Counts &n)
{
    auto data = source.bounded_entry(UNIT_OWN_FILE_DATA_FILE);
    assert(!unit_section(&slot, UNIT_TRANSITIONS));
    // A single test slot admits access. All selectors, order and termination
    // come from the mounted file. No actor is added to a running world.
    slot.family = UNIT_CHARACTER;
    slot.record = 0;
    auto **raw =
        static_cast<unsigned char ***>(unit_section(&slot, UNIT_TRANSITIONS));
    auto *groups =
        static_cast<ReactionGroup *>(unit_section(&slot, UNIT_REACTION_GROUPS));
    if (data) {
        ++n.characters;
        ngb::content::UnitView view(data->bytes());
        auto *base = data->bytes().data();
        assert(bool(raw) == bool(view.sections[UNIT_TRANSITIONS]));
        if (raw) {
            for (size_t i = 0; i < UNIT_TRANSITION_LISTS; ++i) {
                auto table = data->u32(view.sections[UNIT_TRANSITIONS] + i * 4);
                if (!table) {
                    assert(!raw[i]);
                    ++n.absent;
                    continue;
                }
                assert(raw[i]);
                ++n.present;
                size_t j = 0;
                for (; auto at = data->u32(table + 4 * j); ++j) {
                    assert(static_cast<void *>(raw[i][j]) == base + at);
                    ++n.programs;
                }
                assert(!raw[i][j]);
            }
            assert(unit_section(&slot, UNIT_TRANSITIONS) == raw);
        }
        assert(bool(groups) == bool(view.sections[UNIT_REACTION_GROUPS]));
        if (groups) {
            for (size_t i = 0; i < view.groups.size(); ++i) {
                auto &group = groups[i];
                const auto &g = view.groups[i];
                assert(group.part_key == g.part_key && group.side == g.side &&
                       group.stance == g.stance &&
                       group.unit_class == g.unit_class);
                assert(group.condition == g.condition &&
                       group.value == g.value);
                assert(static_cast<void *>(group.reactions) == base + g.offset);
                if (group.condition == UNIT_CONDITION_ALWAYS) {
                    Blow blow{};
                    blow.part_key = group.part_key;
                    blow.stance = group.stance;
                    blow.side = group.side;
                    blow.unit_class = group.unit_class;
                    assert(reaction_group_applies(&blow, &group, &slot));
                    if (group.part_key != REACTION_PART_KEY_ANY) {
                        blow.part_key ^= 1;
                        assert(!reaction_group_applies(&blow, &group, &slot));
                    }
                    ++n.matched;
                }
                ++n.groups;
            }
            assert(!groups[view.groups.size()].reactions);
        }
        if (auto at = view.sections[UNIT_TRAITS]) {
            for (; auto trait = data->u8(at); ++at) {
                assert(unit_has_trait(&slot, trait));
                ++n.traits;
            }
        }
    } else {
        assert(!raw && !groups);
    }
    slot.family = UNIT_NO_FAMILY;
    assert(!unit_section(&slot, UNIT_TRANSITIONS));
}

// Probe the first move of each object pack on an isolated source slot.
// Also query a shared rule on the next move, which has no new header.
void check_object(unsigned id, Record file, const PackView &pack, Counts &n)
{
    auto moves = pack.bounded_entry(1).value();
    auto &slot = units[0];
    auto &state = object_states[0];
    unit_reset(&slot);
    state = {};
    slot.family = UNIT_OBJECT;
    slot.record = 0;
    slot.file = reinterpret_cast<ModelFile *>(
        const_cast<std::byte *>(file.bytes().data()));
    ++n.objects;
    auto bind = [&](unsigned move) {
        slot.move = move;
        auto at = moves.u32(move * 4);
        assert(at);
        auto *previous = state.rules;
        object_state_bind_move(&slot);
        if (moves.u32(at) & OBJECT_MOVE_RULES) {
            assert(state.rules && state.rules->flags == moves.i32(at));
            assert(state.rules->offset == moves.i32(at + 4));
            at += 8;
            ++n.headers;
        } else {
            assert(state.rules == previous);
            ++n.bare;
            n.inherited += previous != nullptr;
        }
        assert(reinterpret_cast<const std::byte *>(state.drive) ==
               moves.bytes().data() + at);
        assert(state.drive->kind == moves.i32(at));
        assert(*state.setup == moves.i32(at + 16) &&
               *state.features == moves.i32(at + 32));
        assert(state.transitions->op == moves.i32(at + 48));
    };
    if (moves.u32(4)) {
        bind(1);
    }
    if (id == 1079) {
        auto *head = state.rules;
        assert(head && moves.i32(head->offset) == RULE_TOUCH_PREFERRED);
        assert(object_is_touch_preferred(0) == 1 &&
               object_is_look_target(0) == 0);
        int answer = -1;
        object_rules_answer(RULE_LOOK_TARGET, &answer, head, &slot);
        assert(answer == -1);
        bind(2);
        assert(head == state.rules && object_is_touch_preferred(0) == 1);
        bind(1);
        assert(head == state.rules);
    }
    state = {};
    unit_reset(&slot);
}

void check_unit(Record file, const PackView &source, Counts &n)
{
    auto data = source.bounded_entry(UNIT_OWN_FILE_CAMERA);
    auto &slot = units[0];
    slot.file = reinterpret_cast<ModelFile *>(
        const_cast<std::byte *>(file.bytes().data()));
    auto contacts = source.bounded_entry(UNIT_OWN_FILE_CONTACTS);
    for (unsigned i = 0; i < CONTACT_LISTS; ++i) {
        auto table = contacts ? contacts->u32(4) : 0;
        auto offset = table ? contacts->u32(table + 4 * i) : 0;
        auto *ops = unit_contact_ops(&slot, i);
        if (offset) {
            assert(static_cast<void *>(ops) ==
                   contacts->bytes().data() + offset);
            ++n.contact_lists;
        } else {
            assert(!ops);
            ++n.absent_lists;
        }
    }
    auto camera = ngb::unit_camera(&slot.file->pack);
    assert(bool(data) == bool(camera));
    if (camera) {
        ++n.cameras;
        assert(bool(camera->script_program) == bool(data->u32(0)) &&
               bool(camera->request_scripts) == bool(data->u32(4)) &&
               bool(camera->settings) == bool(data->u32(8)));
        if (camera->request_scripts) {
            auto table = data->u32(4);
            unsigned j = 0;
            for (; data->u32(table + 4 * j); ++j) {
                auto code = data->bytes().data() + data->u32(table + 4 * j);
                assert(static_cast<void *>(camera->request_scripts[j]) == code);
            }
            assert(!camera->request_scripts[j]);
        }
        if (camera->settings) {
            auto table = data->u32(8);
            unsigned j = 0;
            for (; data->u32(table + 4 * j); ++j) {
                assert(static_cast<void *>(camera->settings[j]) ==
                       data->bytes().data() + data->u32(table + 4 * j));
            }
            assert(!camera->settings[j]);
        }
    }
    if (!camera || !camera->script_program || camera->request_scripts) {
        auto &rig = camera_system.rigs[camera_system.current];
        int result = request_script_start(&slot, &rig, 0);
        assert(bool(result) == bool(camera && camera->script_program &&
                                    camera->request_scripts[0]));
        if (result) {
            assert(camera_request_script.unit == &slot &&
                   camera_request_script.program == camera->script_program);
            assert(camera_request_script.pc == camera->request_scripts[0]);
            ++n.requests;
        }
        camera_request_script = {};
    }
    check_character(slot, source, n);
    slot.file = nullptr;
    ++n.units;
}

void check_motion(Record file, const std::optional<PackView> &packed, Counts &n)
{
    auto base = const_cast<std::byte *>(file.bytes().data());
    auto keys = file;
    if (packed) {
        keys = packed->bounded_entry(0).value();
        auto body = packed->bounded_entry(1).value();
        units[0].motion_file = reinterpret_cast<ModelFile *>(base);
        unsigned i = 0;
        for (; auto word = body.u32(i * 4); ++i) {
            if (i < MOTION_PARTNER_FIRST) {
                assert(static_cast<void *>(motion_commands_find(i, 0)) ==
                       body.bytes().data() + word);
            }
            ++n.commands;
        }
        assert(!ngb::motion_command(base, i));
        ++n.packed;
    } else {
        ++n.plain;
    }
    auto table = ngb::motion_key_sets(base);
    std::unordered_map<uint32_t, unsigned short **> lists;
    unsigned i = 0;
    for (; auto offset = keys.u32(i * 4); ++i) {
        ++n.sets;
        if (packed && i < MOTION_COMMON_FIRST) {
            assert(motion_key_set_find(i, 0) == table[i]);
        }
        auto [it, fresh] = lists.try_emplace(offset, table[i]);
        if (!fresh) {
            assert(it->second == table[i]);
            ++n.aliases;
            continue;
        }
        unsigned j = 0;
        for (; auto word = keys.u32(offset + 4 * j); ++j) {
            assert(static_cast<void *>(table[i][j]) ==
                   keys.bytes().data() + word);
        }
        assert(!table[i][j]);
    }
    assert(!table[i]);
    units[0].motion_file = nullptr;
}
} // namespace
void check_disc_motion(const ngb::content::Disc &disc)
{
    // The camera's requests turn matrices on the stack.
    matrix_stack_reset();
    unit_reset(&units[0]);
    camera_system_reset(&camera_system);
    Counts n;
    const auto &files = disc.directory().files;
    for (size_t id = 0; id < files.size(); ++id) {
        auto kind = files[id].kind;
        if (!files[id].size ||
            (kind != FILE_MOTION_KEY_SETS && kind != FILE_MOTIONS &&
             kind != FILE_UNIT && kind != FILE_PACK_14)) {
            continue;
        }
        try {
            auto bytes = disc_file(disc, id);
            Record data(bytes, "file");
            std::optional<PackView> source;
            if (kind != FILE_MOTION_KEY_SETS) {
                source.emplace(bytes);
            }
            Load load{};
            load.file = id;
            load.start = FileAddress(bytes.data());
            load.end = load.start + bytes.size();
            load.size = bytes.size();
            auto result = load_relocate(&load);
            if (kind == FILE_PACK_14) {
                assert(result == 7);
                check_object(id, data, *source, n);
                if (auto found = check_swarm_records(
                        disc_file(disc, id),
                        reinterpret_cast<ModelFile *>(bytes.data()))) {
                    n.swarms += found;
                    ++n.swarm_files;
                }
            } else if (kind == FILE_UNIT) {
                assert(result == 5);
                check_unit(data, *source, n);
            } else {
                assert(result == (kind == FILE_MOTIONS ? 4 : 3));
                check_motion(data, source, n);
            }
            FileBlock block{};
            block.file = load.file;
            block.start = load.start;
            file_block_unload(&block);
        } catch (const std::exception &error) {
            throw std::runtime_error("file " + std::to_string(id) + " " +
                                     error.what());
        }
    }
    assert(n.objects && n.headers && n.bare && n.inherited);
    std::printf("Object packs=%u headers=%u bare=%u inherited=%u\n", n.objects,
                n.headers, n.bare, n.inherited);
    std::printf("Swarms=%u in %u object files\n", n.swarms, n.swarm_files);
    assert(n.swarms == 4 && n.swarm_files == 2);
    std::printf("Character files=%u lists=%u absent=%u programs=%u groups=%u "
                "unconditional=%u traits=%u\n",
                n.characters, n.present, n.absent, n.programs, n.groups,
                n.matched, n.traits);
    assert(n.characters && n.present && n.absent && n.programs && n.groups &&
           n.matched && n.traits);
    std::printf("Source contact lists present=%u absent=%u\n", n.contact_lists,
                n.absent_lists);
    assert(n.contact_lists && n.absent_lists);
    assert(n.packed && n.plain && n.aliases && n.commands &&
           n.units > n.cameras && n.cameras >= n.requests && n.requests);
    std::printf("Motion packs=%u standalone=%u sets=%u repeated lists=%u "
                "commands=%u unit files=%u cameras=%u requests started=%u\n",
                n.packed, n.plain, n.sets, n.aliases, n.commands, n.units,
                n.cameras, n.requests);
}
