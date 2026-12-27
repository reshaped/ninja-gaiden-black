#include "content/afs.h"
#include "content/pack.h"

#include <string>

namespace ngb::content
{

size_t afs_header_size(std::span<const std::byte> prefix)
{
    Record file(prefix, "AFS");
    if (file.u32(0) != 0x00534641) {
        file.fail(0, "bad signature");
    }
    uint32_t count = file.u32(4);
    if (!count || count > UINT16_MAX) {
        file.fail(4, "invalid member count");
    }
    return 8 + size_t(count) * 8;
}

std::vector<AfsMember> decode_afs(std::span<const std::byte> header,
                                  uint64_t file_size)
{
    size_t table_size = afs_header_size(header);
    Record table = Record(header, "AFS").slice(0, table_size);
    constexpr uint32_t sector = 2048;
    uint64_t next = table.u32(8);
    if (next < table_size || next % sector || next / sector > UINT16_MAX) {
        table.fail(8, "invalid first sector");
    }

    // ADXF_LoadPartitionNw starts at the first offset and advances by
    // each member's size rounded up to a whole number of sectors.
    std::vector<AfsMember> members;
    members.reserve(table.u32(4));
    for (size_t at = 8; at < table_size; at += 8) {
        uint32_t offset = table.u32(at);
        uint32_t size = table.u32(at + 4);
        uint64_t sectors = (uint64_t(size) + sector - 1) / sector;
        if (offset != next) {
            table.fail(at, "member " + std::to_string(members.size()) +
                               " offset disagrees with ADXF sector sum");
        }
        // The device transfers whole sectors, including the last one's
        // padding, even when the caller only consumes the logical size.
        if (sectors > UINT16_MAX || next > file_size ||
            sectors * sector > file_size - next) {
            table.fail(at, "member " + std::to_string(members.size()) +
                               " has an invalid sector extent");
        }
        uint32_t transfer = uint32_t(sectors) * sector;
        members.push_back({next, size, transfer});
        next += transfer;
    }
    return members;
}

} // namespace ngb::content
