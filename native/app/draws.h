#pragma once
#include <d3d8.h>
#include <optional>

struct VertexShader;

// The answer to a visibility test, by report index. A test can supply another.
extern unsigned (*visible_pixels)(unsigned report);
// Give the game an empty buffer of commands, once the chip has read the last.
void begin_device_frame();
// Let the chip read up to end. begin_device_frame finishes whatever is left
// before the next frame reuses the buffer.
void finish_device_commands(const volatile unsigned *end);
// Whether the game has begun a visibility test and not ended it.
bool visibility_test_open();
// Whether this frame has queued any command so far.
bool commands_queued();
// The color this frame's commands so far first clear a target to, if any.
std::optional<unsigned> frame_clear();

// Whether so many vertices make whole primitives of this type.
bool complete_primitive(unsigned type, unsigned count);
// Whether vertices of this stride fit the inputs of the shader. read has a bit
// for each input whose bytes are needed, and unnamed is what may follow them.
bool inline_layout(const VertexShader &shader, unsigned stride, unsigned read,
                   unsigned unnamed = 0);
