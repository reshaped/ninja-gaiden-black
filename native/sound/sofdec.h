#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace ngb::movie
{

// Convert one Sofdec picture (in decode order) to an MPEG-1 sample. The
// returned view borrows the input or the scratch buffer until the next call.
class Sofdec
{
  public:
    std::span<const uint8_t> picture(std::span<const uint8_t> data);

  private:
    bool precise = false;
    std::vector<uint8_t> output;
};

} // namespace ngb::movie
