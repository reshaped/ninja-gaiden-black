// one immutable mount. successful reads return owned, unpadded payloads
#pragma once

#include "content/afs.h"
#include "content/directory.h"
#include "content/xbe.h"

#include <filesystem>
#include <memory>
#include <string_view>

namespace ngb::content
{

class XbeView;

struct ArchiveInfo {
    std::string path;
    std::uint64_t size;
    std::vector<AfsMember> members;
};

class Disc
{
  public:
    explicit Disc(const std::filesystem::path &root);

    const Bindings &bindings() const;
    // bounded fields borrowed from the verified bytes for this mount
    const XbeView &xbe() const &;
    const XbeView &xbe() const && = delete;
    const Directory &directory() const;
    std::span<const ArchiveInfo> archives() const;

    std::vector<std::byte> read_member(std::size_t partition,
                                       std::size_t member) const;
    std::vector<std::byte> read_named(std::string_view name,
                                      std::size_t max_bytes = UINT32_MAX) const;
    // Movie readers share the mount's path and identity checks. Each read
    // must fall entirely inside the size indexed at mount time.
    std::uint64_t file_size(std::string_view name) const;
    std::vector<std::byte> read_range(std::string_view name,
                                      std::uint64_t offset,
                                      std::size_t count) const;

  private:
    struct Mount;
    std::shared_ptr<const Mount> mount_;
};

} // namespace ngb::content
