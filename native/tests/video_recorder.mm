#include "video_recorder.h"
#include "metal/renderer.h"

#import <AVFoundation/AVFoundation.h>

#include <chrono>
#include <stdexcept>
#include <string>
#include <thread>

namespace
{
// The game's own picture is 4:3.
constexpr int width = 960, height = 720, fps = 60;

[[noreturn]] void fail(const char *operation, NSError *error)
{
    std::string message(operation);
    if (error) {
        message += " ";
        message += error.description.UTF8String;
    }
    throw std::runtime_error(message);
}

// The display readback is tightly packed RGBA. The encoder pool uses BGRA
// and can pad each row to its own alignment.
void copy_pixels(CVPixelBufferRef buffer, const uint8_t *src)
{
    auto *dst = static_cast<uint8_t *>(CVPixelBufferGetBaseAddress(buffer));
    const auto stride = CVPixelBufferGetBytesPerRow(buffer);
    for (int row = 0; row < height; ++row) {
        for (int i = 0; i < width * 4; i += 4) {
            dst[i] = src[i + 2];
            dst[i + 1] = src[i + 1];
            dst[i + 2] = src[i];
            dst[i + 3] = 255;
        }
        dst += stride;
        src += width * 4;
    }
}
} // namespace

struct VideoRecorder::Writer {
    ngb::Renderer renderer;
    AVAssetWriter *file;
    AVAssetWriterInput *video;
    AVAssetWriterInputPixelBufferAdaptor *pixels;
    int64_t time = 0; // in sixtieths of a second

    Writer(const std::filesystem::path &path, const char *shaders)
        : renderer([NSString stringWithUTF8String:shaders])
    {
        if (std::filesystem::exists(path)) {
            throw std::runtime_error("Recording already exists at " +
                                     path.string());
        }
        auto *url = [NSURL fileURLWithFileSystemRepresentation:path.c_str()
                                                   isDirectory:NO
                                                 relativeToURL:nil];
        NSError *error = nil;
        file = [[AVAssetWriter alloc] initWithURL:url
                                         fileType:AVFileTypeMPEG4
                                            error:&error];
        if (!file) {
            fail("Cannot create recording", error);
        }
        NSDictionary *settings = @{
            AVVideoCodecKey : AVVideoCodecTypeH264,
            AVVideoWidthKey : @(width),
            AVVideoHeightKey : @(height),
            AVVideoCompressionPropertiesKey : @{
                AVVideoExpectedSourceFrameRateKey : @(fps),
                AVVideoAverageBitRateKey : @16000000,
                AVVideoAllowFrameReorderingKey : @NO
            }
        };
        video =
            [AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeVideo
                                               outputSettings:settings];
        NSDictionary *attributes = @{
            (id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA),
            (id)kCVPixelBufferWidthKey : @(width),
            (id)kCVPixelBufferHeightKey : @(height),
            (id)kCVPixelBufferIOSurfacePropertiesKey : @{}
        };
        pixels = [AVAssetWriterInputPixelBufferAdaptor
            assetWriterInputPixelBufferAdaptorWithAssetWriterInput:video
                                       sourcePixelBufferAttributes:attributes];
        if (![file canAddInput:video]) {
            fail("H.264 encoding unavailable", file.error);
        }
        [file addInput:video];
        if (![file startWriting]) {
            fail("Cannot start recording", file.error);
        }
        [file startSessionAtSourceTime:kCMTimeZero];
    }

    ~Writer()
    {
        if (file.status == AVAssetWriterStatusWriting) {
            [file cancelWriting];
        }
    }
};

VideoRecorder::VideoRecorder(const std::filesystem::path &path,
                             const char *shaders)
    : writer(std::make_unique<Writer>(path, shaders))
{
}

VideoRecorder::~VideoRecorder() = default;

void VideoRecorder::append(const ngb::frame::Frame &frame, int sixtieths)
{
    @autoreleasepool {
        auto &w = *writer;
        if (w.file.status != AVAssetWriterStatusWriting) {
            fail("Recording is closed", w.file.error);
        }
        w.renderer.submit(frame);
        auto rgba = w.renderer.display_pixels(width, height);
        if (rgba.size() != width * height * 4) {
            fail("Unexpected display readback size", nil);
        }
        using namespace std::chrono;
        const auto limit = steady_clock::now() + seconds(10);
        while (!w.video.readyForMoreMediaData) {
            if (w.file.status != AVAssetWriterStatusWriting ||
                steady_clock::now() >= limit) {
                fail("Encoder stalled", w.file.error);
            }
            std::this_thread::sleep_for(milliseconds(1));
        }
        CVPixelBufferRef buffer = nullptr;
        auto pool = w.pixels.pixelBufferPool;
        if (!pool ||
            CVPixelBufferPoolCreatePixelBuffer(nullptr, pool, &buffer)) {
            fail("Cannot allocate video frame", w.file.error);
        }
        if (CVPixelBufferLockBaseAddress(buffer, 0)) {
            CVPixelBufferRelease(buffer);
            fail("Cannot lock video frame", w.file.error);
        }
        copy_pixels(buffer, rgba.data());
        CVPixelBufferUnlockBaseAddress(buffer, 0);
        bool ok = [w.pixels appendPixelBuffer:buffer
                         withPresentationTime:CMTimeMake(w.time, fps)];
        CVPixelBufferRelease(buffer);
        if (!ok) {
            fail("Cannot append video frame", w.file.error);
        }
        w.time += sixtieths;
    }
}

void VideoRecorder::finish()
{
    auto &w = *writer;
    if (!w.time || w.file.status != AVAssetWriterStatusWriting) {
        fail("Recording is empty or closed", w.file.error);
    }
    [w.file endSessionAtSourceTime:CMTimeMake(w.time, fps)];
    [w.video markAsFinished];
    auto done = dispatch_semaphore_create(0);
    [w.file finishWritingWithCompletionHandler:^{
      dispatch_semaphore_signal(done);
    }];
    if (dispatch_semaphore_wait(
            done, dispatch_time(DISPATCH_TIME_NOW, 30 * NSEC_PER_SEC)) ||
        w.file.status != AVAssetWriterStatusCompleted) {
        fail("Cannot finalize recording", w.file.error);
    }
}
