#include "text_bindings.h"
#include "bound.h"
#include "content/pack.h"
#include "file/directory.h"
#include "file/pack.h"
#include "text/texts.h"
#include <cstring>
#include <limits>
#include <stdexcept>
#include <vector>

namespace ngb
{
namespace
{
using content::PackView;
using content::Record;

template <class T> struct Directory {
    Pack *source;
    std::vector<std::vector<T>> groups;

    T *get(Pack *pack, unsigned index)
    {
        if (!source || pack != source) {
            throw std::runtime_error("unbound text directory");
        }
        return find_entry(groups, index, "text group", pack).data();
    }
};
thread_local Directory<TextEntry> texts;
thread_local Directory<char *> lists;

size_t size_of(unsigned short file)
{
    int bytes = loaded_directory->directory->files[file].size;
    if (bytes < int(sizeof(Pack))) {
        throw std::runtime_error("truncated text pack");
    }
    return size_t(bytes);
}

Record group(const PackView &view, size_t i)
{
    auto record = view.bounded_entry(i);
    if (!record || (view.offset(i) & 3)) {
        throw std::runtime_error("missing or misaligned text group");
    }
    return *record;
}
} // namespace

void check_text_capacity(unsigned short file, unsigned capacity)
{
    // Both fixed buffers hold a whole number of disc sectors.
    if (size_of(file) > capacity || (capacity & 2047)) {
        throw std::runtime_error("text pack exceeds read buffer");
    }
}

void bind_texts(Pack *pack, unsigned short file)
{
    PackView view({reinterpret_cast<const std::byte *>(pack), size_of(file)});
    auto counts = view.second_table();
    if (view.count() != TEXT_GROUPS - TEXT_PROGRAM_GROUPS || !counts ||
        pack->second_table % 2) {
        throw std::runtime_error("invalid text group directory");
    }
    counts->slice(0, view.count() * sizeof(unsigned short));
    Directory<TextEntry> next{pack, {}};
    constexpr size_t stride = 4 + TEXT_LANGUAGES * 4;
    for (size_t i = 0; i < view.count(); ++i) {
        Record row = group(view, i);
        // As in texts_relocate, the first offset includes any padding.
        auto count = row.u32(4) / stride;
        if (!count || count > std::numeric_limits<unsigned short>::max()) {
            row.fail(4, "invalid text count");
        }
        row.slice(0, count * stride);
        auto &entries = next.groups.emplace_back(count);
        for (size_t j = 0; j < count; ++j) {
            auto &entry = entries[j];
            entry.id = row.u32(j * stride);
            for (unsigned k = 0; k < TEXT_LANGUAGES; ++k) {
                auto at = j * stride + 4 + k * 4;
                auto offset = row.u32(at);
                // Zero-filled padding entries also count. The console
                // adds the group address even to those zero offsets.
                if (offset < count * stride && (entry.id || offset)) {
                    row.fail(at, "string overlaps text directory");
                }
                auto string = row.tail(offset);
                if (!string.size() ||
                    !std::memchr(string.bytes().data(), 0, string.size())) {
                    row.fail(at, "unterminated text");
                }
                entry.texts[k] =
                    reinterpret_cast<const char *>(string.bytes().data());
            }
        }
    }
    auto *sizes = reinterpret_cast<unsigned short *>(
        reinterpret_cast<char *>(pack) + pack->second_table);
    for (size_t i = 0; i < next.groups.size(); ++i) {
        sizes[i] = static_cast<unsigned short>(next.groups[i].size());
    }
    texts = std::move(next);
}

TextEntry *text_group(Pack *pack, unsigned group)
{
    return texts.get(pack, group);
}

void bind_font_lists(Pack *pack, unsigned short file)
{
    PackView view({reinterpret_cast<const std::byte *>(pack), size_of(file)});
    if (!view.count()) {
        throw std::runtime_error("missing font map");
    }
    Directory<char *> next{pack, {}};
    for (size_t i = 0; i < view.count(); ++i) {
        Record row = group(view, i);
        auto offset = row.u32(0);
        auto images = row.u32(4);
        row.tail(row.u32(8));
        if (offset % 4 || images % 2) {
            row.fail(0, "misaligned font directory");
        }
        auto &targets = next.groups.emplace_back();
        for (size_t at = offset; auto start = row.u32(at); at += 4) {
            for (size_t cell = start; row.u8(cell); cell += 2) {
                row.u8(cell + 1);
            }
            targets.push_back(reinterpret_cast<char *>(
                const_cast<std::byte *>(row.bytes().data()) + start));
        }
        row.slice(images, targets.size() * sizeof(unsigned short));
        targets.push_back(nullptr);
    }
    lists = std::move(next);
}

char **font_lists(Pack *pack, unsigned group)
{
    return lists.get(pack, group);
}
} // namespace ngb
