// Makes the game's textures ready for a screen with many more pixels than the
// one they were made for. Everything here is made anew in each run.
#ifndef NGB_METAL_TEXTURES_H
#define NGB_METAL_TEXTURES_H

#include "frame/frame.h"

#import <Metal/Metal.h>

namespace ngb
{

// Whether this stage of a draw takes its color from a picture in the world.
// Maps of slopes, tables and all that is drawn on the screen itself are not to
// change.
bool shows_picture(const frame::State &state, size_t stage);

// An image with a level of twice its size before its own, and the commands that
// make it.
struct Enlargement {
    id<MTLTexture> image = nil;
    id<MTLCommandBuffer> commands = nil;

    // The image, or nil from when Metal is known to have failed at it. This
    // never waits, so the first pictures can come before the answer.
    id<MTLTexture> get();
};

class FineTextures
{
  public:
    FineTextures(id<MTLDevice> device, id<MTLLibrary> library);

    // Fine lines without any color of their own, for the shader to add where
    // a texel covers many pixels. Their smaller levels fade to nothing.
    id<MTLTexture> grain() const
    {
        return grain_;
    }

    Enlargement enlarge(id<MTLCommandQueue> queue, id<MTLTexture> original,
                        frame::Address address) const;

  private:
    id<MTLComputePipelineState> enlarge_;
    id<MTLSamplerState> sampler_[3]; // by address
    id<MTLTexture> grain_;
};

} // namespace ngb
#endif
