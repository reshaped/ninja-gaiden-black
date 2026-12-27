#pragma once

#include "content/pack.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace ngb::content
{

using Triple = std::array<float, 3>;

struct DirectionalLight {
    bool on;
    Triple color;
    int32_t tilt, turn;
};

struct LightingSet {
    Triple ambient;
    std::array<DirectionalLight, 3> lights;
};

struct LightFlicker {
    float level;
    uint16_t blinks, span, left, off;
    float depth;
};

struct LightingBox {
    LightingSet set;
    Triple size, angles, position;
    int32_t tilt, turn;
    uint8_t faces;
};

enum class LightKind {
    point,
    cone,
    box,
    box_open,
    attenuated_point,
    aimed_point,
    faded_cone,
    pulsing_point,
    flickering_cone
};

struct GroupLight {
    uint32_t offset;
    LightKind kind;
    bool on;
    float reach;
    Triple color, position, attenuation;
    int32_t tilt, turn;
    float theta, phi;
    std::optional<LightFlicker> flicker;
    std::optional<LightingBox> box;
    std::vector<GroupLight> children;
};

struct LightGroup {
    Triple low, high;
    int32_t angle_x, angle_y;
    std::vector<GroupLight> lights;
    std::vector<uint8_t> linked;
    std::optional<std::vector<uint8_t>> rooms; // absent means all rooms
};

struct Fog {
    std::array<float, 4> color;
    int32_t mode;
    float start, end, density;
};

struct MapLighting {
    std::optional<LightingSet> stage, unit;
    std::vector<LightGroup> groups, unit_groups;
    std::optional<Fog> fog;
};

// the first set of each kind, and the first fog
MapLighting map_lighting(std::span<const std::byte> pack);
MapLighting scene_lighting(std::span<const std::byte> pack);

} // namespace ngb::content
