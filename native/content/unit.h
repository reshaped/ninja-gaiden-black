#pragma once

#include "content/pack.h"

#include <array>
#include <vector>

namespace ngb::content
{

struct ReactionGroup {
    uint8_t part_key, side, stance, unit_class;
    uint16_t condition, value;
    uint32_t offset;
};

// borrows the unit subfile. all stored offsets count from its first byte
class UnitView
{
  public:
    explicit UnitView(std::span<const std::byte> file);
    Record program(uint32_t offset) const;
    std::array<uint32_t, 17> sections{};
    std::array<std::vector<uint32_t>, 7> transitions;
    std::vector<uint32_t> moves, actions, decisions;
    std::array<uint32_t, 5> tables{};
    std::vector<ReactionGroup> groups;
    std::array<uint32_t, 7> transition_tables{};

  private:
    Record file_;
    std::vector<uint32_t> boundaries_;
};

} // namespace ngb::content
