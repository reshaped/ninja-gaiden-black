#include "app/utility_drive.h"
#include "archive_device.h"
#include "content/disc.h"
#include "file/install.h"
#include "file/partition.h"
#include "file/root.h"
#include "stream_device.h"
#include <cri_adxf.h>
#include <sj.h>
#include <sys/clonefile.h>
#include <unistd.h>
#include <algorithm>
#include <cassert>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

extern void install_copy_start(const char *name, const char *copy_name,
                               int archive);
extern unsigned char install_copy_ring[];

namespace
{
constexpr int ring_bytes = 0x10000; // As the source's copy worker uses.

// A copy-on-write clone, so that a test may change a file of the disc.
struct Clone {
    std::filesystem::path root;
    bool made = false;
    explicit Clone(const char *disc)
    {
        auto name = (std::filesystem::temp_directory_path() / "ngb-disc.XXXXXX")
                        .string();
        assert(mkdtemp(name.data()));
        root = name;
        made = !clonefile(disc, (root / "disc").c_str(), 0);
        assert(made || errno == EXDEV || errno == ENOTSUP);
    }
    ~Clone()
    {
        std::filesystem::remove_all(root);
    }
    Clone(const Clone &) = delete;
    Clone &operator=(const Clone &) = delete;
};

// What a read of the game brings, or nothing when it fails.
std::vector<std::byte> read_sectors(ADX_FS *file, int first, int count)
{
    std::vector<std::byte> bytes(size_t(count) * ADXF_DEF_SCT_SIZE);
    file->skpos = first;
    assert(ADXF_ReadNw(file, count, bytes.data()) == count);
    while (ADXF_GetStat(file) == ADXF_STAT_READING) {
    }
    if (ADXF_GetStat(file) != ADXF_STAT_READEND) {
        assert(ADXF_GetStat(file) == ADXF_STAT_ERROR);
        ADXF_Stop(file);
        return {};
    }
    return bytes;
}

// Let the source's own worker copy an archive to the utility drive, with one
// byte changed on the way. Then take the disc's file away under the copy. A
// read of what only the disc has must fail as a read of the disc does, and
// succeed again once the file is back.
void check_copy(const ngb::content::Disc &disc, size_t index,
                const std::filesystem::path &path)
{
    const auto &archive = disc.archives()[index];
    auto expected = disc.read_range(archive.path, 0, archive.size);
    const auto *member = &archive.members.front();
    for (const auto &one : archive.members) {
        member = one.sector_bytes > member->sector_bytes ? &one : member;
    }
    // Three whole writes of the largest member, and the second is changed.
    const size_t first = (member->offset / ring_bytes + 1) * ring_bytes;
    const size_t changed = first + ring_bytes;
    assert(changed + 2 * ring_bytes <= member->offset + member->size);

    std::strcpy(game_root, "D:\\");
    // The disc goes away in the middle. The worker waits for more, gives up and
    // leaves no copy.
    const auto away = path.string() + ".away";
    install_copy_start(archive.path.c_str(), archive.path.c_str(), int(index));
    for (bool gone = false; install_copy_status == INSTALL_COPYING;) {
        pass_utility_blank();
        ngb::service_stream_reads({});
        if (!gone && copied_bytes() == first) {
            std::filesystem::rename(path, away);
            gone = true;
        }
        service_utility();
    }
    assert(install_copy_status == INSTALL_COPY_TIMED_OUT);
    std::filesystem::rename(away, path);

    install_copy_start(archive.path.c_str(), archive.path.c_str(), int(index));
    for (bool spoiled = false; install_copy_status == INSTALL_COPYING;) {
        pass_utility_blank();
        if (!spoiled && copied_bytes() == changed) {
            // The ring is empty here, so this fills it with the next write.
            ngb::service_stream_reads({});
            install_copy_ring[9] ^= 1;
            expected[changed + 9] ^= std::byte{1};
            spoiled = true;
        }
        service_utility();
    }
    assert(install_copy_status == INSTALL_COPIED);
    const auto name = "Z:\\" + archive.path;
    const auto copy = ngb::utility_file(name.c_str());
    assert(copy && copy->size() == archive.size);
    // Its first write has the directory. All else but the changed one goes.
    const auto end =
        std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (copy->held() > 2 * ring_bytes) {
        assert(std::chrono::steady_clock::now() < end);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    assert(copy->held() == 2 * ring_bytes);

    auto *&record = partitions.partitions[index];
    record = static_cast<ADXF_PTINFO *>(::operator new(
        sizeof(ADXF_PTINFO) + archive.members.size() * sizeof(short) + 4));
    const auto load = [&] {
        assert(ADXF_LoadPartitionNw(int(index), name.c_str(), nullptr,
                                    record) == ADXF_ERR_OK);
        assert(ADXF_GetPtStat(int(index)) == ADXF_STAT_READEND);
    };
    load();
    auto *file = ADXF_OpenAfs(int(index), int(member - archive.members.data()));
    assert(file);
    const auto stream = ngb::mounted_stream(name);
    assert(stream && stream->size == archive.size);
    constexpr int write_sectors = ring_bytes / ADXF_DEF_SCT_SIZE;
    const int skip = int((first - member->offset) / ADXF_DEF_SCT_SIZE);
    const auto check = [&](size_t at, int count, bool reads) {
        const size_t bytes = size_t(count) * ADXF_DEF_SCT_SIZE;
        const std::vector<std::byte> wanted(expected.begin() + at,
                                            expected.begin() + at + bytes);
        const auto brought = read_sectors(
            file, skip + int((at - first) / ADXF_DEF_SCT_SIZE), count);
        assert(brought == (reads ? wanted : std::vector<std::byte>()));
        bool failed = false;
        try {
            assert(stream->read(at, bytes) == wanted);
        } catch (const std::exception &) {
            failed = true;
        }
        assert(failed != reads);
    };
    check(first, 3 * write_sectors, true);
    std::filesystem::rename(path, away);
    check(first, write_sectors, false);
    check(first, 3 * write_sectors, false);
    check(changed, write_sectors, true);
    // The game's own thread checks the directory, and must not wait or stop.
    load();
    std::filesystem::rename(away, path);
    check(first, 3 * write_sectors, true);
    ADXF_Close(file);
    std::printf("%s copied, %zu of %zu bytes in memory\n", archive.path.c_str(),
                copy->held(), size_t(copy->size()));
}
} // namespace

// Stream an archive as the utility install does. Its first bytes must arrive
// before its last ones are read, or the source takes a slow drive for a dead
// one. The mount refuses a file that changes, so change this one midway.
int check_archive_pieces(const char *root)
{
    const Clone clone(root);
    if (!clone.made) {
        std::puts("The temporary directory cannot clone the disc. Skipped");
        return 77;
    }
    // Mount through a link, as a player may keep the disc on another drive. The
    // system has folders there that nobody may read. A closed folder of the
    // game's own is refused.
    using std::filesystem::perms;
    const auto link = clone.root / "link";
    std::filesystem::create_directory_symlink(clone.root / "disc", link);
    std::filesystem::create_directory(link / ".Trashes");
    std::filesystem::permissions(link / ".Trashes", perms::none);
    const ngb::content::Disc disc(link);
    std::filesystem::permissions(link / ".Trashes", perms::owner_all);
    bool refused = false;
    std::filesystem::permissions(link / "movie", perms::none);
    try {
        const ngb::content::Disc closed(link);
    } catch (const std::system_error &error) {
        refused = error.code() == std::errc::permission_denied;
    }
    std::filesystem::permissions(link / "movie", perms::owner_all);
    assert(refused);
    ngb::ArchiveDevice mounted(disc, ngb::ReadPace{});
    const auto archives = disc.archives();
    const auto archive = std::ranges::find_if(archives, [](const auto &item) {
        return item.size > 4 << 20 && item.size < 16 << 20;
    });
    assert(archive != archives.end());
    const auto bytes = disc.read_range(archive->path, 0, archive->size);

    alignas(4) static unsigned char ring[ring_bytes];
    SJRBF_Init();
    auto *joint = SJRBF_Create(ring, ring_bytes, 0);
    auto *file = ADXF_Open(("d:\\" + archive->path).c_str(), nullptr);
    // An empty read ends at once. The game waits for that.
    assert(file && !ADXF_ReadNw(file, 0, ring));
    assert(ADXF_GetStat(file) == ADXF_STAT_READEND);
    assert(joint && ADXF_ReadSj32(file, ADXF_GetFsizeSct(file), joint));

    size_t received = 0;
    auto take = [&] {
        ngb::service_stream_reads({});
        SJCK chunk{};
        joint->vtbl->GetChunk(joint, SJ_LIN_DATA, ring_bytes, &chunk);
        assert(chunk.len > 0 && received + chunk.len <= bytes.size());
        assert(!std::memcmp(chunk.data, bytes.data() + received, chunk.len));
        received += chunk.len;
        joint->vtbl->PutChunk(joint, SJ_LIN_FREE, &chunk);
    };
    // The whole archive arrives in order.
    while (received < bytes.size()) {
        take();
    }
    assert(ADXF_GetStat(file) == ADXF_STAT_READEND);
    ADXF_Close(file);

    check_copy(disc, size_t(archive - archives.begin()),
               clone.root / "disc" / archive->path);

    received = 0;
    // The handle keeps this name.
    const auto name = "d:\\" + archive->path;
    file = ADXF_Open(name.c_str(), nullptr);
    assert(file && ADXF_ReadSj32(file, ADXF_GetFsizeSct(file), joint));
    take();
    const auto changed = clone.root / "disc" / archive->path;
    std::filesystem::last_write_time(changed,
                                     std::filesystem::last_write_time(changed) +
                                         std::chrono::hours(1));
    // What was read before the change still arrives.
    for (;;) {
        ngb::service_stream_reads({});
        if (!joint->vtbl->GetNumData(joint, SJ_LIN_DATA)) {
            break;
        }
        take();
    }
    assert(ADXF_GetStat(file) == ADXF_STAT_ERROR && received < bytes.size());
    std::printf("%s streamed in pieces, %zu of %zu bytes before a change to it "
                "was noticed\n",
                archive->path.c_str(), received, bytes.size());
    ADXF_Close(file);
    joint->vtbl->Destroy(joint);
    return 0;
}
