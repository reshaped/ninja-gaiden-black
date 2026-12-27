// The utility drive writes nothing to the Mac. No player files or host paths
// are opened for writing. A copy refers to the disc's file where the two are
// equal, and holds the rest in memory. The recovered worker runs on a stack of
// its own, on the same thread as the original install lists.
#include "utility_drive.h"
#include "archive_device.h"
#include "display_device.h"
#include "fiber.h"
#include "save_devices.h"
#include "content/disc.h"
#include "movie_device.h"
#include "file/install.h"
#include "file/partition.h"
#include "save/save_list.h"
#include <cri_adxf.h>
#include <thread>
#include "system/task.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

extern unsigned long install_copy_thread(void *);
extern unsigned long save_list_read_thread(void *);
// Of the joints' lock. Nothing may wait inside it.
extern "C" volatile int svm_lock_depth;
extern ADX_FS *install_copy_adxf;
extern SJ_OBJ *install_copy_stream;
bool find_open;

namespace
{
using Bytes = std::vector<std::byte>;
std::unordered_map<std::string, ngb::ArchiveCopy> files;
struct Output {
    std::string name;
    std::shared_ptr<ngb::CopiedFile> file;
};
Output archive, record;
Bytes directory_read;
// A file on the disc that is open by its name.
struct Named {
    std::string name;
    Bytes bytes;
} named;

// Time here has the unit of a blank's period.
constexpr unsigned long long a_second = ngb::BlankPeriod::den;

struct Worker {
    std::unique_ptr<ngb::SideThread> stack;
    bool running;
    bool ended;
    bool copied; // in its last turn
    unsigned long long wait;
    std::chrono::steady_clock::time_point ran;
} worker{};
unsigned turns_worked;
bool copy_is_played;
size_t drive_answers = SIZE_MAX;
unsigned long long time_passed;

std::string key(const char *path)
{
    assert(path && (*path == 'Z' || *path == 'z') && path[1] == ':' &&
           path[2] == '\\');
    std::string name(path + 3);
    assert(!name.empty() && name.find_first_of("/\\:") == std::string::npos &&
           name.find("..") == std::string::npos);
    for (auto &ch : name) {
        if (ch >= 'A' && ch <= 'Z') {
            ch += 'a' - 'A';
        }
    }
    return name;
}

void run_copy()
{
    install_copy_thread(nullptr);
    std::abort();
}
} // namespace

ngb::ArchiveCopy ngb::utility_file(const char *path)
{
    auto it = files.find(key(path));
    return it == files.end() ? nullptr : it->second;
}

void play_copy()
{
    copy_is_played = true;
}

bool played_copy()
{
    return copy_is_played;
}

UtilityDrive utility_drive()
{
    return {!find_open && !worker.stack && worker.ended &&
                archive.name.empty() && record.name.empty(),
            files.size()};
}

void silence_drive(size_t copied)
{
    drive_answers = copied;
}

size_t copied_bytes()
{
    return archive.file ? archive.file->size() : 0;
}

unsigned worker_turns()
{
    return turns_worked;
}

void *FindFirstFileA(const char *name, WIN32_FIND_DATAA *data)
{
    assert(!find_open);
    std::string path;
    uint64_t size;
    if (*name == 'Z' || *name == 'z') {
        auto copy = ngb::utility_file(name);
        if (!copy) {
            return INVALID_HANDLE_VALUE;
        }
        path = key(name);
        size = copy->size();
    } else {
        path = ngb::movie_path(name);
        size = ngb::mounted_disc().file_size(path);
    }
    *data = {};
    data->nFileSizeLow = uint32_t(size);
    data->nFileSizeHigh = size >> 32;
    assert(path.size() < sizeof(data->cFileName));
    std::strcpy(data->cFileName, path.c_str() + (path.rfind('/') + 1));
    find_open = true;
    return &find_open;
}

