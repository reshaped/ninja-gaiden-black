#include "render/state_cache.h"

int vertex_shader_set_cached(VertexShaderHandle handle)
{
    vertex_shader_set_cached_inline(handle);
    return 0;
}
