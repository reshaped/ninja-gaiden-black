#include "stream_device.h"
#include "stop.h"
#include "content/disc.h"
#include "adx/adxm.h"
#include "adx/cvfs.h"
#include "adx/svm.h"
#include "adx/wxci.h"
#include <cri_adxf.h>
#include <dispatch/dispatch.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <future>
#include <memory>
#include <random>
#include <stdexcept>
#include <strings.h>
#include <utility>

// The file device. It keeps the rules of the library's own one for the Xbox,
// sdk/adx/wxci.c, over the mounted disc.
namespace
{
using Bytes = std::vector<std::byte>;
using Read = std::packaged_task<Bytes()>;
constexpr int most_sectors = 512; // of one read

struct File {
    bool used{};
    int stat{CVFS_STAT_STOP};
    std::string name;
    ngb::StreamFile source;
    int sectors{}, position{};
    // The read that the library asked for, from the place the file had then. A
    // pass of the server starts it.
    int request{}, from{};
    size_t bytes{}; // of the file in it
    void *buffer{};
    bool asked{};
    std::future<Bytes> pending;
    // Passes of the server that the read still outlasts.
    unsigned busy{};
};
std::array<File, WXCI_HANDLE_MAX> files;
ngb::StreamOpener opener;
std::optional<ngb::ReadPace> pace;
std::mt19937 lengths;
CvFsErrorFunc heard;
void *hearer;

void complain(const std::string &what, File *file = nullptr)
{
    std::fprintf(stderr, "stream device: %s\n", what.c_str());
    if (heard) {
        heard(hearer, what.c_str(), file);
    }
}

File &open_file(void *handle)
{
    for (auto &file : files) {
        if (&file == handle && file.used) {
            return file;
        }
    }
    throw std::runtime_error("inactive file of a stream");
}

unsigned read_length()
{
    if (!pace || !pace->seed) {
        return pace ? pace->polls : 0;
    }
    return unsigned(lengths() % (pace->polls + 1));
}

void execute(void *context)
{
    std::unique_ptr<Read> request(static_cast<Read *>(context));
    (*request)();
}

void start_read(File &file)
{
    const uint64_t at = uint64_t(file.from) * CVFS_DEFAULT_SCT_LEN;
    file.bytes =
        size_t((std::min)(uint64_t(file.request) * CVFS_DEFAULT_SCT_LEN,
                          file.source.size - at));
    // The worker never sees the library's buffer. A read that is stopped loses
    // its future, and with it the only way to that buffer.
    auto work = std::make_unique<Read>(
        [read = file.source.read, at, bytes = file.bytes] {
            return read(at, bytes);
        });
    file.asked = false;
    file.pending = work->get_future();
    file.busy = read_length();
    dispatch_async_f(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0),
                     work.release(), execute);
}

// Has the worker's result reached this pass of the server?
bool arrived(File &file)
{
    if (!pace) {
        return file.pending.wait_for(std::chrono::seconds(0)) ==
               std::future_status::ready;
    }
    if (file.busy) {
        --file.busy;
        return false;
    }
    if (file.pending.wait_for(std::chrono::seconds(4)) !=
        std::future_status::ready) {
        throw std::runtime_error("read never finished: " + file.name +
                                 " sector " + std::to_string(file.from));
    }
    return true;
}

void finish_read(File &file)
{
    const size_t whole = size_t(file.request) * CVFS_DEFAULT_SCT_LEN;
    try {
        const auto bytes = file.pending.get();
        if (bytes.size() != file.bytes) {
            throw std::runtime_error("read " + std::to_string(bytes.size()) +
                                     " bytes of " + std::to_string(file.bytes));
        }
        std::memcpy(file.buffer, bytes.data(), bytes.size());
        // The rest of a file's last sector is clear.
        std::memset(static_cast<std::byte *>(file.buffer) + bytes.size(), 0,
                    whole - bytes.size());
        file.position += file.request;
        file.stat = CVFS_STAT_READEND;
    } catch (const std::exception &error) {
        file.stat = CVFS_STAT_ERROR;
        complain(file.name + " sector " + std::to_string(file.from) + ": " +
                     error.what(),
                 &file);
    }
}

