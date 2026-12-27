#include "archive_device.h"
#include "model_bindings.h"
#include "stop.h"
#include "content/disc.h"
#include "content/xbe_view.h"
#include "save/watched_totals.h"
#include "text/texts.h"
#include "file/directory.h"
#include "file/partition.h"
#include <cri_adxf.h>
#include <dispatch/dispatch.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <future>
#include <optional>
#include <random>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>
#include <string>
#include <strings.h>
#include <thread>

extern int partitions_load_current;

namespace
{
using Bytes = std::vector<std::byte>;
using Read = std::packaged_task<Bytes()>;
using Clock = std::chrono::steady_clock;
struct Handle {
    ADX_FS file{};
    size_t partition{}, member{};
    std::future<Bytes> pending;
    // When the game asked, until a delay is reported.
    std::optional<Clock::time_point> asked;
    // Status polls that this read still answers with busy.
    unsigned busy{};
    ngb::ArchiveCopy copy;
    // One piece of a stream, and how much of it and of the file has been sent.
    Bytes piece;
    size_t piece_sent{};
    size_t sent{};
};
struct PartitionLoad {
    int index{-1};
    int state{ADXF_STAT_STOP};
    std::string path;
    ngb::ArchiveCopy copy;
};
struct Reader {
    ngb::content::Disc disc;
    std::optional<ngb::ReadPace> pace;
    // Its output for a seed is the same with every standard library.
    std::mt19937 lengths{pace ? pace->seed.value_or(0) : 0};
    std::array<Handle, ADXF_OBJ_MAX> handles{};
    std::array<ngb::ArchiveCopy, ADXF_PART_MAX> copies{};
    // The partitions whose table of members the library has read.
    std::array<bool, ADXF_PART_MAX> loaded{};
    PartitionLoad load{};
    std::array<std::byte, ngb::directory_capacity> directory_input{};
    FileDirectory directory{};
    std::array<int, UINT8_MAX + WATCHED_GROUPS> salts{};
};
thread_local Reader *active;
thread_local ngb::DriveTest drive_test;

Handle &handle(ADX_FS *file)
{
    if (active) {
        for (auto &item : active->handles) {
            if (&item.file == file && item.file.used) {
                return item;
            }
        }
    }
    throw std::runtime_error("inactive ADXF handle");
}

std::string name(const Handle &item)
{
    return std::string(item.file.fname) + " member " +
           std::to_string(item.member) + " sector " +
           std::to_string(item.file.rdstpos);
}

// Name a read that never ends. This thread cannot count a test's own limit
// while it waits, so stop just before that would.
void await(Handle &item)
{
    if (item.pending.wait_for(std::chrono::seconds(4)) !=
        std::future_status::ready) {
        throw std::runtime_error("read never finished: " + name(item));
    }
}

// The game waits for a read without end, and a disk that has to spin up first
// is slow but not broken. So the read goes on. Say once what it waits for.
void report_delay(Handle &item)
{
    if (item.asked && Clock::now() - *item.asked > std::chrono::seconds(10)) {
        item.asked.reset();
        std::fprintf(stderr, "read still waits after ten seconds: %s\n",
                     name(item).c_str());
    }
}

unsigned read_length()
{
    const auto &pace = active->pace;
    if (!pace || !pace->seed) {
        return pace ? pace->polls : 0;
    }
    return unsigned(active->lengths() % (pace->polls + 1));
}

// Has the worker's result reached this poll?
bool arrived(Handle &item)
{
    if (!active->pace) {
        if (item.pending.wait_for(std::chrono::seconds(0)) ==
            std::future_status::ready) {
            return true;
        }
        report_delay(item);
        return false;
    }
    if (item.busy) {
        --item.busy;
        return false;
    }
    await(item);
    return true;
}

// Disc has checked the directory and every AFS sector sum. Fill the caller's
// record as the library does once it has read the archive's own table.
void fill_record(size_t part, const char *path)
{
    const auto &archive = active->disc.archives()[part];
    auto &record = *partitions.partitions[part];
    record = {};
    record.size = int(sizeof(ADXF_PTINFO) + archive.members.size() * 2) / 4 * 4;
    record.nfile = int(archive.members.size());
    record.nentry = static_cast<unsigned short>(record.nfile);
    std::snprintf(record.fname, sizeof(record.fname), "%s", path);
    auto *table = reinterpret_cast<unsigned short *>(
        reinterpret_cast<char *>(&record) + offsetof(ADXF_PTINFO, top));
    table[0] = static_cast<unsigned short>(archive.members.front().offset /
                                           ADXF_DEF_SCT_SIZE);
    for (size_t i = 0; i < archive.members.size(); ++i) {
        table[i + 1] = static_cast<unsigned short>(
            archive.members[i].sector_bytes / ADXF_DEF_SCT_SIZE);
    }
    active->loaded[part] = true;
}

void execute(void *context)
{
    std::unique_ptr<Read> request(static_cast<Read *>(context));
    (*request)();
}
} // namespace

