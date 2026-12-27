#pragma once
#include <cstddef>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace ngb
{
// The loaded file that holds this address, with the offset if it is not the
// start, or the address itself when no loaded file does.
std::string file_at(const void *address);

// What is bound to the file or object at this address. Both functions here
// throw std::out_of_range, as a container's own at does, and say what is
// missing. They leave no frame of their own in a report.
template <class Map>
[[gnu::always_inline]] inline auto &find_bound(Map &map, const void *address,
                                               const char *what)
{
    using Key = typename Map::key_type;
    typename Map::iterator found;
    if constexpr (std::is_pointer_v<Key>) {
        found = map.find(static_cast<Key>(const_cast<void *>(address)));
    } else {
        found = map.find(reinterpret_cast<Key>(address));
    }
    if (found == map.end()) {
        throw std::out_of_range("no " + std::string(what) + " is bound for " +
                                file_at(address));
    }
    return found->second;
}

// One entry of a list or map that was read from this file.
template <class List>
[[gnu::always_inline]] inline auto &
find_entry(List &list, size_t index, const char *what, const void *file)
{
    if constexpr (requires { list.find(index); }) {
        if (auto found = list.find(index); found != list.end()) {
            return found->second;
        }
    } else if (index < list.size()) {
        return list[index];
    }
    throw std::out_of_range(file_at(file) + " has no " + what + " " +
                            std::to_string(index));
}
} // namespace ngb
