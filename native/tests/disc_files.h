// What the tests read from the disc by themselves, to hold it against what the
// game has read. The port has no use for it.
#pragma once

#include "content/disc.h"
#include "content/xbe_view.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

struct DiscPlace {
    std::size_t partition;
    std::size_t member;
};

inline std::optional<DiscPlace>
disc_place(const ngb::content::Directory &directory, std::uint16_t id)
{
    const auto &archives = directory.archives;
    for (size_t i = 0; i < archives.size(); ++i) {
        const auto &ids = archives[i].files;
        const auto found = std::lower_bound(ids.begin(), ids.end(), id);
        if (found != ids.end() && *found == id) {
            return DiscPlace{i, size_t(found - ids.begin())};
        }
    }
    return std::nullopt;
}

inline std::vector<std::byte> disc_file(const ngb::content::Disc &disc,
                                        std::uint16_t id)
{
    const auto place = disc_place(disc.directory(), id);
    if (!place) {
        throw std::runtime_error("no archive has file " + std::to_string(id));
    }
    return disc.read_member(place->partition, place->member);
}

// The tables of the disc's executable that the game has from its own source.
struct DiscTables {
    std::array<std::array<std::int32_t, 4>, 7> load_step_files;
    std::array<std::uint16_t, 140> scene_script_files;
    std::array<std::uint16_t, 140> scene_camera_files;
    std::array<std::uint16_t, 110> scene_command_sizes;

    explicit DiscTables(const ngb::content::Disc &disc)
    {
        namespace layout = ngb::content::layout;
        const auto &image = disc.xbe();
        const auto files = image.field(layout::load_step_files);
        for (size_t i = 0; i < load_step_files.size(); ++i) {
            for (size_t j = 0; j < load_step_files[i].size(); ++j) {
                load_step_files[i][j] = files.i32(16 * i + 4 * j);
            }
        }
        const auto commands = image.field(layout::scene_command_sizes);
        for (size_t i = 0; i < scene_command_sizes.size(); ++i) {
            scene_command_sizes[i] = commands.u16(4 * i + 2);
        }
        if (commands.u16(4 * scene_command_sizes.size()) != UINT16_MAX) {
            commands.fail(0, "missing scene command sentinel");
        }
        scene_script_files.fill(UINT16_MAX);
        scene_camera_files.fill(UINT16_MAX);
        const auto lists = image.field(layout::scene_lists);
        for (size_t i = 0; i < layout::scene_lists.count; ++i) {
            const auto address = lists.u32(i * 4);
            if (!address) {
                continue;
            }
            const auto found = std::find_if(
                std::begin(layout::scene_entries),
                std::end(layout::scene_entries),
                [&](const auto &list) { return list.address == address; });
            if (found == std::end(layout::scene_entries)) {
                lists.fail(i * 4, "unknown scene list");
            }
            const auto list = image.field(*found);
            for (size_t j = 0; list.u16(j) != 8; j += 6) {
                const auto kind = list.u16(j);
                if (kind == 0 && scene_script_files[i] == UINT16_MAX) {
                    scene_script_files[i] = list.u16(j + 2);
                }
                if (kind == 6 && scene_camera_files[i] == UINT16_MAX) {
                    scene_camera_files[i] = list.u16(j + 2);
                }
            }
        }
    }
};
