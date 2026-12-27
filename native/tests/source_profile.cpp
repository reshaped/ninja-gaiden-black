// The game's own save callers against the SQLite profile, with no disc. Every
// record is synthetic, and so are the save names' formats.
#include "profile_storage.h"
#include "app/save_devices.h"
#include "stop.h"
#include "profile.h"
#include "save/save_file.h"
#include "save/save_list.h"
#include "save/system_save.h"
#include "text/font.h"
#include <d3d8.h>
#include <cassert>
#include <cstdio>
#include <cstring>

extern void protect_unused_devices();
extern unsigned long save_list_read_thread(void *);

void *CreateThread(void *attributes, unsigned long size,
                   LPTHREAD_START_ROUTINE start, void *parameter,
                   unsigned long flags, unsigned long *id)
{
    assert(start == save_list_read_thread && !attributes && !size && !flags &&
           !id);
    return start_listing(start, parameter);
}

// The settings add the time since startup to the time played.
unsigned long GetTickCount()
{
    static unsigned long ticks;
    return ticks += 1000 / 60;
}

// The main menu applies the brightness it has just read. No display shows it.
void D3DDevice_SetGammaRamp(unsigned int, const D3DGAMMARAMP *ramp)
{
    assert(ramp);
}

// Stop after a write, with the database open.
static __attribute__((noinline)) void force_profile_stop()
{
    TemporaryProfile folder;
    std::printf("Profile folder %s\n", folder.path.parent_path().c_str());
    ngb::Profile profile(folder.path.c_str());
    SystemSave settings{};
    assert(ngb::read_settings(&settings, sizeof(settings), nullptr) ==
           SAVE_NOT_FOUND);
    system_save_reset(&settings);
    assert(ngb::write_settings(&settings, sizeof(settings), nullptr) ==
           SAVE_OK);
    assert(profile.revision() == 2);
}

int main(int argc, char **argv)
{
    ngb::report_stops();
    protect_unused_devices();
    if (argc == 3 && !std::strcmp(argv[1], "--stop")) {
        force_profile_stop();
        return 0;
    }
    // The fixture has no fonts. Give the main menu's notice one with no images,
    // which leaves its text out of the picture.
    fonts[FONT_OTHER_SMALL].reader.read = [](int *, const char *) { return 0; };
    assert(!finished_listing());
    check_profile_storage();
}
