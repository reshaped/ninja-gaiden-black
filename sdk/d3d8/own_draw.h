// filtered swaps and texture_draw use temporary render state. state.h declares
// the save and restore helpers
#ifndef D3D8_OWN_DRAW_H
#define D3D8_OWN_DRAW_H
#include <d3d8types.h>

struct D3DDevice;

// save one viewport and one set of targets and textures. hold references to the
// render target, depth buffer and textures until own_targets_restore
void own_targets_save(D3DDevice *device);
// set up a copy of the back buffer to the front, with no depth buffer
void own_targets_set(D3DDevice *device);
// set what own_targets_save kept, and drop its references
void own_targets_restore(D3DDevice *device);
// fill the target with the texture from stage zero. target_scale_x and
// target_scale_y count texture pixels per target pixel. for D3DTEXF_QUINCUNX
// and D3DTEXF_GAUSSIANCUBIC minification, a scale of 2 shifts sampling half a
// texture pixel forward on that axis
void own_triangle_draw(D3DDevice *device);
// draw over the whole target, then restore the previous targets and state.
// scale counts texture pixels per target pixel on both axes
void __stdcall texture_draw(D3DSurface *target, D3DTexture *texture,
                            float scale);

#endif
