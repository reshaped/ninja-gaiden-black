#pragma once
#include <cstdint>

struct D3DResource;
struct D3DSurface;
struct D3DTexture;

namespace ngb
{
D3DTexture *allocate_texture(unsigned bytes);
D3DSurface *allocate_surface(unsigned bytes);
void check_movie_surfaces(uintptr_t first, uintptr_t second, unsigned bytes);
unsigned char *graphics_data(D3DResource *resource, unsigned offset,
                             unsigned bytes);
// The texels of a texture that the game made and has written itself, as the
// chip has them now, and their size. Null for any other resource, also for a
// texture that only the chip writes.
const unsigned char *written_texels(const D3DResource *texture,
                                    unsigned &bytes);
} // namespace ngb