namespace ngb
{
void test_drive(DriveTest answer)
{
    drive_test = std::move(answer);
}

const content::Disc &mounted_disc()
{
    if (!active) {
        throw std::runtime_error("no disc mounted on this thread");
    }
    return active->disc;
}

std::optional<ReadPace> mounted_pace()
{
    return active ? active->pace : std::nullopt;
}

int *watched_salts()
{
    if (!active) {
        throw std::runtime_error("watched totals need a mounted executable");
    }
    return active->salts.data();
}

void *directory_buffer()
{
    if (!active) {
        throw std::runtime_error("directory read with no disc");
    }
    return active->directory_input.data();
}

FileDirectory *bind_directory(const void *source, size_t bytes)
{
    if (!active || !source || bytes > directory_capacity) {
        throw std::runtime_error("invalid directory buffer");
    }
    auto next = content::decode_directory(
        {static_cast<const std::byte *>(source), bytes});
    // Archive extents and member numbers were checked against this index
    // at mount. A replacement requires a new generation of the mount.
    if (next != active->disc.directory()) {
        throw std::runtime_error("directory changed since disc mount");
    }
    return &active->directory;
}

struct ArchiveDevice::Mount {
    Reader reader;
    std::vector<FileEntry> files;
    std::vector<ArchiveEntry> archives;
    std::vector<std::vector<short>> members;
    Mount(const content::Disc &disc, std::optional<ReadPace> pace)
        : reader{disc, pace}
    {
        const auto &image = disc.xbe();
        auto row = image.field(content::layout::program_texts_7);
        const uint32_t text = row.u32(4 + TEXT_OTHER * 4);
        const uint32_t first = text & ~3U;
        const uint32_t end = first + sizeof(reader.salts);
        auto words = image.field({"watched totals", ".rdata", first, end,
                                  uint32_t(reader.salts.size()), sizeof(int)});
        for (size_t i = 0; i < reader.salts.size(); ++i) {
            reader.salts[i] = words.i32(i * sizeof(int));
        }
        const auto &index = disc.directory();
        for (const auto &file : index.files) {
            files.push_back({int(file.size), file.kind, {}});
        }
        for (const auto &archive : index.archives) {
            members.emplace_back(archive.files.begin(), archive.files.end());
            auto &entry = archives.emplace_back();
            entry.files = members.back().data();
            entry.count = short(members.back().size());
            if (archive.name.size() >= sizeof(entry.name)) {
                throw std::runtime_error("unterminated archive name");
            }
            std::memcpy(entry.name, archive.name.c_str(),
                        archive.name.size() + 1);
        }
        auto &directory = reader.directory;
        directory.files = files.data();
        directory.archives = archives.data();
        directory.archive_count = unsigned(archives.size());
    }
};

ArchiveDevice::ArchiveDevice(const content::Disc &disc,
                             std::optional<ReadPace> pace)
    : mount(std::make_unique<Mount>(disc, pace))
{
    if (active || loaded_directory->directory ||
        partitions.flags[PARTITIONS_SET_UP]) {
        throw std::runtime_error("archive device already mounted");
    }
    active = &mount->reader;
}

ArchiveDevice::~ArchiveDevice()
{
    active = nullptr;
    for (auto *partition : partitions.partitions) {
        ::operator delete(partition);
    }
    partitions = {};
    partitions_load_status = PARTITIONS_LOAD_IDLE;
    partitions_load_current = -1;
    *loaded_directory = {};
}
} // namespace ngb

