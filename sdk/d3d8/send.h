// deferred setters mark D3D__DirtyFlags. the next draw sends the changes to the
// GPU
#ifndef D3D8_SEND_H
#define D3D8_SEND_H

struct D3DDevice;

// send pending state and clear D3D__DirtyFlags except DIRTY_STREAMS and the two
// _HELD bits
void dirty_state_send();
// send pending state for a stream draw. update the vertex inputs starting at
// base if the inputs or base changed, unless DIRTY_INPUTS_HELD is set
void __stdcall stream_draw_prepare(D3DDevice *device, unsigned int base);
// send pending state for a draw from memory. if the input formats changed, send
// them and update vertex_words through copy_count to describe how to copy a
// vertex. the shader must have at least one input
void memory_draw_prepare(D3DDevice *device);

// dirty_state_send calls each function below if its dirty bits are set

void point_states_send(D3DDevice *device);
// configure combiners for the texture stages unless a pixel shader is active.
// return dirty with DIRTY_STAGES and DIRTY_TEXTURE_MODES added if the current
// or previous combiner setup uses bump mapping
unsigned int __stdcall combiners_send(D3DDevice *device, unsigned int dirty);
void texture_modes_send(D3DDevice *device);
// send addressing and filter settings for the stages marked in dirty
void __stdcall stage_states_send(D3DDevice *device, unsigned int dirty);
// send fog settings and reload the passthrough program for the current fog
// table mode. send the final combiner unless the pixel shader supplies one
void fog_send(D3DDevice *device);

// both transform functions skip pretransformed and programmable vertices and
// D3DSCM_192CONSTANTS mode

// a texture transform takes 2 or 3 input coordinates and produces 2 or 3 output
// coordinates, or 3 or 4 with D3DTTFF_PROJECTED
void __stdcall texture_transforms_send(D3DDevice *device);
// skip transforms if DIRTY_TRANSFORMS_HELD is set. a singular model-view matrix
// leaves the normal transform undefined
void __stdcall transforms_send(D3DDevice *device, unsigned int dirty);

// send lighting state and the lights marked in dirty
void __stdcall lighting_send(D3DDevice *device, unsigned int dirty);

#endif
