#include "group_bindings.h"
#include "bound.h"
#include "ai/group.h"
#include "ai/route.h"
#include "content/pack.h"
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace ngb
{
namespace
{
using content::Record;
static_assert(sizeof(RouteArea) == 112 && sizeof(RouteEdge) == 4 &&
              sizeof(Vector) == 16);

template <class T> T *target(Record data, uint32_t offset)
{
    if (!offset) {
        return nullptr;
    }
    auto p =
        const_cast<std::byte *>(data.slice(offset, sizeof(T)).bytes().data());
    if (uintptr_t(p) % alignof(T)) {
        data.fail(offset, "unaligned group target");
    }
    return reinterpret_cast<T *>(p);
}

template <class T> struct Lists {
    std::unordered_map<uint32_t, std::vector<T *>> entries;
    T **resolve(Record data, uint32_t offset)
    {
        if (!offset) {
            return nullptr;
        }
        auto [it, fresh] = entries.try_emplace(offset);
        if (fresh) {
            auto &list = it->second;
            for (size_t at = offset; auto entry = data.u32(at); at += 4) {
                list.push_back(target<T>(data, entry));
            }
            list.push_back(nullptr);
        }
        return it->second.data();
    }
};

struct GroupFile {
    std::vector<GroupSetup *> entries;
    std::unordered_map<uint32_t, GroupSetup> setups;
    std::unordered_map<uint32_t, RouteGraph> graphs;
    Lists<unsigned char> scripts;
    Lists<Vector> points;

    explicit GroupFile(Record data)
    {
        for (size_t at = 0; auto position = data.u32(at); at += 4) {
            auto [it, added] = setups.try_emplace(position);
            auto &setup = it->second;
            entries.push_back(&setup);
            if (!added) {
                continue;
            }
            auto row = data.slice(position, 16);
            setup.scripts = scripts.resolve(data, row.u32(0));
            if (auto offset = row.u32(4)) {
                auto graph = data.slice(offset, 20);
                auto &route = graphs[offset];
                route.areas = target<RouteArea>(data, graph.u32(0));
                route.waypoints = target<Vector>(data, graph.u32(4));
                route.edges = target<RouteEdge>(data, graph.u32(8));
                // Unused fields stay as packed offsets.
                route.unk_c[0] = graph.i32(12);
                route.unk_c[1] = graph.i32(16);
                setup.route_graph = &route;
            }
            setup.formation_lists = points.resolve(data, row.u32(8));
            setup.facing_lists = points.resolve(data, row.u32(12));
        }
        entries.push_back(nullptr);
    }
};
thread_local std::unordered_map<void *, GroupFile> bound;
} // namespace

void bind_groups(void *block, int bytes)
{
    Record data(
        {static_cast<std::byte *>(block), bytes > 0 ? size_t(bytes) : 0},
        "group setup");
    if (!bound.try_emplace(block, data).second) {
        throw std::runtime_error("group directory still bound");
    }
}
GroupSetup **group_setups(void *block)
{
    return find_bound(bound, block, "group setup").entries.data();
}
void release_groups(void *block)
{
    if (!bound.erase(block)) {
        throw std::runtime_error("group directory already released");
    }
}
} // namespace ngb
