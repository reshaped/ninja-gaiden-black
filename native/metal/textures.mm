#include "metal/textures.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <stdexcept>
#include <vector>

namespace ngb
{
using namespace frame;

bool shows_picture(const State &s, size_t stage)
{
    const auto &image = stage ? s.layers[stage - 1] : s.texture;
    const bool snapshot = stage ? s.layer_snapshots[stage - 1] : s.snapshot;
    // A narrow image is a ramp or a table.
    constexpr uint32_t narrow = 16;
    // A map of slopes comes with an image of what the surface mirrors.
    const size_t pictures = s.bump ? 1 : std::max(s.stage_count, 1U);
    // It covers the world as the screen's own panels do. The shader weighs the
    // colors of its texels by their alpha, and in a larger image they are mixed
    // already.
    const bool panel = s.blend == Blend::alpha && !s.depth_test;
    return image && !snapshot && stage < pictures && !s.screen && !panel &&
           !s.bend && !s.receiver && !s.screen_filter && !s.projector &&
           std::min(image->width, image->height) >= narrow &&
           s.stage_filter[stage].value_or(s.filter) == Filter::linear;
}

namespace
{
id<MTLTexture> make(id<MTLDevice> device, MTLTextureDescriptor *descriptor,
                    NSString *label)
{
    auto result = [device newTextureWithDescriptor:descriptor];
    if (!result) {
        throw std::runtime_error("cannot allocate Metal texture");
    }
    result.label = label;
    return result;
}

// Noise of one, two and four pixels in a square that repeats.
std::vector<std::vector<uint8_t>> grain_levels(uint32_t size)
{
    std::minstd_rand random(1);
    std::vector<float> sum(size * size);
    for (const uint32_t cell : {4U, 2U, 1U}) {
        const uint32_t count = size / cell;
        std::vector<float> points(count * count);
        for (float &point : points) {
            point = float(random() % 2048) / 1024 - 1;
        }
        const auto point = [&](uint32_t x, uint32_t y) {
            return points[y % count * count + x % count];
        };
        const float weight = cell == 4 ? 1.F : cell == 2 ? 0.7F : 0.5F;
        for (uint32_t y = 0; y < size; ++y) {
            for (uint32_t x = 0; x < size; ++x) {
                const uint32_t i = x / cell, j = y / cell;
                const float u = float(x % cell) / float(cell);
                const float v = float(y % cell) / float(cell);
                sum[y * size + x] +=
                    weight *
                    std::lerp(
                        std::lerp(point(i, j), point(i + 1, j), u),
                        std::lerp(point(i, j + 1), point(i + 1, j + 1), u), v);
            }
        }
    }
    std::vector<std::vector<uint8_t>> levels;
    for (;; size /= 2) {
        auto &level = levels.emplace_back(size * size);
        for (size_t i = 0; i < level.size(); ++i) {
            // The three weights add up to 2.2.
            level[i] = uint8_t(std::lround(127.5F + sum[i] * (127.5F / 2.2F)));
        }
        if (size == 1) {
            return levels;
        }
        std::vector<float> half(size * size / 4);
        for (uint32_t y = 0; y < size; ++y) {
            for (uint32_t x = 0; x < size; ++x) {
                half[y / 2 * (size / 2) + x / 2] += sum[y * size + x] / 4;
            }
        }
        sum = std::move(half);
    }
}
} // namespace

FineTextures::FineTextures(id<MTLDevice> device, id<MTLLibrary> library)
{
    auto function = [library newFunctionWithName:@"ngb_enlarge"];
    NSError *error = nil;
    enlarge_ = function ? [device newComputePipelineStateWithFunction:function
                                                                error:&error]
                        : nil;
    if (!enlarge_) {
        throw std::runtime_error("cannot build texture pipeline");
    }
    constexpr MTLSamplerAddressMode modes[] = {
        MTLSamplerAddressModeClampToEdge, MTLSamplerAddressModeRepeat,
        MTLSamplerAddressModeMirrorRepeat};
    for (int i = 0; i < 3; ++i) {
        auto s = [MTLSamplerDescriptor new];
        s.sAddressMode = s.tAddressMode = modes[i];
        sampler_[i] = [device newSamplerStateWithDescriptor:s];
        if (!sampler_[i]) {
            throw std::runtime_error("cannot create sampler");
        }
    }
    constexpr uint32_t size = 512;
    auto d = [MTLTextureDescriptor
        texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                     width:size
                                    height:size
                                 mipmapped:YES];
    d.storageMode = MTLStorageModeShared;
    grain_ = make(device, d, @"Grain");
    const auto levels = grain_levels(size);
    for (NSUInteger i = 0; i < levels.size(); ++i) {
        [grain_ replaceRegion:MTLRegionMake2D(0, 0, size >> i, size >> i)
                  mipmapLevel:i
                    withBytes:levels[i].data()
                  bytesPerRow:size >> i];
    }
}

id<MTLTexture> Enlargement::get()
{
    const auto status = commands.status;
    if (status == MTLCommandBufferStatusError) {
        NSString *reason = commands.error.localizedDescription;
        std::fprintf(stderr,
                     "A texture stays as the game has it. Metal could not "
                     "enlarge it: %s\n",
                     reason ? reason.UTF8String : "no reason given");
        image = nil;
    }
    if (status == MTLCommandBufferStatusError ||
        status == MTLCommandBufferStatusCompleted) {
        commands = nil;
    }
    return image;
}

Enlargement FineTextures::enlarge(id<MTLCommandQueue> queue,
                                  id<MTLTexture> original,
                                  Address address) const
{
    auto d = [MTLTextureDescriptor
        texture2DDescriptorWithPixelFormat:original.pixelFormat
                                     width:original.width * 2
                                    height:original.height * 2
                                 mipmapped:NO];
    // The game's own levels follow, for surfaces that are further away.
    const NSUInteger levels = original.mipmapLevelCount;
    d.mipmapLevelCount = levels + 1;
    d.storageMode = MTLStorageModePrivate;
    d.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    auto result = make(queue.device, d, @"Enlarged texture");
    auto commands = [queue commandBuffer];
    if (!commands) {
        throw std::runtime_error("cannot create texture command buffer");
    }
    commands.label = @"Enlarge texture";
    auto copy = [commands blitCommandEncoder];
    if (!copy) {
        throw std::runtime_error("cannot create texture encoder");
    }
    [copy copyFromTexture:original
              sourceSlice:0
              sourceLevel:0
                toTexture:result
         destinationSlice:0
         destinationLevel:1
               sliceCount:1
               levelCount:levels];
    [copy endEncoding];
    auto encoder = [commands computeCommandEncoder];
    if (!encoder) {
        throw std::runtime_error("cannot create texture encoder");
    }
    [encoder setComputePipelineState:enlarge_];
    [encoder setTexture:original atIndex:0];
    [encoder setTexture:result atIndex:1];
    [encoder setSamplerState:sampler_[int(address)] atIndex:0];
    [encoder dispatchThreads:MTLSizeMake(result.width, result.height, 1)
        threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
    [encoder endEncoding];
    // The queue runs this before the picture that is still being encoded.
    [commands commit];
    return {result, commands};
}

} // namespace ngb
