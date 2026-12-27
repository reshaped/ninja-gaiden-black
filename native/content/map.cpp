#include "content/map.h"

#include <algorithm>
#include <stdexcept>

namespace ngb::content
{
namespace
{

Triple triple(Record data, size_t at)
{
    return {data.f32(at), data.f32(at + 4), data.f32(at + 8)};
}

LightingSet lighting_set(Record data)
{
    LightingSet set{};
    set.ambient = triple(data, 0);
    size_t at = 12;
    for (auto &light : set.lights) {
        light = {data.u32(at) != 0, triple(data, at + 4), data.i32(at + 16),
                 data.i32(at + 20)};
        at += 24;
    }
    return set;
}

LightFlicker flicker(Record data)
{
    LightFlicker result{data.f32(0), data.u16(4),  data.u16(6),
                        data.u16(8), data.u16(10), data.f32(12)};
    return result;
}

void values(GroupLight &light, Record data)
{
    if (light.kind == LightKind::box || light.kind == LightKind::box_open) {
        light.box =
            LightingBox{lighting_set(data), triple(data, 84), triple(data, 96),
                        triple(data, 108),  data.i32(120),    data.i32(124),
                        data.u8(132)};
        return;
    }
    light.color = triple(data, 0);
    switch (light.kind) {
    case LightKind::cone:
    case LightKind::faded_cone:
    case LightKind::flickering_cone: {
        light.tilt = data.i32(12);
        light.turn = data.i32(16);
        light.position = triple(data, 20);
        size_t at = 32;
        if (light.kind != LightKind::faded_cone) {
            light.attenuation = triple(data, at);
            at += 12;
        }
        light.theta = data.f32(at);
        light.phi = data.f32(at + 4);
        if (light.kind == LightKind::flickering_cone) {
            light.flicker = flicker(data.tail(at + 8));
        }
        break;
    }
    default:
        light.position = triple(data, 12);
        light.attenuation = triple(data, 24);
        if (light.kind == LightKind::pulsing_point) {
            light.flicker = flicker(data.tail(36));
        }
        break;
    }
}

// nested lists can be shared. bound both recursion and total expansion,
// including repeated links to the same list
struct Groups {
    Record base;
    size_t remaining = 65536;
    std::vector<size_t> path;

    std::vector<GroupLight> lights(size_t start)
    {
        if (path.size() >= 32 ||
            std::find(path.begin(), path.end(), start) != path.end()) {
            base.fail(start, "deep or cyclic light list");
        }
        path.push_back(start);
        std::vector<GroupLight> result;
        for (size_t at = start; base.u8(at + 4) != 0xff; at += 16) {
            auto source = base.slice(at, 16);
            if (!remaining || source.u8(4) > 8 || !source.u32(0)) {
                source.fail(0, "invalid or excessive group lights");
            }
            remaining--;
            GroupLight light{};
            light.offset = uint32_t(at);
            light.kind = LightKind(source.u8(4));
            light.on = source.u8(5) != 0;
            light.reach = source.f32(8);
            values(light, base.tail(source.u32(0)));
            if (auto child = source.u32(12)) {
                light.children = lights(child);
            }
            result.push_back(std::move(light));
        }
        path.pop_back();
        return result;
    }

    std::vector<uint8_t> list(size_t offset)
    {
        std::vector<uint8_t> entries;
        for (; base.u8(offset) != 0xff; offset++) {
            if (entries.size() == 255) {
                base.fail(offset, "unterminated group links");
            }
            entries.push_back(base.u8(offset));
        }
        return entries;
    }

    std::vector<LightGroup> read(size_t at, bool units)
    {
        std::vector<LightGroup> result;
        auto first = at;
        for (; at && base.u32(at + 32); at += 44) {
            if (result.size() >= 4096) {
                base.fail(at, "excessive light groups");
            }
            auto data = base.slice(at, 44);
            LightGroup group{};
            group.low = triple(data, 0);
            group.high = triple(data, 12);
            group.angle_x = data.i32(24);
            group.angle_y = data.i32(28);
            group.lights = lights(data.u32(32));
            if (auto linked = data.u32(36)) {
                group.linked = list(linked);
            }
            if (auto rooms = data.u32(40)) {
                group.rooms = list(rooms);
            }
            result.push_back(std::move(group));
        }
        // Some packs link stage groups past their table. pack_bindings.cpp
        // binds what such a link finds.
        if (!units) {
            return result;
        }
        for (size_t i = 0; i < result.size(); ++i) {
            const auto &links = result[i].linked;
            for (size_t j = 0; j < links.size(); ++j) {
                if (links[j] >= result.size()) {
                    auto source = base.u32(first + 44 * i + 36);
                    base.fail(source + j, "link outside light groups");
                }
            }
        }
        return result;
    }
};

void read_lighting(MapLighting &out, Record base, size_t at)
{
    auto file = base.slice(at, 24);
    if (size_t offset = file.u32(0)) {
        out.stage = lighting_set(base.slice(offset, 84));
    }
    if (size_t offset = file.u32(8)) {
        out.unit = lighting_set(base.slice(offset, 84));
    }
    Groups groups{base, 65536, {}};
    out.groups = groups.read(file.u32(16), false);
    out.unit_groups = groups.read(file.u32(20), true);
}

void read_fog(MapLighting &out, Record base, size_t at)
{
    auto file = base.slice(at, 8);
    if (size_t offset = file.u32(0)) {
        auto value = base.slice(offset, 32);
        out.fog = Fog{{value.f32(0), value.f32(4), value.f32(8), value.f32(12)},
                      value.i32(16),
                      value.f32(20),
                      value.f32(24),
                      value.f32(28)};
    }
}

} // namespace

MapLighting map_lighting(std::span<const std::byte> pack)
{
    auto sections = PackView(pack).entry(0);
    if (!sections) {
        throw std::runtime_error("missing map sections");
    }
    MapLighting result;
    // map_relocate.cpp uses the section words as the base for both files
    if (auto offset = sections->u32(10 * 4)) {
        read_lighting(result, *sections, offset);
    }
    if (auto offset = sections->u32(11 * 4)) {
        read_fog(result, *sections, offset);
    }
    return result;
}

MapLighting scene_lighting(std::span<const std::byte> pack)
{
    PackView scene(pack);
    MapLighting result;
    if (auto file = scene.find(5)) {
        read_lighting(result, *file, 0);
    }
    if (auto file = scene.find(6)) {
        read_fog(result, *file, 0);
    }
    return result;
}

} // namespace ngb::content
