#include "motion_bindings.h"
#include "bound.h"
#include "content/pack.h"
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace ngb
{
namespace
{
using content::Record;

template <class Word> std::vector<Word *> list(Record data, size_t at)
{
    std::vector<Word *> result;
    for (;; at += 4) {
        auto offset = data.u32(at);
        if (!offset) {
            result.push_back(nullptr);
            return result;
        }
        if (offset % alignof(Word)) {
            data.fail(at, "unaligned motion target");
        }
        auto first = data.slice(offset, sizeof(Word)).bytes().data();
        result.push_back(
            reinterpret_cast<Word *>(const_cast<std::byte *>(first)));
    }
}

struct MotionFile {
    std::vector<unsigned short **> sets;
    std::unordered_map<uint32_t, std::vector<unsigned short *>> tracks;
    std::vector<short *> commands;

    explicit MotionFile(Record file, bool packed)
    {
        auto keys = file;
        if (packed) {
            content::PackView pack(file.bytes());
            auto first = pack.bounded_entry(0);
            auto second = pack.bounded_entry(1);
            if (!first || !second) {
                file.fail(0, "missing motion section");
            }
            keys = *first;
            commands = list<short>(*second, 0);
        }
        for (size_t at = 0; auto offset = keys.u32(at); at += 4) {
            if (offset % 4) {
                keys.fail(at, "unaligned motion track table");
            }
            auto [entry, fresh] = tracks.try_emplace(offset);
            if (fresh) {
                entry->second = list<unsigned short>(keys, offset);
            }
            sets.push_back(entry->second.data());
        }
        sets.push_back(nullptr);
    }
};

thread_local std::unordered_map<void *, MotionFile> active;
} // namespace

void bind_motion(void *file, int bytes, bool packed)
{
    Record data({static_cast<std::byte *>(file), bytes > 0 ? size_t(bytes) : 0},
                "motion file");
    if (!active.try_emplace(file, data, packed).second) {
        throw std::runtime_error("motion file is still bound");
    }
}

unsigned short ***motion_key_sets(void *file)
{
    return file ? find_bound(active, file, "motion").sets.data() : nullptr;
}

short *motion_command(void *file, unsigned int number)
{
    return find_entry(find_bound(active, file, "motion").commands, number,
                      "motion command", file);
}

void release_motion(void *file)
{
    if (!active.erase(file)) {
        throw std::runtime_error("releasing an unbound motion file");
    }
}
} // namespace ngb
