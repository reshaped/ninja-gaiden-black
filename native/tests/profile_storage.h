#pragma once
#include <cstdint>
#include <filesystem>

struct TemporaryProfile {
    std::filesystem::path path;
    TemporaryProfile();
    ~TemporaryProfile();
    TemporaryProfile(const TemporaryProfile &) = delete;
    TemporaryProfile &operator=(const TemporaryProfile &) = delete;
};

// Drive the game's settings and save callers over disposable profiles. The
// caller supplies the display that the main menu's brightness goes to.
void check_profile_storage();

// Let another session load the game in slot 0 and save it again with this much
// money, a step later. It has a mount of its own. The save keeps its name.
void save_in_another_session(int money);

// Read a number from the committed rows of the mounted profile through a
// second connection. The game's own copy cannot answer for the file.
int64_t stored(const char *query);
