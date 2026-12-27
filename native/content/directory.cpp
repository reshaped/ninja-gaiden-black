#include "content/directory.h"
#include "content/pack.h"

#include <algorithm>
#include <stdexcept>

namespace ngb::content
{

Directory decode_directory(std::span<const std::byte> bytes)
{
    Record file(bytes, "directory");
    size_t entries = file.u32(0);
    size_t archives = file.u32(8);
    size_t count = file.u32(12);
    if (entries < 16 || archives < 16 || !count || count > 256) {
        file.fail(0, "invalid directory tables");
    }

    // the second header word is unknown. bound the file table by the
    // first table after it. archive ID lists count from their own header
    size_t limit = file.size();
    auto other_table = [&](size_t at, size_t length) {
        file.slice(at, length);
        if (at > entries) {
            limit = std::min(limit, at);
        } else if (at + length > entries) {
            file.fail(at, "overlapping file table");
        }
    };
    other_table(archives, count * 16);
    std::vector<size_t> lists;
    std::vector<std::pair<size_t, size_t>> ranges;
    for (size_t i = 0; i < count; i++) {
        size_t at = archives + i * 16;
        int64_t origin = int64_t(at) + file.i32(at);
        size_t members = file.u16(at + 4);
        if (members > INT16_MAX || origin < 0) {
            file.fail(at, "invalid ID list");
        }
        if (members) {
            size_t start = size_t(origin);
            if (start < 16 || (start < archives + count * 16 &&
                               start + members * 2 > archives)) {
                file.fail(at, "ID list overlaps directory header");
            }
            other_table(start, members * 2);
            ranges.emplace_back(start, start + members * 2);
        }
        lists.push_back(size_t(origin));
    }
    std::sort(ranges.begin(), ranges.end());
    for (size_t i = 1; i < ranges.size(); ++i) {
        if (ranges[i].first < ranges[i - 1].second) {
            file.fail(ranges[i].first, "overlapping archive ID lists");
        }
    }
    if (entries >= limit || (limit - entries) % 8 ||
        (limit - entries) / 8 > size_t(INT16_MAX) + 1) {
        file.fail(entries, "invalid file table extent");
    }

    Directory directory;
    for (size_t at = entries; at < limit; at += 8) {
        if (file.i32(at) < 0) {
            file.fail(at, "negative file size");
        }
        directory.files.push_back({file.u32(at), file.u8(at + 4)});
    }
    for (size_t i = 0; i < count; i++) {
        size_t at = archives + i * 16;
        ArchiveEntry archive;
        for (size_t j = 6; j < 16 && file.u8(at + j); j++) {
            archive.name += char(file.u8(at + j));
        }
        if (archive.name.empty() ||
            archive.name.find_first_of(":/\\") != std::string::npos ||
            archive.name == "." || archive.name == "..") {
            file.fail(at + 6, "invalid archive name");
        }
        for (size_t j = 0; j < file.u16(at + 4); j++) {
            size_t offset = lists[i] + j * 2;
            uint16_t id = file.u16(offset);
            // the two streaming partitions in sound/table_sounds.cpp have
            // IDs above the file table and are read by explicit member
            bool streaming = i == 0 || i == 0x7f;
            bool outside = id >= directory.files.size();
            if (id > INT16_MAX || (outside && !streaming) ||
                (!archive.files.empty() &&
                 (id <= archive.files.back() ||
                  outside !=
                      (archive.files.front() >= directory.files.size())))) {
                file.fail(offset, "invalid or unsorted file ID");
            }
            archive.files.push_back(id);
        }
        directory.archives.push_back(std::move(archive));
    }
    return directory;
}

} // namespace ngb::content
