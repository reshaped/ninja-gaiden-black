#pragma once
struct D3DResource;
namespace ngb
{
// The original stream, including any byte offset, must cover the whole draw.
unsigned char *vertex_data(D3DResource *buffer, unsigned bytes);
unsigned char *model_vertices(D3DResource *buffer, unsigned bytes);
} // namespace ngb
