// The drive and the thread behind the game's save list. The profile holds U:
// and no alternate title is mounted. The source worker runs on the simulation
// thread, which owns the profile's connection.
#include "save_devices.h"
#include "save/save_file.h"
#include "save/save_list.h"
#include <winerror.h>
#include <cassert>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace
{
struct Listing {
    LPTHREAD_START_ROUTINE run;
    void *parameter;
    unsigned long status = STILL_ACTIVE;
    unsigned turns;
    SaveListing calls;
} listing;

ngb::Profile::Volume volume(const char *root)
{
    assert(!std::strcmp(root, title_root) || !std::strcmp(root, saves_root));
    ngb::Profile::Volume info{};
    if (!ngb::Profile::volume(info)) {
        throw std::runtime_error("cannot query profile volume");
    }
    return info;
}
} // namespace

void *start_listing(LPTHREAD_START_ROUTINE run, void *parameter)
{
    assert(parameter == &save_slots && !listing.run);
    listing = {run, parameter, STILL_ACTIVE, 2, {}};
    return &listing;
}

const SaveListing *finished_listing()
{
    return listing.status ? nullptr : &listing.calls;
}

void service_listing()
{
    if (listing.run && !--listing.turns) {
        // One that throws is over too.
        const auto run = std::exchange(listing.run, nullptr);
        listing.status = run(listing.parameter);
    }
}

BOOL GetExitCodeThread(void *handle, unsigned long *code)
{
    assert(handle == &listing && code);
    *code = listing.status;
    if (*code == STILL_ACTIVE) {
        ++listing.calls.busy;
    } else {
        ++listing.calls.done;
    }
    return 1;
}

BOOL GetDiskFreeSpaceExA(const char *root, ULARGE_INTEGER *available,
                         ULARGE_INTEGER *total, ULARGE_INTEGER *free_bytes)
{
    const auto info = volume(root);
    if (available) {
        available->QuadPart = info.available;
    }
    if (total) {
        total->QuadPart = info.total;
    }
    if (free_bytes) {
        free_bytes->QuadPart = info.free;
    }
    return 1;
}

unsigned long XGetDiskClusterSizeA(const char *root)
{
    return volume(root).cluster;
}

unsigned long XMountAlternateTitleA(const char *root, unsigned long title,
                                    char *drive)
{
    assert(!std::strcmp(root, saves_root) && title == OTHER_TITLE_ID && drive);
    ++listing.calls.mounts;
    return ERROR_FILE_NOT_FOUND;
}
