#import <Foundation/Foundation.h>
#import <VideoToolbox/VideoToolbox.h>

#include <algorithm>
#include <cstdlib>
#include <map>
#include <stdexcept>
#include <string>
#include "mac/audio_video.h"
#include "sound/sofdec.h"

namespace ngb::mac
{
namespace
{

void check(OSStatus result, const char *operation)
{
    if (result) {
        throw std::runtime_error(std::string(operation) + " failed (" +
                                 std::to_string(result) + ")");
    }
}

template <class T> struct Owned {
    T value = nullptr;
    Owned() = default;
    Owned(const Owned &) = delete;
    Owned &operator=(const Owned &) = delete;
    ~Owned()
    {
        if (value) {
            CFRelease(value);
        }
    }
};

struct Sample {
    size_t start;
    size_t end;
    size_t display;
};

// sdk/sofdec/cft/cft.h uses video-level BT.601. The MPEG decoder's default
// conversion to BGRA can select BT.709 for these same standard-def films.
// Ask for NV12 and apply the original coefficients in thousandths instead.
constexpr auto pixel_format = kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;

void convert(Picture &out, const uint8_t *y, size_t pitch, const uint8_t *cbcr,
             size_t chroma_pitch)
{
    auto channel = [](int value) {
        return uint8_t(std::clamp((value + 500) / 1000, 0, 255));
    };
    auto *pixel = out.rgba.data();
    for (unsigned row = 0; row < out.height; ++row) {
        auto *chroma = cbcr + (row / 2) * chroma_pitch;
        for (unsigned x = 0; x < out.width; ++x) {
            int gray = 1164 * (int(y[x]) - 16);
            int cb = int(chroma[x & ~1U]) - 128;
            int cr = int(chroma[x | 1U]) - 128;
            pixel[0] = channel(gray + 1596 * cr);
            pixel[1] = channel(gray - 392 * cb - 813 * cr);
            pixel[2] = channel(gray + 2017 * cb);
            pixel[3] = 255;
            pixel += 4;
        }
        y += pitch;
    }
}

} // namespace

struct Movie::Decoder {
    movie::Video storage;
    movie::Sofdec sofdec;
    std::vector<Sample> samples;
    size_t submitted = 0;
    size_t shown = 0;
    std::map<size_t, Picture> ready;
    Owned<CMVideoFormatDescriptionRef> format;
    Owned<VTDecompressionSessionRef> session;
    CMTime duration{};
    uint32_t width = 0, height = 0;

    explicit Decoder(movie::Streams program) : storage(std::move(program.video))
    {
        index(program.headers, program.packets);
        check(CMVideoFormatDescriptionCreate(
                  nullptr, kCMVideoCodecType_MPEG1Video, width, height, nullptr,
                  &format.value),
              "MPEG format");
        NSDictionary *attrs = @{
            (__bridge NSString *)
            kCVPixelBufferPixelFormatTypeKey : @(pixel_format)
        };
        check(VTDecompressionSessionCreate(nullptr, format.value, nullptr,
                                           (__bridge CFDictionaryRef)attrs,
                                           nullptr, &session.value),
              "MPEG decoder");
    }

    ~Decoder()
    {
        VTDecompressionSessionInvalidate(session.value);
    }

    // keep the sequence and group headers with their first picture. each
    // temporal reference is relative to the beginning of its group
    void index(std::span<const movie::VideoHeader> headers,
               std::span<const movie::Packet> packets)
    {
        size_t boundary = 0, group = 0, packet_end = 0;
        std::optional<int64_t> first_stamp;
        bool pending_header = true;
        for (auto [i, code, bits] : headers) {
            if (!pending_header) {
                boundary = i;
                samples.back().end = i;
            }
            if (code == 0xb3) {
                uint32_t w = bits >> 20;
                uint32_t h = (bits >> 8) & 4095;
                int rate = bits & 15;
                constexpr int rates[] = {0,  24000, 24,    25, 30000,
                                         30, 50,    60000, 60};
                if (!rate || rate > 8 || !w || !h || w > 720 || h > 480 ||
                    (width && (w != width || h != height ||
                               duration.timescale != rates[rate]))) {
                    throw std::runtime_error("unsupported MPEG sequence");
                }
                width = w;
                height = h;
                duration =
                    CMTimeMake(rates[rate] >= 1000 ? 1001 : 1, rates[rate]);
            }
            pending_header = code != 0;
            if (code == 0xb8) {
                group = samples.size();
            } else if (!code) {
                if (!width) {
                    throw std::runtime_error("MPEG picture before sequence");
                }
                size_t temporal = bits >> 22;
                auto display = group + temporal;
                // sdk/sofdec/sfd/video.c takes a packet's stamp at its
                // first picture header and converts to the nearest field.
                // Retail stamps include mux rounding. Require them to name
                // the same field as the reordered fixed-rate sequence.
                while (packet_end <= i && !packets.empty()) {
                    auto &packet = packets.front();
                    packets = packets.subspan(1);
                    if (packet.id != 0xe0) {
                        continue;
                    }
                    packet_end += packet.bytes;
                    if (packet.pts) {
                        if (!first_stamp) {
                            first_stamp = packet.pts;
                        }
                        auto stamp = *packet.pts - *first_stamp;
                        if (std::abs(stamp - int64_t(ticks(display))) >
                            int64_t(ticks(1) / 4)) {
                            throw std::runtime_error(
                                "MPEG timestamp mismatch at picture " +
                                std::to_string(display));
                        }
                    }
                }
                samples.push_back({boundary, storage.size(), display});
            }
        }
        if (!width || samples.empty()) {
            throw std::runtime_error("missing MPEG video");
        }
    }

