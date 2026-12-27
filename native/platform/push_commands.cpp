#include "push_commands.h"
#include <d3d8.h>
#include <d3d8types.h>
#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/vertex_shader.h"

#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>

namespace
{
constexpr unsigned get_report = NV097_SET_ZPASS_PIXEL_COUNT_ENABLE + 4;
constexpr unsigned set_color_clear = NV097_SET_ZSTENCIL_CLEAR_VALUE + 4;
constexpr unsigned clear_surface = NV097_SET_ZSTENCIL_CLEAR_VALUE + 8;
// sdk/d3d8/clear.cpp and sdk/d3d8/render_target.cpp keep these to themselves.
constexpr unsigned set_clear_columns = 0x1d98, set_clear_rows = 0x1d9c;
constexpr unsigned set_surface_pitches = 0x20c, set_depth_offset = 0x214;
constexpr unsigned pixel_report = 1; // the high byte of get_report's value
constexpr unsigned report_index = 0xffffff; // the rest of it

// The source queues glare_report_mark_passed and frame_gpu_time_keep.
std::array<D3DCALLBACK, 2> callbacks;

[[noreturn]] void unsupported(const char *what, unsigned word)
{
    throw std::runtime_error(std::string("unsupported ") + what + " " +
                             std::to_string(word));
}

void report_write(unsigned value, unsigned (*visible_pixels)(unsigned))
{
    const unsigned index = value & report_index;
    auto *page = index < VISIBILITY_PAGE * VISIBILITY_PAGES
                     ? D3D__pDevice->reports[index / VISIBILITY_PAGE]
                     : nullptr;
    if (value >> 24 != pixel_report || !page) {
        unsupported("visibility report", value);
    }
    // The chip also stores its clock over time. The game reads time only
    // while status is unwritten, and there is no clock here to report.
    auto &report = page[index % VISIBILITY_PAGE];
    report.value = visible_pixels(index);
    report.status = 0;
}

void software_method(unsigned data, const std::array<unsigned, 2> &arguments)
{
    switch (data & ((1U << SOFTWARE_ARGUMENT_SHIFT) - 1)) {
    case SOFTWARE_METHOD_CALLBACK:
        if (arguments[0] - 1 >= callbacks.size() ||
            !callbacks[arguments[0] - 1]) {
            unsupported("device callback", arguments[0]);
        }
        callbacks[arguments[0] - 1](arguments[1]);
        break;
    case 0:
    case SOFTWARE_METHOD_DXT1_NOISE:
    case SOFTWARE_METHOD_REGISTER_WRITE:
        break;
    default:
        unsupported("software method", data);
    }
}

// Give take every method the commands set and its value, in order.
template <class Take>
void each_method(const volatile unsigned *at, const volatile unsigned *end,
                 Take take)
{
    while (at < end) {
        const unsigned command = *at++;
        const unsigned count = PUSH_COUNT(command);
        // Jumps, calls and repeated methods have no writer in this build.
        if (command >> 29 || command & 3 || count > size_t(end - at)) {
            unsupported("push buffer command", command);
        }
        for (unsigned i = 0; i < count; ++i) {
            take(PUSH_METHOD(command) + i * 4, *at++);
        }
    }
}
} // namespace

unsigned ngb::callback_word(void (*callback)(unsigned))
{
    for (unsigned i = 0; i < callbacks.size(); ++i) {
        if (!callbacks[i]) {
            callbacks[i] = callback;
        }
        if (callbacks[i] == callback) {
            return i + 1;
        }
    }
    unsupported("extra device callback", unsigned(callbacks.size()));
}

void ngb::run_commands(const volatile unsigned *at,
                       const volatile unsigned *end,
                       unsigned (*visible_pixels)(unsigned))
{
    std::array<unsigned, 2> arguments{};
    bool begun = false, counting = false;
    each_method(at, end, [&](unsigned method, unsigned value) {
        switch (method) {
        case NV097_SET_ZSTENCIL_CLEAR_VALUE:
            arguments[0] = value;
            break;
        case set_color_clear:
            arguments[1] = value;
            break;
        case NV097_NO_OPERATION:
            software_method(value, arguments);
            break;
        case NV097_CLEAR_REPORT_VALUE:
            begun = true;
            break;
        case NV097_SET_ZPASS_PIXEL_COUNT_ENABLE:
            counting = value != 0;
            break;
        case get_report:
            if (!begun || counting) {
                unsupported("report outside a test", value);
            }
            begun = false;
            report_write(value, visible_pixels);
            break;
        }
    });
}

bool ngb::counts_pixels(const volatile unsigned *at,
                        const volatile unsigned *end)
{
    bool counting = false;
    each_method(at, end, [&](unsigned method, unsigned value) {
        if (method == NV097_SET_ZPASS_PIXEL_COUNT_ENABLE) {
            counting = value != 0;
        }
    });
    return counting;
}

std::optional<unsigned> ngb::color_clear(const volatile unsigned *at,
                                         const volatile unsigned *end)
{
    // Software methods pass their arguments through the same register, so only
    // the clear itself tells a color from those.
    unsigned value = 0;
    std::optional<unsigned> color;
    each_method(at, end, [&](unsigned method, unsigned data) {
        if (method == set_color_clear) {
            value = data;
        } else if (method == clear_surface && data & D3DCLEAR_TARGET) {
            if ((data & D3DCLEAR_TARGET) != D3DCLEAR_TARGET) {
                unsupported("clear of single channels", data);
            }
            color = color.value_or(value);
        }
    });
    return color;
}

std::vector<ngb::PictureCommand>
ngb::capture_commands(const volatile unsigned *at, const volatile unsigned *end,
                      DrawTarget target)
{
    SurfaceClear next{};
    next.target = target;
    std::vector<PictureCommand> found;
    each_method(at, end, [&](unsigned method, unsigned value) {
        switch (method) {
        case set_surface_pitches:
            next.target.pitches = value;
            break;
        case NV097_SET_SURFACE_COLOR_OFFSET:
            next.target.color = value;
            break;
        case set_depth_offset: // the SDK sends it after those two
            next.target.depth = value;
            found.emplace_back(next.target);
            break;
        case set_clear_columns:
            next.columns = value;
            break;
        case set_clear_rows:
            next.rows = value;
            break;
        case NV097_SET_ZSTENCIL_CLEAR_VALUE:
            next.value = value;
            break;
        case set_color_clear:
            next.argb = value;
            break;
        case clear_surface:
            next.flags = value;
            found.emplace_back(next);
            break;
        case NV097_CLEAR_REPORT_VALUE:
            found.emplace_back(Visibility{});
            break;
        case get_report:
            found.emplace_back(Visibility{value & report_index});
            break;
        }
    });
    return found;
}

unsigned ngb::cleared_coordinates(const volatile unsigned *at,
                                  const volatile unsigned *end)
{
    constexpr unsigned first =
        NV097_SET_VERTEX_DATA4UB + VERTEX_INPUT_TEXCOORD0 * 4;
    // Zeros and a last coordinate of one, as sdk/d3d8/state/texcoord_index.cpp
    // sends them.
    constexpr unsigned zeros = 0xff000000;
    unsigned stages = 0;
    each_method(at, end, [&](unsigned method, unsigned value) {
        if (method >= first && method < first + D3DTSS_MAXSTAGES * 4) {
            if (value != zeros) {
                unsupported("vertex coordinates", value);
            }
            stages |= 1 << (method - first) / 4;
        }
    });
    return stages;
}

// The device reads as far as put whenever the fixture runs it. The doorbell
// that recovered writers ring after a fence has nothing to add.
void push_kick_off(D3DDevice *)
{
}