void run_reads()
{
    for (auto &file : files) {
        if (!file.used || file.stat != CVFS_STAT_READING) {
            continue;
        }
        if (file.asked) {
            start_read(file);
        }
        if (arrived(file)) {
            finish_read(file);
        }
    }
}

void hear_errors(CvFsErrorFunc function, void *object)
{
    heard = function;
    hearer = object;
}

void *open_name(const char *name, void *directory, int mode)
{
    if (!name || directory || mode != CVFS_OPEN_READ) {
        throw std::runtime_error("unknown way to open a file of a stream");
    }
    auto file = std::find_if(files.begin(), files.end(),
                             [](const File &one) { return !one.used; });
    if (file == files.end()) {
        complain("no free handle for " + std::string(name));
        return nullptr;
    }
    auto source = opener ? opener(name) : ngb::mounted_stream(name);
    if (!source) {
        complain("no file " + std::string(name));
        return nullptr;
    }
    *file = {};
    file->used = true;
    file->name = name;
    file->sectors =
        int((source->size + CVFS_DEFAULT_SCT_LEN - 1) / CVFS_DEFAULT_SCT_LEN);
    file->source = std::move(*source);
    return &*file;
}

int seek(void *handle, int sectors, int origin)
{
    auto &file = open_file(handle);
    switch (origin) {
    case CVFS_SEEK_SET:
        break;
    case CVFS_SEEK_CUR:
        sectors += file.position;
        break;
    case CVFS_SEEK_END:
        sectors += file.sectors;
        break;
    default:
        throw std::runtime_error("unknown origin of a stream's seek: " +
                                 std::to_string(origin));
    }
    file.position = std::clamp(sectors, 0, file.sectors);
    return file.position;
}

int tell(void *handle)
{
    return open_file(handle).position;
}

int ask_read(void *handle, int sectors, void *buffer)
{
    auto &file = open_file(handle);
    if (sectors < 0 || (sectors && !buffer) || uintptr_t(buffer) % 4) {
        throw std::runtime_error("invalid read of a stream");
    }
    if (!sectors) {
        file.stat = CVFS_STAT_READEND;
        return 0;
    }
    // One file reads at a time. The library asks again at its next pass.
    for (const auto &other : files) {
        if (other.used && other.stat == CVFS_STAT_READING) {
            return 0;
        }
    }
    file.buffer = buffer;
    file.from = file.position;
    file.request =
        (std::min)({sectors, file.sectors - file.position, most_sectors});
    if (!file.request) {
        if (file.stat != CVFS_STAT_ERROR) {
            file.stat = CVFS_STAT_READEND;
        }
        return 0;
    }
    file.stat = CVFS_STAT_READING;
    file.asked = true;
    return file.request;
}

// The Xbox waits here for the disc. No blank passes for the game meanwhile, and
// it never looks at what the read brought.
void stop_read(void *handle)
{
    auto &file = open_file(handle);
    if (file.stat == CVFS_STAT_READING) {
        file.stat = CVFS_STAT_STOP;
        file.pending = {};
    }
    file.asked = false;
}

void close_file(void *handle)
{
    if (handle) {
        stop_read(handle);
        open_file(handle) = {};
    }
}

int read_stat(void *handle)
{
    return open_file(handle).stat;
}

int answer(void *, int question, int, int)
{
    if (question != CVFS_OPT_FULL_NAME) {
        throw std::runtime_error("unknown question to the stream device: " +
                                 std::to_string(question));
    }
    // No. A name comes without the part that names its device.
    return -1;
}

