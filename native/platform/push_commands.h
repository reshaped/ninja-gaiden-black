#pragma once
#include <optional>
#include <variant>
#include <vector>

namespace ngb
{
// A command word has 32 bits. Give every function queued for the chip to call
// its own word, which leads back to the typed function.
unsigned callback_word(void (*callback)(unsigned));

// Take the chip through the commands from at up to end. Only pixel reports
// and callbacks return anything to the game. The frame adapters capture draws
// and states at submission. The caller decides when the chip gets this far
// and supplies the number of pixels that passed the test for each report. Each
// call starts afresh, so at must lie outside a visibility test and outside the
// arguments of a callback.
void run_commands(const volatile unsigned *at, const volatile unsigned *end,
                  unsigned (*visible_pixels)(unsigned report));

// Whether the commands from at up to end leave the chip counting the pixels it
// draws, as it does between the two ends of a visibility test. The chip counts
// none when they begin.
bool counts_pixels(const volatile unsigned *at, const volatile unsigned *end);

// The first color, as A8R8G8B8, that the commands from at up to end clear a
// target to. A frame begins with the clear of its picture.
std::optional<unsigned> color_clear(const volatile unsigned *at,
                                    const volatile unsigned *end);

// The buffers that the chip draws into, in the words that the SDK sends for
// them.
struct DrawTarget {
    unsigned pitches; // of the depth buffer in the high half
    unsigned color, depth; // where each lies
    bool operator==(const DrawTarget &) const = default;
};
// The SDK sends depth, color and flags together for each rectangle. Keep
// the target they belonged to, even across a switch before the next draw.
struct SurfaceClear {
    unsigned value; // 24 bits of depth above 8 of stencil
    unsigned argb;
    unsigned flags; // D3DCLEAR_
    unsigned columns, rows; // the first of each, and the last in the high half
    DrawTarget target;
};
struct Visibility {
    std::optional<unsigned> report; // empty at the start of a test
};
using PictureCommand = std::variant<DrawTarget, SurfaceClear, Visibility>;
// Decode in order without executing callbacks or writing visibility reports.
std::vector<PictureCommand> capture_commands(const volatile unsigned *at,
                                             const volatile unsigned *end,
                                             DrawTarget target);

// The texture stages, as one bit each, whose vertex coordinates the commands
// from at up to end set to zero. The SDK does that for a stage that makes its
// own coordinates.
unsigned cleared_coordinates(const volatile unsigned *at,
                             const volatile unsigned *end);
} // namespace ngb
