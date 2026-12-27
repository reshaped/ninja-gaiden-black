// typed copies of the startup data. no field points into the executable
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>

namespace ngb::content
{

struct Bindings {
    std::array<std::string, 40> movies;
    std::string directory_name;
    std::string archive_format;
};

// the bytes are not those of the one executable that this reads
struct WrongExecutable : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// throws std::runtime_error on unsupported content or malformed input
Bindings decode_xbe(std::span<const std::byte> bytes);

} // namespace ngb::content
