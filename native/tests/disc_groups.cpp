#include "disc_files.h"
#include "ai/group.h"
#include "ai/route.h"
#include "content/disc.h"
#include "content/pack.h"
#include "file/block.h"
#include "file/directory.h"
#include "file/load.h"
#include "group_bindings.h"
#include <cassert>
#include <cstdio>
#include <stdexcept>
#include <unordered_map>

namespace
{
using ngb::content::Record;

void check_lists(Record file, unsigned offset, auto **list)
{
    assert(bool(offset) == bool(list));
    if (offset) {
        size_t i = 0;
        for (; auto target = file.u32(offset + i * 4); ++i) {
            assert(static_cast<void *>(list[i]) ==
                   file.bytes().data() + target);
        }
        assert(!list[i]);
    }
}

void check_graph(Record file, unsigned at, RouteGraph *graph)
{
    assert(bool(at) == bool(graph));
    if (graph) {
        auto target = [&](unsigned i) {
            auto offset = file.u32(at + i * 4);
            return offset ? file.bytes().data() + offset : nullptr;
        };
        assert(static_cast<void *>(graph->areas) == target(0));
        assert(static_cast<void *>(graph->waypoints) == target(1));
        assert(static_cast<void *>(graph->edges) == target(2));
    }
}
} // namespace

void check_disc_groups(const ngb::content::Disc &disc)
{
    unsigned bound = 0, entries = 0, shared = 0, graphs = 0;
    const auto &files = disc.directory().files;
    for (size_t id = 0; id < files.size(); ++id) {
        if (files[id].kind != FILE_GROUPS || !files[id].size) {
            continue;
        }
        try {
            auto bytes = disc_file(disc, id);
            Record file(bytes, "groups");
            Load load{};
            load.file = id;
            load.start = FileAddress(bytes.data());
            load.end = load.start + bytes.size();
            load.size = bytes.size();
            assert(load_relocate(&load) == 10);
            auto key = reinterpret_cast<GroupSetup **>(bytes.data());
            auto directory = ngb::group_setups(key);
            std::unordered_map<unsigned, unsigned char **> tables;
            size_t i = 0;
            constexpr int fixture_id = 1;
            for (; auto at = file.u32(i * 4); ++i) {
                auto setup = directory[i];
                auto scripts = file.u32(at);
                check_lists(file, scripts, setup->scripts);
                check_lists(file, file.u32(at + 8), setup->formation_lists);
                check_lists(file, file.u32(at + 12), setup->facing_lists);
                check_graph(file, file.u32(at + 4), setup->route_graph);
                graphs += bool(setup->route_graph);
                if (scripts) {
                    auto [it, added] = tables.emplace(scripts, setup->scripts);
                    assert(it->second == setup->scripts);
                    shared += !added;
                }
                group_setup_take_from_file(key, fixture_id, i);
                auto *group = group_for_id(fixture_id);
                assert(group && group->state == GROUP_RUNNING &&
                       group->file == key);
                assert(group->scripts == setup->scripts &&
                       group->route_graph == setup->route_graph);
                assert(group->formation_lists == setup->formation_lists &&
                       group->facing_lists == setup->facing_lists);
                if (group->scripts) {
                    assert(group->at == group->scripts[0]);
                }
                // Isolate a request for an already stopped group. Its counters
                // and script position must survive a repeat of the same setup.
                group->state = GROUP_STOPPED;
                group->steps_up = 7;
                if (group->at) {
                    ++group->at;
                }
                auto cursor = group->at;
                group_setup_take_from_file(key, fixture_id, i);
                assert(group->state == GROUP_RUNNING && group->at == cursor &&
                       group->steps_up == 7);
                group_release(fixture_id);
                ++entries;
            }
            assert(!directory[i]);
            group_setup_missed = 0;
            group_setup_take_from_file(key, fixture_id, i);
            assert(group_setup_missed && !group_for_id(fixture_id)->state);
            group_setup_missed = 0;
            if (i) {
                group_setup_take_from_file(key, fixture_id, 0);
            }
            FileBlock block{};
            block.file = id;
            block.start = load.start;
            file_block_unload(&block);
            assert(!group_for_id(fixture_id)->state);
            ++bound;
        } catch (const std::exception &error) {
            throw std::runtime_error("group file " + std::to_string(id) + " " +
                                     error.what());
        }
    }
    std::printf(
        "Group files %u, setups %u, shared script lists %u, route graphs %u\n",
        bound, entries, shared, graphs);
    assert(bound && entries && shared && graphs);
}