void *CreateFileA(const char *path, unsigned long access, unsigned long share,
                  void *security, unsigned long creation, unsigned long flags,
                  void *existing)
{
    if (access == GENERIC_READ && (*path == 'Z' || *path == 'z')) {
        assert(share == (FILE_SHARE_READ | FILE_SHARE_WRITE) && !security &&
               creation == OPEN_EXISTING && !flags && !existing);
        if (!ngb::utility_file(path)) {
            return INVALID_HANDLE_VALUE;
        }
        throw std::runtime_error("the game opened an existing utility file");
    }
    if (access == GENERIC_READ) {
        assert(!security && creation == OPEN_EXISTING && !flags && !existing);
        const auto &disc = ngb::mounted_disc();
        if (share == (FILE_SHARE_READ | FILE_SHARE_WRITE)) {
            assert(named.name.empty() && (*path == 'D' || *path == 'd') &&
                   path[1] == ':' && path[2] == '\\');
            // This throws for a name that is not on the disc.
            named = {path + 3, disc.read_named(path + 3)};
            return &named;
        }
        assert(share == FILE_SHARE_READ);
        auto name = disc.bindings().directory_name;
        assert(directory_read.empty() && (std::string("d:\\") + name == path ||
                                          std::string("D:\\") + name == path));
        directory_read = disc.read_named(name, ngb::directory_capacity);
        return &directory_read;
    }
    assert(access == GENERIC_WRITE && !security && !flags && !existing);
    auto name = key(path);
    auto &out = worker.running ? archive : record;
    if (worker.running) {
        assert(!share && creation == CREATE_ALWAYS && name.ends_with(".afs"));
    } else {
        assert(share == (FILE_SHARE_READ | FILE_SHARE_WRITE) &&
               creation == OPEN_ALWAYS && name == "instinfo.ins");
    }
    assert(out.name.empty());
    out.name = name;
    out.file = std::make_shared<ngb::CopiedFile>(
        [disc = ngb::mounted_disc(), name](uint64_t at, size_t bytes) {
            return disc.read_range(name, at, bytes);
        });
    return &out;
}

unsigned long GetFileSize(void *file, unsigned long *high)
{
    if (file == &named) {
        assert(!named.name.empty() && high && named.bytes.size() <= UINT32_MAX);
        *high = 0;
        return named.bytes.size();
    }
    assert(file == &directory_read && !directory_read.empty() && !high);
    return directory_read.size();
}

BOOL ReadFile(void *file, void *buffer, unsigned long length,
              unsigned long *read, OVERLAPPED *overlapped)
{
    if (file == &named) {
        assert(!named.name.empty() && !overlapped &&
               length == named.bytes.size());
        std::memcpy(buffer, named.bytes.data(), length);
        *read = length;
        return 1;
    }
    assert(file == &directory_read && !overlapped &&
           length == directory_read.size());
    assert(buffer == ngb::directory_buffer() &&
           length <= ngb::directory_capacity);
    std::memcpy(buffer, directory_read.data(), length);
    *read = length;
    return 1;
}

unsigned long SetFilePointer(void *file, long offset, long *high,
                             unsigned long method)
{
    assert(file == &archive && !copied_bytes() && !offset && !high &&
           method == FILE_BEGIN);
    return 0;
}

BOOL WriteFile(void *file, const void *buffer, unsigned long length,
               unsigned long *written, OVERLAPPED *overlapped)
{
    assert(!overlapped && (file == &archive || file == &record));
    auto &out = *static_cast<Output *>(file);
    assert(!out.name.empty());
    out.file->write(buffer, length);
    *written = length;
    return 1;
}

BOOL CloseHandle(void *handle)
{
    if (handle == INVALID_HANDLE_VALUE) {
        return 0;
    }
    if (handle == &directory_read) {
        assert(!directory_read.empty());
        directory_read.clear();
    } else if (handle == &named) {
        assert(!named.name.empty());
        named = {};
    } else if (handle == &find_open) {
        assert(find_open);
        find_open = false;
    } else if (handle == &worker) {
        assert(worker.ended && !worker.stack);
    } else {
        assert(handle == &archive || handle == &record);
        auto &out = *static_cast<Output *>(handle);
        assert(!out.name.empty());
        files[out.name] = std::move(out.file);
        out = {};
    }
    return 1;
}

