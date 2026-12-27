// A copy on the utility drive, over a synthetic file of the disc.
#include "copied_file.h"
#include <mach/mach.h>
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace
{
using Bytes = std::vector<std::byte>;
constexpr size_t piece = 0x10000; // As the source's copy worker writes.

template <class Condition> void await(Condition condition, int seconds = 9)
{
    const auto end =
        std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    while (!condition()) {
        assert(std::chrono::steady_clock::now() < end);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

// Its answers can be held back, and it can go away.
struct Disc {
    Bytes bytes;
    std::atomic<bool> held{}, gone{};
    std::atomic<unsigned> reads{}, failed{}, ended{};

    explicit Disc(size_t size) : bytes(size)
    {
        for (size_t i = 0; i < size; ++i) {
            bytes[i] = std::byte(i * 31 >> 3);
        }
    }
    ~Disc()
    {
        await([this] { return ended == reads; });
    }
    ngb::DiscRead reader()
    {
        return [this](uint64_t at, size_t count) {
            ++reads;
            const std::shared_ptr<void> end(nullptr,
                                            [this](void *) { ++ended; });
            while (held) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            if (gone || at > bytes.size() || count > bytes.size() - at) {
                ++failed;
                throw std::runtime_error("the disc is gone");
            }
            return Bytes(bytes.begin() + at, bytes.begin() + at + count);
        };
    }
};

void write(ngb::CopiedFile &copy, const Bytes &bytes)
{
    for (size_t at = 0; at < bytes.size(); at += piece) {
        copy.write(bytes.data() + at, std::min(piece, bytes.size() - at));
    }
}

std::string failure(const ngb::CopiedFile &copy, uint64_t at, size_t bytes)
{
    try {
        copy.read(at, bytes);
    } catch (const std::runtime_error &error) {
        return error.what();
    }
    return "";
}

Bytes part(const Bytes &bytes, size_t at, size_t count)
{
    return {bytes.begin() + at, bytes.begin() + at + count};
}

void check_equal()
{
    Disc disc(4 * piece + 100);
    ngb::CopiedFile copy(disc.reader());
    write(copy, disc.bytes);
    assert(copy.size() == disc.bytes.size());
    await([&] { return copy.held() == piece; });
    assert(copy.read(0, copy.size()) == disc.bytes);
    // Only the first write is still in memory.
    const unsigned before = disc.reads;
    assert(copy.read(8, piece - 8) == part(disc.bytes, 8, piece - 8));
    assert(disc.reads == before);
    assert(copy.read(piece, 1) == part(disc.bytes, piece, 1));
    assert(copy.read(4 * piece, 100) == part(disc.bytes, 4 * piece, 100));
    assert(disc.reads == before + 2);
    assert(failure(copy, copy.size(), 1) == "short utility archive");
    assert(failure(copy, copy.size() + 1, 0) == "short utility archive");
    // The disc goes away. What the copy refers to fails as the disc does.
    disc.gone = true;
    assert(failure(copy, 2 * piece, 1) == "the disc is gone");
    assert(failure(copy, piece - 1, 2) == "the disc is gone");
    assert(copy.read(0, piece) == part(disc.bytes, 0, piece));
}

void check_different()
{
    Disc disc(4 * piece);
    auto written = disc.bytes;
    for (size_t at : {size_t{5}, 2 * piece, 4 * piece - 1}) {
        written[at] ^= std::byte{1};
    }
    ngb::CopiedFile copy(disc.reader());
    write(copy, written);
    // The second write is the only one that equals the disc.
    await([&] { return copy.held() == 3 * piece; });
    await([&] { return disc.reads == 3; });
    assert(copy.read(0, copy.size()) == written);
    assert(copy.read(2 * piece - 1, 2) == part(written, 2 * piece - 1, 2));
    disc.gone = true;
    assert(copy.read(2 * piece, 2 * piece) ==
           part(written, 2 * piece, 2 * piece));
    assert(failure(copy, 2 * piece - 1, 2) == "the disc is gone");
}

void check_unread()
{
    // The disc goes away before anything could be compared, and the copy goes
    // on past the end of the disc's file.
    Disc disc(3 * piece);
    disc.gone = true;
    auto written = disc.bytes;
    written.resize(4 * piece);
    ngb::CopiedFile copy(disc.reader());
    write(copy, written);
    await([&] { return disc.failed == 3; });
    assert(copy.held() == written.size());
    assert(copy.read(0, copy.size()) == written);
    disc.gone = false;
    ngb::CopiedFile longer(disc.reader());
    write(longer, written);
    await([&] { return disc.failed == 4; });
    assert(longer.held() == 2 * piece);
    assert(longer.read(0, longer.size()) == written);
}

// What macOS counts as this process's own memory.
uint64_t footprint()
{
    task_vm_info_data_t info;
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    const auto result = task_info(mach_task_self(), TASK_VM_INFO,
                                  reinterpret_cast<task_info_t>(&info), &count);
    assert(result == KERN_SUCCESS);
    return info.phys_footprint;
}

void check_memory()
{
    // The comparisons fall behind by the whole copy. The Mac must get all of
    // it back, but for the first write.
    Disc disc(1024 * piece);
    disc.held = true;
    ngb::CopiedFile copy(disc.reader());
    const uint64_t before = footprint();
    write(copy, disc.bytes);
    assert(footprint() > before + disc.bytes.size() / 2);
    disc.held = false;
    // The serial utility queue compares all 64 MiB in a Debug build.
    await([&] { return copy.held() == piece; }, 40);
    await([&] { return footprint() < before + 16 * piece; });
}

void check_waiting()
{
    // A drive that does not answer holds up neither a write nor a read.
    Disc disc(3 * piece);
    disc.held = true;
    {
        ngb::CopiedFile copy(disc.reader());
        write(copy, disc.bytes);
        assert(copy.read(0, copy.size()) == disc.bytes);
        assert(copy.held() == copy.size());
        disc.held = false;
        await([&] { return copy.held() == piece; });
        disc.held = true;
    }
    // The game deletes one while it is compared.
    const unsigned before = disc.reads;
    {
        ngb::CopiedFile copy(disc.reader());
        write(copy, disc.bytes);
        await([&] { return disc.reads == before + 1; });
    }
    disc.held = false;
    await([&] { return disc.reads == before + 2; });
}
} // namespace

int main()
{
    check_equal();
    check_different();
    check_unread();
    check_memory();
    check_waiting();
    std::puts("A copy keeps in memory only what the disc does not have");
}