// Take a free handle for one member, as the name in fname.
static ADX_FS *open_member(int partition, int member, const char *fname)
{
    const auto &archive = active->disc.archives()[partition];
    if (member < 0 || size_t(member) >= archive.members.size()) {
        return nullptr;
    }
    const auto &range = archive.members[member];
    for (auto &item : active->handles) {
        if (item.file.used) {
            continue;
        }
        item.copy = active->copies[partition];
        item.partition = partition;
        item.member = member;
        auto &file = item.file;
        file = {};
        file.used = 1;
        file.stat = ADXF_STAT_STOP;
        file.ofst = file.open_ofst = int(range.offset / ADXF_DEF_SCT_SIZE);
        file.fnsct = file.open_fnsct =
            int(range.sector_bytes / ADXF_DEF_SCT_SIZE);
        file.fsize = int(range.sector_bytes);
        file.fname = fname;
        return &file;
    }
    return nullptr;
}

ADX_FS *ADXF_OpenAfs(int partition, int member)
{
    if (!active || partition < 0 ||
        size_t(partition) >= active->disc.archives().size() ||
        !active->loaded[partition]) {
        return nullptr;
    }
    return open_member(partition, member,
                       partitions.partitions[partition]->fname);
}

// The library opens a track's archive by name and reads the member's sectors.
int ADXF_GetFnameRangeEx(int part, int member, char *name, void **directory,
                         int *first, int *count)
{
    *directory = nullptr;
    *first = *count = -1;
    if (!active || part < 0 || size_t(part) >= active->disc.archives().size() ||
        !active->loaded[part]) {
        return ADXF_ERR_PRM;
    }
    const auto &members = active->disc.archives()[part].members;
    if (member < 0 || size_t(member) >= members.size()) {
        return ADXF_ERR_PRM;
    }
    const auto &record = *partitions.partitions[part];
    std::memcpy(name, record.fname, sizeof(record.fname));
    *first = int(members[member].offset / ADXF_DEF_SCT_SIZE);
    *count = int(members[member].sector_bytes / ADXF_DEF_SCT_SIZE);
    ngb::note_operation("stream of member " + std::to_string(member) + " of " +
                        record.fname);
    return ADXF_ERR_OK;
}

int ADXF_GetFsizeSct(ADX_FS *file)
{
    return handle(file).file.fnsct;
}

int ADXF_GetFsizeByte(ADX_FS *file)
{
    return file ? handle(file).file.fsize : ADXF_ERR_PRM;
}

int ADXF_ReadNw(ADX_FS *file, int count, void *destination)
{
    if (!file || !destination || uintptr_t(destination) % 4 || count < 0) {
        return ADXF_ERR_PRM;
    }
    auto &item = handle(file);
    if (item.pending.valid()) {
        return 0;
    }
    count = std::min(count, file->fnsct - file->skpos);
    if (count <= 0) {
        file->stat = ADXF_STAT_READEND;
        return 0;
    }
    file->buf = destination;
    file->bsize = count * ADXF_DEF_SCT_SIZE;
    file->rqsct = count;
    file->rdsct = 0;
    file->rdstpos = file->ofst + file->skpos;
    file->stat = ADXF_STAT_READING;
    const auto &members = active->disc.directory().archives[item.partition];
    const int id = members.files[item.member];
    ngb::note_operation("read of file " + std::to_string(id));
    const auto answer =
        drive_test ? drive_test(id, file->fname) : ngb::DriveAnswer::data;
    // Each request has its own future. Stopping or closing it discards the
    // only way to publish the result. Workers never see the destination.
    auto work = std::make_unique<Read>(
        [disc = active->disc, part = item.partition, copy = item.copy, answer,
         at = uint64_t(file->rdstpos) * ADXF_DEF_SCT_SIZE,
         size = size_t(file->bsize)] {
            if (answer == ngb::DriveAnswer::error) {
                throw std::runtime_error("the test's drive cannot read this");
            }
            if (answer == ngb::DriveAnswer::late) {
                std::this_thread::sleep_for(ngb::late_read);
            }
            if (copy) {
                return copy->read(at, size);
            }
            const auto &archive = disc.archives()[part];
            return disc.read_range(archive.path, at, size);
        });
    item.pending = work->get_future();
    item.asked = Clock::now();
    item.busy = read_length();
    dispatch_async_f(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0),
                     work.release(), execute);
    return count;
}

