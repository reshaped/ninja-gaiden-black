#include "disc_folder.h"
#include <strings.h>
#include <system_error>

namespace ngb::app
{
namespace
{
namespace fs = std::filesystem;
constexpr const char *executable = "default.xbe";

[[noreturn]] void refuse_access(const fs::path &folder)
{
    throw DiscComplaint("macOS does not let NGB read " + folder.string() +
                        ". Allow it under Privacy & Security in System "
                        "Settings, or move the folder.");
}

bool access_refused(const std::error_code &error)
{
    return error == std::errc::permission_denied ||
           error == std::errc::operation_not_permitted;
}

[[noreturn]] void refuse_unread(const fs::path &folder,
                                const std::error_code &error)
{
    if (access_refused(error)) {
        refuse_access(folder);
    }
    throw DiscComplaint(folder.string() +
                        " cannot be read: " + error.message() + ".");
}

// A disc's names keep no case.
bool has_executable(const fs::path &folder, std::error_code &error)
{
    for (fs::directory_iterator at(folder, error), end; !error && at != end;
         at.increment(error)) {
        if (!strcasecmp(at->path().filename().c_str(), executable)) {
            return true;
        }
    }
    return false;
}

void check_root(const fs::path &folder)
{
    std::error_code error;
    if (has_executable(folder, error)) {
        return;
    }
    if (error) {
        refuse_unread(folder, error);
    }
    std::string text = folder.string() +
                       " has no default.xbe, so it is not the root of an "
                       "extracted disc.";
    for (fs::directory_iterator at(folder, error), end; !error && at != end;
         at.increment(error)) {
        std::error_code inside;
        if (at->is_directory(inside) && has_executable(at->path(), inside)) {
            text += " The folder " + at->path().filename().string() +
                    " inside it has one. Choose that folder.";
            break;
        }
    }
    throw DiscComplaint(text);
}

// The mount reads the archives, but not the movies. The game stops when it asks
// for one that is missing.
void check_movies(const content::Disc &disc)
{
    for (const auto &movie : disc.bindings().movies) {
        const auto name = "movie/" + movie;
        if (!disc.file_size(name)) {
            throw std::runtime_error(name + " is empty");
        }
    }
}
} // namespace

content::Disc open_disc(const fs::path &chosen)
{
    std::error_code error;
    // The mount refuses a path that ends in a link.
    const auto folder = fs::canonical(chosen, error);
    if (error == std::errc::no_such_file_or_directory ||
        error == std::errc::not_a_directory) {
        throw DiscComplaint("There is no folder " + chosen.string() + ".");
    }
    if (error) {
        refuse_unread(chosen, error);
    }
    if (!fs::is_directory(folder, error)) {
        throw DiscComplaint(chosen.string() +
                            " is a file. NGB needs the folder that the disc "
                            "was extracted to, and cannot read a disc image.");
    }
    check_root(folder);
    try {
        content::Disc disc(folder);
        check_movies(disc);
        return disc;
    } catch (const content::WrongExecutable &) {
        throw DiscComplaint(
            "The default.xbe in " + folder.string() +
            " is not that of the North American Ninja Gaiden Black. NGB plays "
            "no other version.");
    } catch (const std::system_error &problem) {
        if (access_refused(problem.code())) {
            refuse_access(folder);
        }
        throw DiscComplaint("The disc in " + folder.string() +
                            " cannot be read: " + problem.what() + ".");
    } catch (const std::runtime_error &problem) {
        throw DiscComplaint("The disc in " + folder.string() +
                            " is not complete: " + problem.what() +
                            ". Extract it again.");
    }
}
} // namespace ngb::app