    uint64_t ticks(size_t frame) const
    {
        auto time = frame * 90000 * duration.value;
        return (time + duration.timescale - 1) / duration.timescale;
    }

    void receive(size_t frame, CVPixelBufferRef buffer)
    {
        if (!buffer || CVPixelBufferGetWidth(buffer) != width ||
            CVPixelBufferGetHeight(buffer) != height ||
            CVPixelBufferGetPixelFormatType(buffer) != pixel_format ||
            CVPixelBufferGetPlaneCount(buffer) != 2 ||
            CVPixelBufferGetHeightOfPlane(buffer, 0) < height ||
            CVPixelBufferGetHeightOfPlane(buffer, 1) < (height + 1) / 2 ||
            CVPixelBufferGetBytesPerRowOfPlane(buffer, 0) < width ||
            CVPixelBufferGetBytesPerRowOfPlane(buffer, 1) <
                (width + 1) / 2 * 2) {
            throw std::runtime_error("invalid MPEG decoder output");
        }
        auto &out = ready[frame];
        out.width = width;
        out.height = height;
        out.start = ticks(frame);
        out.end = ticks(frame + 1);
        out.number = unsigned(frame);
        out.rgba.resize(width * height * 4);
        constexpr auto read = kCVPixelBufferLock_ReadOnly;
        check(CVPixelBufferLockBaseAddress(buffer, read), "lock video frame");
        auto plane = [&](size_t i) {
            return static_cast<const uint8_t *>(
                CVPixelBufferGetBaseAddressOfPlane(buffer, i));
        };
        auto *y = plane(0);
        auto *chroma = plane(1);
        if (!y || !chroma) {
            CVPixelBufferUnlockBaseAddress(buffer, read);
            throw std::runtime_error("missing MPEG decoder plane");
        }
        convert(out, y, CVPixelBufferGetBytesPerRowOfPlane(buffer, 0), chroma,
                CVPixelBufferGetBytesPerRowOfPlane(buffer, 1));
        check(CVPixelBufferUnlockBaseAddress(buffer, read),
              "unlock video frame");
    }

    void submit()
    {
        auto &picture = samples[submitted];
        auto encoded = storage.sample(picture.start, picture.end);
        auto video = sofdec.picture(encoded);
        size_t size = video.size();
        Owned<CMBlockBufferRef> block;
        // The parser reuses its scratch storage on the next picture. Keep
        // the compressed data valid for the lifetime of the CoreMedia sample.
        check(CMBlockBufferCreateWithMemoryBlock(
                  nullptr, nullptr, size, kCFAllocatorDefault, nullptr, 0, size,
                  kCMBlockBufferAssureMemoryNowFlag, &block.value),
              "MPEG block");
        check(CMBlockBufferReplaceDataBytes(video.data(), block.value, 0, size),
              "copy MPEG picture");
        CMSampleTimingInfo when{
            duration, CMTimeMultiply(duration, int32_t(picture.display)),
            CMTimeMultiply(duration, int32_t(submitted))};
        Owned<CMSampleBufferRef> sample;
        check(CMSampleBufferCreateReady(nullptr, block.value, format.value, 1,
                                        1, &when, 1, &size, &sample.value),
              "MPEG sample");
        __block OSStatus result = 0;
        __block CVImageBufferRef decoded = nullptr;
        auto status = VTDecompressionSessionDecodeFrameWithOutputHandler(
            session.value, sample.value, 0, nullptr,
            ^(OSStatus error, VTDecodeInfoFlags, CVImageBufferRef image, CMTime,
              CMTime) {
              result = error;
              decoded = image ? CVPixelBufferRetain(image) : nullptr;
            });
        Owned<CVPixelBufferRef> pixels;
        pixels.value = decoded;
        check(status, "decode MPEG picture");
        check(result, "receive MPEG picture");
        receive(picture.display, pixels.value);
        ++submitted;
    }

    bool next(Picture &picture)
    {
        if (shown == samples.size()) {
            return false;
        }
        while (!ready.contains(shown)) {
            if (submitted == samples.size() || ready.size() >= 16) {
                throw std::runtime_error("missing MPEG picture");
            }
            submit();
        }
        picture = std::move(ready.at(shown));
        ready.erase(shown++);
        return true;
    }
};

Movie::Movie(movie::Streams program)
    : decoder(std::make_unique<Decoder>(std::move(program)))
{
}

Movie::~Movie() = default;

uint64_t Movie::duration_ticks() const
{
    return decoder->ticks(decoder->samples.size());
}

bool Movie::next(Picture &picture)
{
    return decoder->next(picture);
}

} // namespace ngb::mac
