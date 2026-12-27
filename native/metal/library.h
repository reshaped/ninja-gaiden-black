#ifndef NGB_METAL_LIBRARY_H
#define NGB_METAL_LIBRARY_H

#import <Metal/Metal.h>

namespace ngb
{

enum class ShaderMode { source, metallib };
ShaderMode bundled_shaders();

// Each build selects one format. Never recover a bad or absent metallib by
// silently compiling a different copy of the shaders.
class ShaderLibrary
{
  public:
    ShaderLibrary(id<MTLDevice> device, NSString *directory, ShaderMode mode);
    id<MTLLibrary> raster() const;
    id<MTLLibrary> textures() const;

  private:
    id<MTLLibrary> compile(NSString *file) const;
    id<MTLDevice> device_;
    NSString *directory_;
    id<MTLLibrary> compiled_ = nil;
};

} // namespace ngb
#endif
