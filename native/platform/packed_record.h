#pragma once
#include <cstddef>

namespace ngb
{
// One pointer in a record of 32-bit words. The file holds an offset to items
// of the given size. The word at count says how many, or there is one if
// count is 0. The game fills in a pointer without a size, so the file must
// leave it null.
//
// A kept pointer replaces an array of that size inside the record. The array
// stays in the file, because other addresses there can run into it.
struct PackedPointer {
    unsigned short packed; // Byte offset in the file.
    unsigned short native; // Byte offset in the struct.
    unsigned short size = 0;
    unsigned short count = 0;
    bool kept = false;
};

struct PackedLayout {
    const PackedPointer *pointers;
    unsigned pointer_count;
    unsigned bytes; // In the file.
    unsigned native_bytes;
};

// Moves over a packed record and gives the place of each word in the struct.
// A pointer takes eight aligned bytes and any other word stays four.
class PackedWords
{
  public:
    constexpr explicit PackedWords(const PackedLayout &layout) : layout_(layout)
    {
        settle();
    }

    constexpr bool done() const
    {
        return packed >= layout_.bytes;
    }
    constexpr const PackedPointer *pointer() const
    {
        return next_ < layout_.pointer_count &&
                       layout_.pointers[next_].packed == packed
                   ? &layout_.pointers[next_]
                   : nullptr;
    }
    constexpr void advance()
    {
        auto *wide = pointer();
        packed += wide && wide->kept ? wide->size : 4;
        native += wide ? 8 : 4;
        next_ += bool(wide);
        settle();
    }
    constexpr bool passed_all() const
    {
        return next_ == layout_.pointer_count;
    }

    unsigned packed = 0;
    unsigned native = 0;

  private:
    constexpr void settle()
    {
        if (pointer()) {
            native = (native + 7) & ~7U;
        }
    }

    PackedLayout layout_;
    unsigned next_ = 0;
};

template <class T, unsigned N> struct PackedRecord {
    using Native = T;

    unsigned bytes;
    PackedPointer pointers[N];

    constexpr PackedLayout layout() const
    {
        return {pointers, N, bytes, sizeof(T)};
    }
    constexpr bool fits() const
    {
        PackedWords word(layout());
        for (; !word.done(); word.advance()) {
            if (word.pointer() && word.pointer()->native != word.native) {
                return false;
            }
        }
        return word.passed_all() && word.packed == bytes &&
               ((word.native + 7) & ~7U) == sizeof(T);
    }
};
} // namespace ngb
