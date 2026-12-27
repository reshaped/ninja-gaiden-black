// Where the saves of a player's session go. The home folder is a temporary one,
// so the real saves are never touched.
#include "mac/player_profile.h"
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <unistd.h>

int main()
{
    namespace fs = std::filesystem;
    auto pattern =
        (fs::canonical(fs::temp_directory_path()) / "ngb-home-XXXXXX").string();
    assert(mkdtemp(pattern.data()));
    const fs::path home = pattern;
    assert(!setenv("CFFIXED_USER_HOME", home.c_str(), 1));
    const auto folder = home / "Library/Application Support/NGB";

    const fs::path place = ngb::mac::player_profile();
    assert(place == folder / "profile.sqlite");
    assert(fs::is_directory(folder) && !fs::exists(place));

    // A later session finds the same file, and the first one's saves in it.
    std::ofstream(place) << "saved";
    assert(ngb::mac::player_profile() == place && fs::file_size(place) == 5);

    // Saves on another disk, behind a link, are named by where they really are.
    fs::rename(folder, home / "elsewhere");
    fs::create_directory_symlink(home / "elsewhere", folder);
    assert(ngb::mac::player_profile() == home / "elsewhere/profile.sqlite");

    // A folder that cannot be made is an error, never a place that is lost.
    fs::remove(folder);
    std::ofstream(folder) << "in the way";
    bool refused = false;
    try {
        ngb::mac::player_profile();
    } catch (const std::runtime_error &) {
        refused = true;
    }
    assert(refused);
    fs::remove_all(home);
}
