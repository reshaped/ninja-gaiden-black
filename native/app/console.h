#pragma once
#include <d3d8.h>
#include <xbox.h>
#include "d3d8/device.h"
#include <cstddef>
#include <unordered_map>

// What the console is set to. Widescreen is off unless the app or a test turns
// it on.
extern unsigned long console_language;
extern bool console_widescreen;

// How the game asks for the memory of its device objects, of its visibility
// reports and of the image behind the notice of a bad disc.
inline constexpr unsigned device_memory =
    D3D_ALLOC(0, 0, 4, XALLOC_MEMPROTECT_READWRITE);
inline constexpr unsigned report_memory =
    D3D_ALLOC(1, 0, 1, XALLOC_MEMPROTECT_READWRITE);
inline constexpr unsigned notice_memory =
    D3D_ALLOC(1, 0, 12, XALLOC_MEMPROTECT_WRITECOMBINE);

// The memory of that kind that is in use now, with its size.
const std::unordered_map<void *, size_t> &device_allocations();