int ADXF_GetStat(ADX_FS *file)
{
    if (!file) {
        return ADXF_ERR_PRM;
    }
    auto &item = handle(file);
    if (!file->sjflag && item.pending.valid() && arrived(item)) {
        try {
            auto bytes = item.pending.get();
            if (bytes.size() != size_t(file->bsize)) {
                throw std::runtime_error("short archive transfer");
            }
            ngb::model_bytes_replaced(file->buf, bytes.size());
            std::memcpy(file->buf, bytes.data(), bytes.size());
            file->rdsct = file->rqsct;
            file->skpos += file->rdsct;
            file->stat = ADXF_STAT_READEND;
        } catch (const std::exception &error) {
            std::fprintf(stderr, "ADXF %s member %zu sector %d: %s\n",
                         file->fname, item.member, file->rdstpos, error.what());
            file->stat = ADXF_STAT_ERROR;
        }
        file->buf = nullptr;
    }
    return file->stat;
}

int ADXF_Stop(ADX_FS *file)
{
    if (!file) {
        return ADXF_ERR_PRM;
    }
    auto &item = handle(file);
    item.pending = {};
    file->buf = nullptr;
    file->stat = ADXF_STAT_STOP;
    file->sjflag = 0;
    file->sj = nullptr;
    item.sent = item.piece_sent = 0;
    Bytes().swap(item.piece);
    return file->skpos;
}

void ADXF_Close(ADX_FS *file)
{
    if (file) {
        ADXF_Stop(file);
        handle(file).copy.reset();
        file->used = 0;
    }
}

namespace
{
// Only mounted top-level AFS paths can establish a new partition binding.
bool archive_path(const char *path, char drive, const std::string &name)
{
    return path && (path[0] == drive || path[0] == drive + 'a' - 'A') &&
           path[1] == ':' && (path[2] == '\\' || path[2] == '/') &&
           !strcasecmp(path + 3, name.c_str());
}
} // namespace

int ADXF_LoadPartitionNw(int part, const char *path, void *directory,
                         ADXF_PTINFO *record)
{
    if (!active || directory || part < 0 ||
        size_t(part) >= active->disc.archives().size() ||
        record != partitions.partitions[part] || !path ||
        std::strlen(path) >= sizeof(record->fname)) {
        return ADXF_ERR_PRM;
    }
    auto &load = active->load;
    if (load.state == ADXF_STAT_READING) {
        return ADXF_ERR_FATAL;
    }
    load = {part, ADXF_STAT_ERROR, path, {}};
    ngb::note_operation("load of archive " + load.path);
    const auto &archive = active->disc.archives()[part];
    if (archive_path(path, 'Z', archive.path)) {
        load.copy = ngb::utility_file(path);
        if (!load.copy) {
            return ADXF_ERR_FATAL;
        }
    } else if (!archive_path(path, 'D', archive.path)) {
        return ADXF_ERR_PRM;
    }
    load.state = ADXF_STAT_READING;
    return ADXF_ERR_OK;
}

int ADXF_GetPtStat(int part)
{
    if (!active || part < 0 || active->load.index != part) {
        return ADXF_ERR_PRM;
    }
    auto &load = active->load;
    if (load.state == ADXF_STAT_READING) {
        const auto &archive = active->disc.archives()[part];
        if (load.copy) {
            // The directory is within the copy's first write, so this thread
            // waits for no drive.
            const auto &copy = *load.copy;
            const auto start = copy.read(0, 8);
            const auto entries = ngb::content::decode_afs(
                copy.read(0, ngb::content::afs_header_size(start)),
                copy.size());
            if (copy.size() != archive.size ||
                entries.size() != archive.members.size()) {
                throw std::runtime_error("wrong size of " + load.path);
            }
            for (size_t i = 0; i < entries.size(); ++i) {
                auto &entry = archive.members[i];
                if (entries[i].size != entry.size ||
                    entries[i].offset != entry.offset) {
                    throw std::runtime_error("changed directory of " +
                                             load.path);
                }
            }
        }
        // The verified table is identical. Keep open reads pinned to their
        // old backing and switch only future opens to the new bytes.
        fill_record(size_t(part), load.path.c_str());
        active->copies[part] = std::move(load.copy);
        load.state = ADXF_STAT_READEND;
    }
    return load.state;
}

void ADXF_StopPtLd()
{
    if (active && active->load.state == ADXF_STAT_READING) {
        active->load.state = ADXF_STAT_STOP;
        active->load.copy.reset();
    }
}

