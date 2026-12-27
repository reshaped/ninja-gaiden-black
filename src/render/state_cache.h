// skip redundant Direct3D state changes. calls that bypass these setters can
// leave the cache stale
#ifndef RENDER_STATE_CACHE_H
#define RENDER_STATE_CACHE_H
#include <d3d8.h>

struct Matrix;
struct PixelShader;

struct StateCache {
    VertexShaderHandle vertex_shader; // a handle
    PixelShader *pixel_shader;
    unsigned int render_states[D3DRS_MAX];
    D3DTexture *textures[D3DTSS_MAXSTAGES];
    unsigned int texture_stage_states[D3DTSS_MAXSTAGES][D3DTSS_MAX];
    D3DMATERIAL8 material;
    // the matrix each was last set from, or null after state_cache_read
    const Matrix *transforms[D3DTS_MAX];
};
extern StateCache state_cache;

// read render states, texture stage states and both shaders from Direct3D.
// clear the transform pointers and leave textures and material unchanged
void state_cache_read(StateCache *cache);

// copy a render state's value from the cache
inline void render_state_get(int state, unsigned int *value)
{
    *value = state_cache.render_states[state];
}

// setters update Direct3D and the cache only when the value changes. integer
// return values are always 0. _inline versions behave identically
int render_state_set_cached(int state, unsigned int value);
inline int render_state_set_cached_inline(int state, unsigned int value)
{
    if (value != state_cache.render_states[state]) {
        state_cache.render_states[state] = value;
        return D3DDevice::SetRenderState((D3DRENDERSTATETYPE)state, value);
    }
    return 0;
}

int texture_stage_state_set_cached(unsigned int stage, int state,
                                   unsigned int value);
// @hack link: plain inline leaves the setter out of line in some draws
__forceinline int texture_stage_state_set_cached_inline(unsigned int stage,
                                                        int state,
                                                        unsigned int value)
{
    if (value == state_cache.texture_stage_states[stage][state]) {
        return 0;
    }
    state_cache.texture_stage_states[stage][state] = value;
    return D3DDevice::SetTextureStageState(
        stage, (D3DTEXTURESTAGESTATETYPE)state, value);
}

// a null texture leaves the stage without one
inline void texture_set_cached(unsigned int stage, D3DTexture *texture)
{
    if (texture != state_cache.textures[stage]) {
        state_cache.textures[stage] = texture;
        D3DDevice_SetTexture(stage, texture);
    }
}

int vertex_shader_set_cached(VertexShaderHandle handle);
inline void vertex_shader_set_cached_inline(VertexShaderHandle handle)
{
    if (handle != state_cache.vertex_shader) {
        state_cache.vertex_shader = handle;
        D3DDevice_SetVertexShader(handle);
    }
}

// a null shader leaves the texture stages' combiners in force
inline void pixel_shader_set_cached(PixelShader *shader)
{
    if (shader != state_cache.pixel_shader) {
        state_cache.pixel_shader = shader;
        D3DDevice_SetPixelShader(shader);
    }
}

int material_set_cached(const D3DMATERIAL8 *material);

// the cache compares the matrices' addresses, so a matrix changed in place
// needs transform_set instead. index is a D3DTRANSFORMSTATETYPE
inline void transform_set_cached(unsigned int index, const Matrix *matrix)
{
    if (state_cache.transforms[index] != matrix) {
        state_cache.transforms[index] = matrix;
        D3DDevice::SetTransform(index, (const D3DMATRIX *)matrix);
    }
}

// send the matrix to Direct3D even if it matches the cache
inline void transform_set(unsigned int index, const Matrix *matrix)
{
    state_cache.transforms[index] = matrix;
    D3DDevice::SetTransform(index, (const D3DMATRIX *)matrix);
}

inline void view_set_cached(const Matrix *view)
{
    transform_set_cached(D3DTS_VIEW, view);
}

inline void projection_set_cached(const Matrix *projection)
{
    transform_set_cached(D3DTS_PROJECTION, projection);
}

// transform_set_cached of D3DTS_WORLD. matrix must last until the next set
void world_set_cached(const Matrix *matrix);

#endif
