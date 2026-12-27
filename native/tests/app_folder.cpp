// How the app reads what it was started with, and what it says about a folder
// that it cannot play from. Every folder here is made up.
#include "app/arguments.h"
#include "app/disc_folder.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdlib.h>
#include <string>
#include <string_view>
#include <sys/resource.h>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

namespace
{
struct Folder {
    fs::path path;
    Folder()
    {
        std::string name = fs::temp_directory_path() / "ngb-folder-XXXXXX";
        if (!mkdtemp(name.data())) {
            std::abort();
        }
        path = name;
    }
    ~Folder()
    {
        std::error_code error;
        fs::remove_all(path, error);
    }
};

void put(const fs::path &file, std::string_view text)
{
    std::ofstream(file) << text;
}

std::string complaint(const fs::path &folder)
{
    try {
        ngb::app::open_disc(folder);
    } catch (const ngb::app::DiscComplaint &error) {
        std::printf("%s\n", error.what());
        return error.what();
    }
    assert(!"The folder was taken");
    return {};
}

bool says(const std::string &text, std::string_view part)
{
    return text.find(part) != std::string::npos;
}

void check_complaints(const fs::path &root)
{
    assert(says(complaint(root / "gone"), "There is no folder"));
    assert(says(complaint(root / "gone" / "disc"), "There is no folder"));
    // Another error is not a word about the folder.
    fs::create_symlink("loop", root / "loop");
    assert(says(complaint(root / "loop"), "cannot be read: "));

    put(root / "disc.iso", "an image");
    assert(says(complaint(root / "disc.iso"), "cannot read a disc image"));
    assert(says(complaint(root / "disc.iso" / "disc"), "There is no folder"));

    const auto parent = root / "parent";
    fs::create_directories(parent / "movie");
    auto text = complaint(parent);
    assert(says(text, "no default.xbe") && !says(text, "inside it"));

    // Another version, or a file that only has the name.
    const auto other = parent / "extracted";
    fs::create_directory(other);
    put(other / "Default.XBE", "XBEH");
    assert(says(complaint(other), "plays no other version"));
    text = complaint(parent);
    assert(says(text, "The folder extracted inside it has one"));

    // Without a free descriptor nobody can look into the folder.
    rlimit files, none{0, 0};
    getrlimit(RLIMIT_NOFILE, &files);
    none.rlim_max = files.rlim_max;
    setrlimit(RLIMIT_NOFILE, &none);
    text = complaint(other);
    setrlimit(RLIMIT_NOFILE, &files);
    assert(says(text, "cannot be read: "));

    // A folder behind a link is as good as any other.
    fs::create_directory_symlink(other, root / "link");
    assert(says(complaint(root / "link"), "plays no other version"));

    fs::permissions(other, fs::perms::none);
    text = complaint(other);
    fs::permissions(other, fs::perms::owner_all);
    assert(says(text, "does not let NGB read"));
}

void check_arguments()
{
    using Words = std::vector<const char *>;
    const auto none = ngb::app::read_arguments({});
    assert(none && !none->folder && !none->play.flash_step);
    const auto folder = ngb::app::read_arguments(Words{"disc"});
    assert(folder && folder->folder == "disc" && !folder->play.flash_step);
    const auto option = ngb::app::read_arguments(Words{"--flash-step"});
    assert(option && !option->folder && option->play.flash_step);
    for (const auto &words :
         {Words{"--flash-step", "disc"}, Words{"disc", "--flash-step"}}) {
        const auto both = ngb::app::read_arguments(words);
        assert(both && both->folder == "disc" && both->play.flash_step);
    }
    // The picture is sharp and wide unless one of these options comes, before
    // or after the others. The original look has the original's shape too.
    const auto sharp = ngb::sharp_quality();
    assert(none->play.quality == sharp && option->play.quality == sharp);
    assert(none->play.widescreen && option->play.widescreen);
    const auto original = ngb::app::read_arguments(
        Words{"disc", "--original-look", "--flash-step"});
    assert(original && original->folder == "disc" &&
           original->play.quality == ngb::RenderQuality{} &&
           !original->play.widescreen && original->play.flash_step);
    const auto narrow = ngb::app::read_arguments(Words{"--4:3"});
    assert(narrow && !narrow->play.widescreen &&
           narrow->play.quality == sharp && !narrow->play.flash_step);
    for (const auto &words : {Words{"--4:3", "--flash-step", "disc"},
                              Words{"disc", "--flash-step", "--4:3"}}) {
        const auto all = ngb::app::read_arguments(words);
        assert(all && all->folder == "disc" && all->play.flash_step &&
               !all->play.widescreen);
    }
    // The recorded way to the first fight is only in the tests' program.
    for (const auto &words :
         {Words{"disc", "disc"}, Words{"--from-fight"}, Words{"-x", "disc"}}) {
        assert(!ngb::app::read_arguments(words));
    }
}
} // namespace

int main()
{
    check_arguments();
    const Folder folder;
    check_complaints(folder.path);
}
