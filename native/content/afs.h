#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace ngb::content
{

struct AfsMember {
    std::uint64_t offset;
    std::uint32_t size;
    std::uint32_t sector_bytes;
};

// first read the eight-byte prefix, then only the table it describes
std::size_t afs_header_size(std::span<const std::byte> prefix);
std::vector<AfsMember> decode_afs(std::span<const std::byte> header,
                                  std::uint64_t file_size);

} // namespace ngb::content
