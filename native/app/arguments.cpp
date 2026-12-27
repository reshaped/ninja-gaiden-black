#include "arguments.h"

bool ngb::app::read_option(PlayOptions &play, std::string_view word)
{
    if (word == "--flash-step") {
        play.flash_step = true;
    } else if (word == "--4:3") {
        play.widescreen = false;
    } else if (word == "--original-look") {
        // The console's picture as a whole.
        play.quality = {};
        play.widescreen = false;
    } else {
        return false;
    }
    return true;
}

std::optional<ngb::app::Arguments>
ngb::app::read_arguments(std::span<const char *const> words)
{
    Arguments read;
    for (const std::string_view word : words) {
        if (read_option(read.play, word)) {
            continue;
        }
        if (word.starts_with('-') || read.folder) {
            return {};
        }
        read.folder = word;
    }
    return read;
}