BOOL DeleteFileA(const char *path)
{
    return files.erase(key(path)) != 0;
}

void *CreateThread(void *attributes, unsigned long size,
                   LPTHREAD_START_ROUTINE start, void *parameter,
                   unsigned long flags, unsigned long *id)
{
    if (start == save_list_read_thread) {
        assert(!attributes && !size && !flags && !id);
        return start_listing(start, parameter);
    }
    assert(!attributes && !parameter && !flags && !id && !worker.stack);
    assert(start == install_copy_thread);
    worker = {};
    worker.stack = std::make_unique<ngb::SideThread>(run_copy);
    return &worker;
}

unsigned long XGetGameRegion()
{
    return XC_GAME_REGION_NA;
}

void Sleep(unsigned long milliseconds)
{
    assert(worker.running && !svm_lock_depth && milliseconds);
    worker.wait = milliseconds * a_second / 1000;
    worker.stack->pause();
}

void ExitThread(unsigned long code)
{
    assert(worker.running && !svm_lock_depth && !code);
    worker.ended = true;
    worker.stack->pause();
    std::abort();
}

unsigned long WaitForSingleObject(void *handle, unsigned long wait)
{
    assert(handle == &worker && !wait);
    return worker.ended ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}

unsigned long GetTickCount()
{
    return static_cast<uint32_t>(time_passed * 1000 / a_second);
}

void pass_utility_blank()
{
    constexpr unsigned long long blank = ngb::BlankPeriod::num;
    time_passed += blank;
    worker.wait -= (std::min)(worker.wait, blank);
}

// Fill the worker's ring from what the drive has read. Wait for that if needed.
// Return whether the Mac still waits for the drive.
static bool answer_reads(std::chrono::nanoseconds most)
{
    return copied_bytes() < drive_answers && ngb::service_stream_reads(most);
}

// Whether the worker's next poll finds a chunk, which is a full ring or the end
// of its archive.
static bool chunk_waits()
{
    auto *ring = install_copy_stream;
    return ADXF_GetStat(install_copy_adxf) == ADXF_STAT_READEND ||
           !ring->vtbl->GetNumData(ring, SJ_LIN_FREE);
}

static void run_worker()
{
    const size_t before = copied_bytes();
    ++turns_worked;
    worker.running = true;
    worker.stack->resume();
    worker.running = false;
    worker.copied = copied_bytes() > before;
    if (worker.ended) {
        worker.stack.reset();
    }
}

// The source copies a chunk and sleeps, which is a megabyte a second. End the
// sleep early when the turn before it copied a chunk and the next one is there.
// Every poll that finds nothing still comes after a whole sleep, so the source
// gives up on a drive after the same time.
static void run_played_worker()
{
    using Clock = std::chrono::steady_clock;
    const auto end = Clock::now() + played_copy_budget;
    for (auto now = Clock::now(); worker.stack && now < end;
         now = Clock::now()) {
        if (worker.wait && !worker.copied) {
            return;
        }
        const bool reading = answer_reads(end - now);
        if ((worker.wait && !chunk_waits()) ||
            (reading && now - worker.ran < played_slow_poll)) {
            return;
        }
        worker.ran = now;
        run_worker();
    }
}

void service_utility()
{
    service_listing();
    if (copy_is_played) {
        run_played_worker();
    } else if (worker.stack && !worker.wait) {
        // Turns can take next to no time at this rate. Give real asynchronous
        // reads the worker's remaining poll interval before counting an empty
        // ring as a timeout.
        answer_reads(std::chrono::milliseconds(50));
        run_worker();
    }
}
