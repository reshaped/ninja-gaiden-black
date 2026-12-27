// a pixel shader pairs a D3DPIXELSHADERDEF with a reference count
#ifndef D3D8_PIXEL_SHADER_H
#define D3D8_PIXEL_SHADER_H
#include <d3d8types.h>
#include <string.h>
#include <xbox.h>

#include "d3d8/resource.h"

struct PixelShader {
    int references;
    int owned; // nonzero to free the shader on final release
    // points at copy in every shader the game makes
    D3DPIXELSHADERDEF *definition;
    D3DPIXELSHADERDEF copy;
};

// make a pixel shader from a copy of definition, a D3DPIXELSHADERDEF, with one
// reference. it returns 0 even when there is no memory, and then leaves
// *shader_out unchanged
inline long pixel_shader_create(const void *definition,
                                PixelShader **shader_out)
{
    PixelShader *shader = (PixelShader *)XMemAllocDefault(
        sizeof(PixelShader), D3D_ALLOC(0, 0, 4, XALLOC_MEMPROTECT_READWRITE));
    if (shader) {
        shader->references = 1;
        shader->owned = 1;
        shader->definition = &shader->copy;
        memcpy(shader->definition, definition, sizeof(D3DPIXELSHADERDEF));
        *shader_out = shader;
    }
    return 0;
}

#endif
