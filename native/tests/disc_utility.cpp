// What the game's own install and listing of the saves leave behind.
#include "archive_device.h"
#include "app/save_devices.h"
#include "app/utility_drive.h"
#include "content/disc.h"
#include "file/install.h"
#include "file/partition.h"
#include "save/save_list.h"
#include <cri_adxf.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <strings.h>
#include <thread>
#include <vector>

extern "C" volatile int svm_lock_depth;

// A finished search of a new profile leaves every slot free to write.
void check_listing(const ngb::Profile &profile)
{
    const auto *listing = finished_listing();
    assert(listing && listing->busy && listing->done == 1 &&
           listing->mounts == 1);
    for (int slot = 0; slot < SAVE_SLOTS; ++slot) {
        const auto &entry = save_slots.entries[slot];
        assert(entry.result == SAVE_LIST_EMPTY && !entry.directory[0] &&
               !entry.name[0] && profile.game_revision(slot) == 0);
    }
}

void check_utility()
{
    assert(utility_drive().idle && !svm_lock_depth);
    assert(install_copy_status == INSTALL_COPY_IDLE);
    assert(partitions_load_status == PARTITIONS_LOAD_IDLE);
    auto saved = ngb::utility_file("Z:\\instinfo.ins");
    assert(saved && saved->size() == sizeof(install_record));
    const auto record = saved->read(0, saved->size());
    assert(!std::memcmp(record.data(), &install_record, record.size()));
    assert(install_record_get(INSTALL_PLAY_ARCHIVE));
    const auto &disc = ngb::mounted_disc();
    size_t copied = 0;
    uint64_t total = 0;
    for (int i = 0; i < INSTALL_ARCHIVES; ++i) {
        if (!install_record_get(i)) {
            continue;
        }
        assert(size_t(i) < disc.archives().size());
        const auto &info = disc.archives()[i];
        auto path = std::string("Z:\\") + info.path;
        auto copy = ngb::utility_file(path.c_str());
        assert(copy && copy->size() == info.size);
        const auto whole = copy->read(0, info.size);
        assert(whole == disc.read_range(info.path, 0, info.size));
        assert(partitions.states[i] == PARTITION_FROM_COPY);
        auto *file = ADXF_OpenAfs(i, 0);
        assert(file && !strcasecmp(file->fname, path.c_str()));
        const auto range = info.members.front();
        assert(range.sector_bytes);
        std::vector<std::byte> bytes(range.sector_bytes);
        auto count = ADXF_GetFsizeSct(file);
        assert(ADXF_ReadNw(file, count, bytes.data()) == count);
        while (ADXF_GetStat(file) == ADXF_STAT_READING) {
            std::this_thread::yield();
        }
        assert(ADXF_GetStat(file) == ADXF_STAT_READEND);
        ADXF_Close(file);
        assert(!std::memcmp(bytes.data(), whole.data() + range.offset,
                            bytes.size()));
        ++copied;
        total += info.size;
    }
    assert(copied > 1 && utility_drive().files == copied + 1);
    std::printf(
        "install_sync -> %zu cached partitions, %llu bytes, prompt ready\n",
        copied, total);
}
