#include "copied_file.h"
#include <dispatch/dispatch.h>
#include <sys/mman.h>
#include <algorithm>
#include <cstring>
#include <iterator>
#include <map>
#include <mutex>
#include <new>
#include <stdexcept>
#include <utility>

namespace
{
using Bytes = std::vector<std::byte>;

// Memory that goes back to the Mac as soon as it is freed. malloc keeps the
// pages of freed blocks of 64 KB, which is what the copy worker writes.
template <class T> struct Pages {
    using value_type = T;

    T *allocate(size_t count)
    {
        void *pages = mmap(nullptr, count * sizeof(T), PROT_READ | PROT_WRITE,
                           MAP_ANON | MAP_PRIVATE, -1, 0);
        if (pages == MAP_FAILED) {
            throw std::bad_alloc();
        }
        return static_cast<T *>(pages);
    }
    void deallocate(T *pages, size_t count)
    {
        munmap(pages, count * sizeof(T));
    }
    bool operator==(const Pages &) const = default;
};
using Written = std::vector<std::byte, Pages<std::byte>>;

// One at a time, so that a slow drive does not take a thread for each write.
dispatch_queue_t comparisons()
{
    static const auto queue = dispatch_queue_create(
        "ngb.copied-file", dispatch_queue_attr_make_with_qos_class(
                               DISPATCH_QUEUE_SERIAL, QOS_CLASS_UTILITY, 0));
    return queue;
}
} // namespace

namespace ngb
{
struct CopiedFile::Parts {
    DiscRead disc;
    std::mutex lock;
    uint64_t size{};
    // Every write that is in memory, by its place. All other bytes below size
    // have been found equal on the disc.
    std::map<uint64_t, Written> held;

    void compare(uint64_t at)
    {
        const Written *bytes;
        {
            const std::lock_guard guard(lock);
            bytes = &held.at(at);
        }
        // Nothing else changes or removes this write, and the map does not move
        // it when others come.
        try {
            if (!std::ranges::equal(disc(at, bytes->size()), *bytes)) {
                return;
            }
        } catch (const std::exception &) {
            return;
        }
        std::unique_lock guard(lock);
        const auto equal = held.extract(at);
        guard.unlock();
    }
};

CopiedFile::CopiedFile(DiscRead disc) : parts(std::make_shared<Parts>())
{
    parts->disc = std::move(disc);
}

void CopiedFile::write(const void *data, size_t bytes)
{
    if (!bytes) {
        return;
    }
    auto *start = static_cast<const std::byte *>(data);
    Written written(start, start + bytes);
    uint64_t at;
    {
        const std::lock_guard guard(parts->lock);
        at = parts->size;
        parts->held.emplace(at, std::move(written));
        parts->size += bytes;
    }
    if (!at) {
        return;
    }
    using Comparison = std::pair<std::shared_ptr<Parts>, uint64_t>;
    dispatch_async_f(comparisons(), new Comparison(parts, at),
                     [](void *context) {
                         const std::unique_ptr<Comparison> asked(
                             static_cast<Comparison *>(context));
                         asked->first->compare(asked->second);
                     });
}

uint64_t CopiedFile::size() const
{
    const std::lock_guard guard(parts->lock);
    return parts->size;
}

size_t CopiedFile::held() const
{
    const std::lock_guard guard(parts->lock);
    size_t bytes = 0;
    for (const auto &part : parts->held) {
        bytes += part.second.size();
    }
    return bytes;
}

std::vector<std::byte> CopiedFile::read(uint64_t at, size_t bytes) const
{
    Bytes result;
    // What is only on the disc. It stays so once it is.
    std::vector<std::pair<uint64_t, size_t>> gaps;
    std::unique_lock guard(parts->lock);
    if (at > parts->size || bytes > parts->size - at) {
        throw std::runtime_error("short utility archive");
    }
    const auto &held = parts->held;
    const uint64_t end = at + bytes;
    auto part = held.upper_bound(at);
    if (part != held.begin()) {
        const auto before = std::prev(part);
        if (before->first + before->second.size() > at) {
            part = before;
        }
    }
    if (part == held.end() || part->first >= end) {
        guard.unlock();
        return parts->disc(at, bytes);
    }
    result.resize(bytes);
    for (uint64_t from = at; from < end;) {
        const uint64_t next = part == held.end() ? end : part->first;
        if (from < next) {
            const uint64_t until = (std::min)(next, end);
            gaps.emplace_back(from, until - from);
            from = until;
            continue;
        }
        const auto &own = part->second;
        const uint64_t until = (std::min)(next + own.size(), end);
        std::memcpy(result.data() + (from - at), own.data() + (from - next),
                    until - from);
        from = until;
        ++part;
    }
    guard.unlock();
    for (const auto &[from, count] : gaps) {
        const auto read = parts->disc(from, count);
        std::memcpy(result.data() + (from - at), read.data(), count);
    }
    return result;
}
} // namespace ngb
