// The verified executable bytes must outlive this view and its fields.
#pragma once

#include "content/layout.h"
#include "content/pack.h"

#include <vector>

namespace ngb::content
{

class XbeView
{
  public:
    explicit XbeView(std::span<const std::byte> bytes);
    Record field(const layout::Field &field) const;

  private:
    struct Section {
        std::string name;
        std::uint32_t flags;
        std::uint32_t address;
        std::uint32_t size;
        std::uint32_t offset;
        std::uint32_t stored;
    };

    Record file_;
    std::vector<Section> sections_;
};

} // namespace ngb::content
