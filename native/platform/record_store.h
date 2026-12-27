#pragma once
#include "packed_record.h"
#include "content/pack.h"
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <stdexcept>
#include <unordered_map>

namespace ngb
{
// Native copies of the packed records in one file, each found again by its
// place in the file. The copies keep file offsets in their pointers, so the
// game still relocates each one once. Only a kept array has its address from
// the start. The copies expire with the file.
class RecordStore
{
  public:
    void *bind(content::Record base, size_t offset, const PackedLayout &layout,
               unsigned count)
    {
        size_t bytes = size_t(layout.bytes) * count;
        auto source = base.slice(offset, bytes);
        if (!bytes || offset % 4) {
            source.fail(0, "empty or misaligned record");
        }
        auto *key = source.bytes().data();
        auto next = copies_.lower_bound(key);
        if (next != copies_.end() && next->first == key) {
            if (!next->second.matches(layout, count)) {
                source.fail(0, "record already has another layout or count");
            }
            return next->second.data.get();
        }
        if ((next != copies_.end() && next->first < key + bytes) ||
            (next != copies_.begin() &&
             std::prev(next)->first + std::prev(next)->second.bytes() > key)) {
            source.fail(0, "record overlaps another");
        }
        Copy copy{
            layout, count,
            std::make_unique<std::byte[]>(size_t(layout.native_bytes) * count)};
        for (unsigned i = 0; i < count; ++i) {
            widen(base, source.slice(size_t(layout.bytes) * i, layout.bytes),
                  copy.data.get() + size_t(layout.native_bytes) * i, layout);
        }
        auto *data = copy.data.get();
        auto saved = copies_.emplace_hint(next, key, std::move(copy));
        natives_.emplace(data, &saved->second);
        return data;
    }

    bool holds(const void *copy, const PackedLayout &layout,
               unsigned count) const
    {
        auto found = natives_.find(copy);
        if (found == natives_.end()) {
            return false;
        }
        if (!found->second->matches(layout, count)) {
            throw std::runtime_error(
                "native record has another layout or count");
        }
        return true;
    }

  private:
    struct Copy {
        PackedLayout layout;
        unsigned count;
        std::unique_ptr<std::byte[]> data;

        size_t bytes() const
        {
            return size_t(layout.bytes) * count;
        }
        bool matches(const PackedLayout &other, unsigned length) const
        {
            return count == length && layout.pointers == other.pointers &&
                   layout.pointer_count == other.pointer_count &&
                   layout.bytes == other.bytes &&
                   layout.native_bytes == other.native_bytes;
        }
    };

    static void widen(content::Record base, content::Record row, std::byte *to,
                      const PackedLayout &layout)
    {
        for (PackedWords word(layout); !word.done(); word.advance()) {
            uint64_t value = row.u32(word.packed);
            auto *pointer = word.pointer();
            if (pointer && pointer->kept) {
                auto inside = row.slice(word.packed, pointer->size);
                value = reinterpret_cast<uintptr_t>(inside.bytes().data());
            } else if (pointer && value) {
                size_t count = pointer->count ? row.u32(pointer->count) : 1;
                if (!pointer->size) {
                    row.fail(word.packed, "unexpected pointer in the file");
                }
                if (value % 4 || count > base.size() / pointer->size) {
                    row.fail(word.packed, "invalid record pointer");
                }
                base.slice(value, count * pointer->size);
            }
            std::memcpy(to + word.native, &value, pointer ? 8 : 4);
        }
    }

    std::map<const std::byte *, Copy> copies_;
    // A map node keeps its address until the file is released.
    std::unordered_map<const void *, const Copy *> natives_;
};
} // namespace ngb