// The game asks again without end when this fails, so stop here instead.
ADX_FS *ADXF_Open(const char *path, void *directory)
{
    const auto archives = ngb::mounted_disc().archives();
    const auto archive =
        std::find_if(archives.begin(), archives.end(), [&](auto &item) {
            return archive_path(path, 'D', item.path);
        });
    if (directory || archive == archives.end() || archive->size > INT_MAX) {
        throw std::runtime_error(std::string("no archive to open at ") + path);
    }
    auto *file = open_member(int(archive - archives.begin()), 0, path);
    if (!file) {
        throw std::runtime_error(std::string("no free handle for ") + path);
    }
    handle(file).copy.reset();
    file->ofst = file->open_ofst = 0;
    file->fsize = int(archive->size);
    file->fnsct = file->open_fnsct =
        int((archive->size + ADXF_DEF_SCT_SIZE - 1) / ADXF_DEF_SCT_SIZE);
    return file;
}

static std::chrono::milliseconds stream_delay;
void ngb::delay_stream_read(std::chrono::milliseconds time)
{
    stream_delay = time;
}

// The utility install calls the drive dead when nothing arrives for five
// seconds. Read a stream in pieces, so that a slow drive still shows progress.
static void read_piece(Handle &item)
{
    constexpr size_t most = 1 << 20;
    const size_t size = std::min(most, size_t(item.file.fsize) - item.sent);
    auto work = std::make_unique<Read>(
        [disc = active->disc, part = item.partition, at = item.sent, size,
         delay = std::exchange(stream_delay, {})] {
            std::this_thread::sleep_for(delay);
            return disc.read_range(disc.archives()[part].path, at, size);
        });
    item.pending = work->get_future();
    dispatch_async_f(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0),
                     work.release(), execute);
}

// Take the next piece if it has arrived. A piece that the disc could not bring
// ends the stream, and the game's worker gives up when no more data comes.
static bool take_piece(Handle &item, std::chrono::nanoseconds most)
{
    if (active->pace) {
        await(item);
    } else if (item.pending.wait_for(most) != std::future_status::ready) {
        return false;
    }
    try {
        item.piece = item.pending.get();
    } catch (const std::exception &error) {
        std::fprintf(stderr, "ADXF stream of %s: %s\n", item.file.fname,
                     error.what());
        item.file.stat = ADXF_STAT_ERROR;
        return false;
    }
    item.piece_sent = 0;
    return true;
}

int ADXF_ReadSj32(ADX_FS *file, int count, SJ_OBJ *joint)
{
    if (!file || !joint || count < 0) {
        return ADXF_ERR_PRM;
    }
    auto &item = handle(file);
    if (file->stat == ADXF_STAT_READING || !count) {
        return 0;
    }
    if (file->ofst || file->skpos || count != file->fnsct || item.copy) {
        throw std::runtime_error("expected a complete disc archive stream");
    }
    ngb::note_operation(std::string("stream of archive ") + file->fname);
    file->sj = joint;
    file->sjflag = 1;
    file->rqsct = count;
    file->stat = ADXF_STAT_READING;
    read_piece(item);
    return count;
}

bool ngb::service_stream_reads(std::chrono::nanoseconds most)
{
    bool reading = false;
    for (auto &item : active->handles) {
        auto &file = item.file;
        if (!file.used || !file.sjflag || file.stat != ADXF_STAT_READING) {
            continue;
        }
        auto *sj = file.sj;
        while (sj->vtbl->GetNumData(sj, SJ_LIN_FREE)) {
            if (item.pending.valid() && !take_piece(item, most)) {
                reading |= file.stat == ADXF_STAT_READING;
                break;
            }
            const int left = int(item.piece.size() - item.piece_sent);
            SJCK chunk{};
            sj->vtbl->GetChunk(sj, SJ_LIN_FREE, left, &chunk);
            if (!chunk.data || chunk.len <= 0 || chunk.len > left) {
                throw std::runtime_error("invalid stream joint chunk");
            }
            std::memcpy(chunk.data, item.piece.data() + item.piece_sent,
                        chunk.len);
            sj->vtbl->PutChunk(sj, SJ_LIN_DATA, &chunk);
            item.piece_sent += chunk.len;
            item.sent += chunk.len;
            if (item.sent == size_t(file.fsize)) {
                break;
            }
            // Read ahead while the game uses what it has.
            if (item.piece_sent == item.piece.size()) {
                read_piece(item);
            }
        }
        file.rdsct = file.skpos = int(item.sent / ADXF_DEF_SCT_SIZE);
        if (item.sent == size_t(file.fsize)) {
            file.rdsct = file.skpos = file.rqsct;
            file.stat = ADXF_STAT_READEND;
        }
    }
    return reading;
}
