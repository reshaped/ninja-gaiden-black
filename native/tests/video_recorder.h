#pragma once
#include <filesystem>
#include <memory>

namespace ngb::frame
{
class Frame;
}

// Writes frames to a silent MP4 as the app would show them, 720 lines high and
// 60 a second. Finish it, so that the caller learns what went wrong at the end.
class VideoRecorder
{
  public:
    // The file must not be there yet.
    VideoRecorder(const std::filesystem::path &path, const char *shaders);
    ~VideoRecorder();
    // Show a frame for so many sixtieths of a second.
    void append(const ngb::frame::Frame &frame, int sixtieths);
    void finish();

  private:
    struct Writer;
    std::unique_ptr<Writer> writer;
};
