#pragma once
#include "archive_device.h"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

// What the ADX library asks of the Xbox below its players: a file device and
// threads that work at each blank. sdk/adx decides what to read, and when. It
// decodes, loops, retries and reports. This only brings the bytes.
namespace ngb
{
// A file that the library has opened. read runs on a worker and throws when it
// cannot bring all of the bytes.
struct StreamFile {
    uint64_t size{};
    std::function<std::vector<std::byte>(uint64_t at, size_t bytes)> read;
};
// Open a file by the name that the library has for it. Nothing means that there
// is no such file.
using StreamOpener =
    std::function<std::optional<StreamFile>(const std::string &path)>;
// An archive on the mounted disc or its copy on the utility drive.
std::optional<StreamFile> mounted_stream(const std::string &path);
// Open the files that the library asks for from now on with this instead, for a
// test. Null goes back to mounted_stream.
void open_streams_with(StreamOpener opener);
// Give the library's reads a pace. They start with the mounted disc's. Its seed
// starts a sequence for them alone, so that they leave the game's reads as they
// were.
void pace_streams(std::optional<ReadPace> pace);

// A blank has passed for the library's threads, if the game has started them.
void pass_stream_blank();
} // namespace ngb
