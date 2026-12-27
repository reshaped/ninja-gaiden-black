#pragma once

struct Unit;
struct PlacedMesh;

namespace ngb
{
// Read the resident pieces and retained triangle hits before the next
// probe overwrites the source buffers. None of these pointers escape.
using StageProbeObserver = void (*)(const Unit *, const float *sphere,
                                    const PlacedMesh *, int pieces,
                                    const unsigned char *indexes,
                                    const unsigned char *parts, int hits);
inline thread_local StageProbeObserver observe_stage_probe;
} // namespace ngb
