// What the hunt for stops needs from Metal. The Xbox SDK's headers and those of
// macOS cannot be read together.
#pragma once
#include "metal/quality.h"
#include <memory>

namespace ngb::frame
{
class Frame;
}

// The darkest and the brightest value of any color in a picture.
struct Levels {
    int low = 0, high = 255;
};

// Draws each picture off the screen, as the window's queue would.
class HuntPictures
{
  public:
    HuntPictures(const char *shaders, ngb::RenderQuality quality);
    ~HuntPictures();
    void draw(const ngb::frame::Frame &frame);
    // Of the last picture. This waits for the GPU.
    Levels levels();
    void write(const char *path);
    // The same as a window of this size shows it.
    void write_shown(const char *path, unsigned width, unsigned height);
    // A part of the picture itself.
    void write_part(const char *path, unsigned x, unsigned y, unsigned width,
                    unsigned height);
    // How long the GPU took for it, in milliseconds.
    double drawing_time();
    unsigned lines() const;

  private:
    struct State;
    std::unique_ptr<State> state;
};
