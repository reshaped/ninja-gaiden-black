#pragma once

namespace ngb::content
{
class Disc;
}

void check_booted_models();
void check_booted_streams();
void check_disc_streams();
void wait_title();
void check_disc_profile();
void check_disc_pixels();
void check_disc_vertices();
enum class BootRun {
    Title,
    Stream,
    Unshown,
    Connected,
    Options,
    DamagedSettings,
    DamagedOrder,
    FailedRead,
    DeadDrive,
    SlowDrive,
    Attract,
    Continue,
    StaleContinue,
    RefusedSave,
    SaveOver,
    SyntheticStart,
    Link
};
void check_disc_title(BootRun run);
// The disc under every run, for tests that compare its own bytes.
extern const ngb::content::Disc *mounted_disc;
