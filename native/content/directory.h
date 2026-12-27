#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace ngb::content
{

struct FileEntry {
    std::uint32_t size;
    std::uint8_t kind;

    bool operator==(const FileEntry &) const = default;
};

struct ArchiveEntry {
    std::string name;
    std::vector<std::uint16_t> files;
    bool operator==(const ArchiveEntry &) const = default;
};

struct Directory {
    std::vector<FileEntry> files;
    std::vector<ArchiveEntry> archives;

    bool operator==(const Directory &) const = default;
};

Directory decode_directory(std::span<const std::byte> bytes);

} // namespace ngb::content
