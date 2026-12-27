// create and submit on one owner. a missing drawable only skips presentation
#ifndef NGB_METAL_RENDERER_H
#define NGB_METAL_RENDERER_H

#include "frame/frame.h"
#include "metal/library.h"
#include "metal/quality.h"

#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

namespace ngb
{

// A finished picture.
struct Target {
    uint64_t revision;
    uint32_t width, height;
    bool operator==(const Target &) const = default;
};

// Timing for one display copy. All times are seconds. A zero presented
// time is an unconfirmed display and must not count as a shown frame.
struct Presentation {
    uint64_t revision, generation, tick, replaced;
    double wait, gpu_start, gpu_end, presented;
};

struct PictureCache {
    size_t pictures = 0, bytes = 0;
};

class Renderer
{
  public:
    static constexpr unsigned in_flight = 2;
    // load bundled shaders by default, or use this directory for local tests
    explicit Renderer(NSString *directory = nil,
                      ShaderMode mode = bundled_shaders());
    ~Renderer();
    id<MTLDevice> device() const;
    void quality(RenderQuality value);
    RenderQuality quality() const;

    // BGRA8Unorm layer on device(), or nil for offscreen only
    void submit(const frame::Frame &frame, CAMetalLayer *layer = nil,
                uint64_t tick = 0);
    // Refit the last picture to a resized drawable without drawing it again.
    void redisplay(CAMetalLayer *layer);
    // Captured per submission. Called on the worker or GPU completion thread.
    // The handler must not call the renderer. Submitting, reading back,
    // draining and destroying can each wait for the thread that it runs on.
    // A corrupt game picture invalidates the images of later pictures.
    void on_picture_error(void (^handler)(NSString *reason));
    // A failed display copy stops presentation only. The owner can finish
    // the session normally and read the first error after draining.
    void on_presentation_error(void (^handler)(NSString *reason));
    NSString *presentation_error() const;
    // Optional, called on a system thread and possibly after drain().
    // GPU times refer to the game picture, not the display copy.
    void on_presented(void (^handler)(Presentation));
    void cancel_presentation();
    void drain();
    // waits for completion and returns tightly packed RGBA, top row first. a
    // sharp picture has more pixels than its frame. shown() says how many
    std::vector<uint8_t> readback();
    Target shown() const;
    // What a depth pass leaves in its image, from 0 to 1, top row first.
    std::vector<float> depths(const frame::Frame &pass);
    // Same final scaling, borders and gamma as the window, without a layer.
    std::vector<uint8_t> display_pixels(uint32_t width, uint32_t height);
    // The rest is for tests and for measurements.
    size_t transient_allocations() const;
    PictureCache picture_cache() const;
    // How many images pictures were drawn into so far, each counted once.
    size_t image_allocations() const;
    // How long the GPU took for the last submission, in seconds.
    double drawing_time();
    // A test can answer with another time than the GPU took for a picture. The
    // number of pixels follows the answer, if quality().steady lets it.
    void on_timed(double (^handler)(double seconds));

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ngb
#endif
