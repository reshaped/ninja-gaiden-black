// What the app was started with.
#pragma once
#include "play.h"
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>

namespace ngb::app
{
struct Arguments {
    std::optional<std::filesystem::path> folder; // of the extracted disc
    PlayOptions play;
};

// Take a word that says how to play. Return false for any other.
bool read_option(PlayOptions &play, std::string_view word);
// Read the words after the program's name, in any order. Return nothing if one
// of them does not fit.
std::optional<Arguments> read_arguments(std::span<const char *const> words);
} // namespace ngb::app