CvFsInterface make_calls()
{
    CvFsInterface calls{};
    calls.ExecServer = run_reads;
    calls.EntryErrFunc = hear_errors;
    calls.Open = open_name;
    calls.Close = close_file;
    calls.Seek = seek;
    calls.Tell = tell;
    calls.ReqRd = ask_read;
    calls.StopTr = stop_read;
    calls.GetStat = read_stat;
    calls.OptFn1 = answer;
    return calls;
}
CvFsInterface calls = make_calls();
} // namespace

namespace ngb
{
std::optional<StreamFile> mounted_stream(const std::string &path)
{
    if (path.size() < 4 || path[1] != ':' || path[2] != '\\') {
        return {};
    }
    if (path[0] == 'Z' || path[0] == 'z') {
        auto copy = utility_file(path.c_str());
        if (!copy) {
            return {};
        }
        return StreamFile{copy->size(), [copy](uint64_t at, size_t bytes) {
                              return copy->read(at, bytes);
                          }};
    }
    if (path[0] != 'D' && path[0] != 'd') {
        return {};
    }
    const auto &disc = mounted_disc();
    for (const auto &archive : disc.archives()) {
        if (!strcasecmp(path.c_str() + 3, archive.path.c_str())) {
            return StreamFile{archive.size, [disc, name = archive.path](
                                                uint64_t at, size_t bytes) {
                                  return disc.read_range(name, at, bytes);
                              }};
        }
    }
    return {};
}

void open_streams_with(StreamOpener next)
{
    opener = std::move(next);
}

void pace_streams(std::optional<ReadPace> next)
{
    pace = next;
    lengths.seed(pace ? pace->seed.value_or(0) : 0);
}
} // namespace ngb

void wxCiInit()
{
    for (auto &file : files) {
        file = {};
    }
    ngb::pace_streams(ngb::mounted_pace());
}

// The library ends with its files closed. A read that is still under way keeps
// the bytes to itself.
void wxCiFinish()
{
    for (auto &file : files) {
        file = {};
    }
}

// The root for names without a drive. Every name here has one, and open_name
// finds nothing for any other.
void wxCiSetRootDir(const char *)
{
}

void *wxCiGetInterface()
{
    return &calls;
}

// The library's threads. On the Xbox one runs the players at each blank, one
// the files, and the game's own loop the rest. Here the blank does the first
// two in that order, so a run can be repeated.
namespace
{
int thread_setups;

void hold(void *)
{
}

int test_and_set(int *flag)
{
    return !std::exchange(*flag, 1);
}

// Nothing hears these errors on the Xbox. Each is a mistake in how the library
// is used here.
void stop_on_error(void *, const char *message)
{
    std::fprintf(stderr, "ADX library: %s\n", message);
    std::abort();
}
} // namespace

AdxmCreateThreadFunc adxm_create_thread;

void ADXM_SetupThrd(AdxmThreadPriorities *)
{
    if (!thread_setups++) {
        SVM_Init();
        // One thread runs everything here. The library still counts its locks.
        SVM_SetCbLock(hold, nullptr);
        SVM_SetCbUnlock(hold, nullptr);
        SVM_SetCbTestAndSet(test_and_set);
        SVM_EntryErrFunc(stop_on_error, nullptr);
    }
}

// From here on no blank runs the players.
void ADXM_ShutdownThrd()
{
    if (!--thread_setups) {
        SVM_Finish();
    }
}

int adxm_is_setup()
{
    return thread_setups != 0;
}

int adxm_exec_main()
{
    return adxm_run_servers();
}

void ngb::pass_stream_blank()
{
    if (!adxm_is_setup()) {
        return;
    }
    SVM_Lock();
    SVM_ExecSvrVsync();
    SVM_Unlock();
    SVM_ExecSvrFs();
}

// archive_device.cpp has the files that the game itself reads. The library
// starts, ends and runs them with its own.
void ADXF_Init()
{
}

void ADXF_Finish()
{
}

void ADXF_ExecServer()
{
}

// The library times how long a ring takes to start. One here starts at once, so
// it never asks how fast this counter runs.
BOOL QueryPerformanceCounter(LARGE_INTEGER *count)
{
    count->QuadPart = 0;
    return 1;
}
