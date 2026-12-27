#include "content/disc.h"
#include "content/xbe_view.h"

#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <map>
#include <set>
#include <stdexcept>
#include <system_error>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace ngb::content
{

namespace
{

using Bytes = std::vector<std::byte>;

class File
{
  public:
    File(int fd, const std::string &name) : fd_(fd)
    {
        if (fd < 0) {
            throw std::system_error(errno, std::generic_category(), name);
        }
    }

    File(File &&other) noexcept : fd_(std::exchange(other.fd_, -1))
    {
    }
    ~File()
    {
        if (fd_ >= 0) {
            close(fd_);
        }
    }
    int get() const
    {
        return fd_;
    }
    void transfer()
    {
        fd_ = -1;
    }

  private:
    int fd_;
};

std::string fold(std::string name)
{
    for (char &c : name) {
        if (c >= 'A' && c <= 'Z') {
            c += 'a' - 'A';
        }
    }
    return name;
}

struct Stamp {
    dev_t device;
    ino_t inode;
    uint64_t size;
    int64_t seconds;
    long nanoseconds;
    bool operator==(const Stamp &) const = default;
};

Stamp stamp(const struct stat &info, const std::string &name)
{
    if (!S_ISREG(info.st_mode) || info.st_size < 0) {
        throw std::runtime_error(name + " is not a regular file");
    }
#ifdef __APPLE__
    auto changed = info.st_mtimespec;
#else
    auto changed = info.st_mtim;
#endif
    return {info.st_dev, info.st_ino, uint64_t(info.st_size), changed.tv_sec,
            changed.tv_nsec};
}

struct Entry {
    std::string path;
    Stamp identity;
};

struct Root {
    File directory;
    std::map<std::string, Entry> files;
    std::vector<std::string> directories;

    explicit Root(const std::filesystem::path &root)
        : directory(open(root.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC),
                    root.native())
    {
        // inspect the selected directory first. do not walk unrelated
        // subtrees if the user points the picker at the wrong folder
        index(directory.get(), "");
    }

    void index_children()
    {
        for (const auto &name : directories) {
            File child(
                openat(directory.get(), name.c_str(), flags | O_DIRECTORY),
                name);
            index(child.get(), name + "/");
        }
    }

    static constexpr int flags = O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK;

    // keep host spellings for openat. only the lookup key folds case
    void index(int fd, const std::string &prefix)
    {
        File scan(openat(fd, ".", flags | O_DIRECTORY), prefix);
        DIR *stream = fdopendir(scan.get());
        if (!stream) {
            throw std::system_error(errno, std::generic_category(), prefix);
        }
        scan.transfer();
        auto close_stream = [](DIR *dir) { closedir(dir); };
        std::unique_ptr<DIR, decltype(close_stream)> owner(stream,
                                                           close_stream);
        std::set<std::string> names;
        for (;;) {
            errno = 0;
            auto entry = readdir(stream);
            if (!entry) {
                if (errno) {
                    throw std::system_error(errno, std::generic_category(),
                                            prefix);
                }
                break;
            }
            std::string name = entry->d_name;
            // The system keeps folders of its own on a drive under such names,
            // and nobody may read some of them.
            if (name.starts_with(".")) {
                continue;
            }
            std::string path = prefix + name;
            if (!names.insert(fold(name)).second) {
                throw std::runtime_error("Ambiguous disc path " + path);
            }
            struct stat info{};
            if (fstatat(fd, name.c_str(), &info, AT_SYMLINK_NOFOLLOW) != 0) {
                throw std::system_error(errno, std::generic_category(), path);
            }
            if (S_ISDIR(info.st_mode)) {
                if (prefix.empty()) {
                    directories.push_back(name);
                    continue;
                }
                File subdir(openat(fd, name.c_str(), flags | O_DIRECTORY),
                            path);
                index(subdir.get(), path + "/");
            } else if (S_ISREG(info.st_mode)) {
                files.emplace(fold(path), Entry{path, stamp(info, path)});
            }
        }
    }

    const Entry &find(std::string name) const
    {
        if (name.empty() || name.find(':') != std::string::npos ||
            name.find('\0') != std::string::npos) {
            throw std::runtime_error("Invalid disc path " + name);
        }
        for (char &c : name) {
            if (c == '\\') {
                c = '/';
            }
        }
        auto it = files.find(fold(name));
        if (it == files.end()) {
            throw std::runtime_error("Missing disc file " + name);
        }
        return it->second;
    }

    File open_entry(int fd, std::string_view path) const
    {
        size_t slash = path.find('/');
        std::string name(path.substr(0, slash));
        if (slash == std::string_view::npos) {
            return File(openat(fd, name.c_str(), flags), name);
        }
        File subdir(openat(fd, name.c_str(), flags | O_DIRECTORY), name);
        return open_entry(subdir.get(), path.substr(slash + 1));
    }

    Bytes read(const Entry &entry, uint64_t offset, uint64_t size) const
    {
        File file = open_entry(directory.get(), entry.path);
        auto check = [&] {
            struct stat info{};
            if (fstat(file.get(), &info) != 0 ||
                stamp(info, entry.path) != entry.identity) {
                throw std::runtime_error("Disc file changed, remount " +
                                         entry.path);
            }
        };
        check();
        if (offset > entry.identity.size ||
            size > entry.identity.size - offset || size > UINT32_MAX) {
            throw std::runtime_error("Invalid read extent in " + entry.path);
        }
        Bytes bytes(size);
        for (size_t at = 0; at < bytes.size();) {
            ssize_t amount = pread(file.get(), bytes.data() + at,
                                   bytes.size() - at, off_t(offset + at));
            if (amount < 0 && errno == EINTR) {
                continue;
            }
            if (amount < 0) {
                throw std::system_error(errno, std::generic_category(),
                                        entry.path);
            }
            if (!amount) {
                throw std::runtime_error("Short read from " + entry.path);
            }
            at += size_t(amount);
        }
        check();
        return bytes;
    }

    Bytes whole(std::string name, uint64_t limit = UINT32_MAX) const
    {
        const Entry &entry = find(name);
        if (entry.identity.size > limit) {
            throw std::runtime_error(name + " exceeds file size limit");
        }
        return read(entry, 0, entry.identity.size);
    }
};

} // namespace

struct Disc::Mount {
    Root root;
    Bytes executable;
    Bindings tables;
    XbeView image;
    Directory directory;
    std::vector<ArchiveInfo> archives;

    explicit Mount(const std::filesystem::path &path)
        : root(path), executable(root.whole("default.xbe", 64 * 1024 * 1024)),
          tables(decode_xbe(executable)), image(executable)
    {
        try {
            directory =
                decode_directory(root.whole(tables.directory_name, 0xe800));
        } catch (const std::runtime_error &e) {
            throw std::runtime_error(tables.directory_name + ": " + e.what());
        }
        if (!tables.archive_format.starts_with("%s")) {
            throw std::runtime_error("Unsupported archive name format");
        }
        for (const auto &archive : directory.archives) {
            auto name = archive.name + tables.archive_format.substr(2);
            auto &entry = root.find(name);
            try {
                auto prefix = root.read(entry, 0, 8);
                auto header = root.read(entry, 0, afs_header_size(prefix));
                auto members = decode_afs(header, entry.identity.size);
                if (members.size() != archive.files.size()) {
                    throw std::runtime_error("wrong archive member count");
                }
                for (size_t i = 0; i < members.size(); i++) {
                    auto id = archive.files[i];
                    if (id < directory.files.size() &&
                        members[i].size != directory.files[id].size) {
                        throw std::runtime_error("file " + std::to_string(id) +
                                                 " has the wrong size");
                    }
                }
                archives.push_back(
                    {entry.path, entry.identity.size, std::move(members)});
            } catch (const std::runtime_error &e) {
                throw std::runtime_error(entry.path + ": " + e.what());
            }
        }
        root.index_children();
    }
};

Disc::Disc(const std::filesystem::path &root)
    : mount_(std::make_shared<Mount>(root))
{
}

const Bindings &Disc::bindings() const
{
    return mount_->tables;
}

const XbeView &Disc::xbe() const &
{
    return mount_->image;
}

const Directory &Disc::directory() const
{
    return mount_->directory;
}

std::span<const ArchiveInfo> Disc::archives() const
{
    return mount_->archives;
}

Bytes Disc::read_named(std::string_view name, std::size_t max_bytes) const
{
    return mount_->root.whole(std::string(name), max_bytes);
}

uint64_t Disc::file_size(std::string_view name) const
{
    return mount_->root.find(std::string(name)).identity.size;
}

Bytes Disc::read_range(std::string_view name, uint64_t offset,
                       std::size_t count) const
{
    const auto &root = mount_->root;
    return root.read(root.find(std::string(name)), offset, count);
}

Bytes Disc::read_member(size_t partition, size_t member) const
{
    if (partition >= archives().size()) {
        throw std::runtime_error("Missing partition " +
                                 std::to_string(partition));
    }
    const auto &archive = archives()[partition];
    if (member >= archive.members.size()) {
        throw std::runtime_error(archive.path + " has no member " +
                                 std::to_string(member));
    }
    const auto &range = archive.members[member];
    return mount_->root.read(mount_->root.find(archive.path), range.offset,
                             range.size);
}

} // namespace ngb::content
