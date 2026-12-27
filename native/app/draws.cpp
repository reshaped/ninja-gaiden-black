// The CPU side of the chip. It checks each draw that the game submits, hands it
// to the picture and runs the commands beside the draws.
#include "draws.h"
#include "model_draws.h"
#include "picture.h"
#include "push_commands.h"
#include "vertex_data.h"
#include "watch.h"
#include "camera/view.h"
#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"
#include "effect/record.h"
#include "movie/player.h"
#include "render/draw_queue.h"
#include "render/mirror.h"
#include "render/vertex.h"
#include "render/vertex_draw.h"
#include "screen/buffer.h"
#include "shadow/buffer.h"
#include "system/task.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

extern int draw_queue_group;
extern Mirror mirrors[MIRRORS];
extern D3DSurface *pyramid_kept_target, *pyramid_kept_depth;

// As many bytes as graphics_start asks for. The chip empties a full one while
// the game waits, but here nothing does before the frame is over, so a full
// buffer stops the run.
static unsigned commands[0x100000 / sizeof(unsigned)];
static const volatile unsigned *commands_read;

unsigned (*visible_pixels)(unsigned report) = picture_samples;

void finish_device_commands(const volatile unsigned *end)
{
    ngb::run_commands(commands_read, end, visible_pixels);
    commands_read = end;
}

bool visibility_test_open()
{
    return ngb::counts_pixels(commands, D3D__pDevice->put);
}

void begin_device_frame()
{
    auto *device = D3D__pDevice;
    // The picture has to know the tests that it is about to answer.
    picture_commands(commands);
    if (device->put) {
        finish_device_commands(device->put);
        if (session_watch.commands) {
            session_watch.commands(size_t(device->put - commands),
                                   std::size(commands));
        }
    }
    commands_read = commands;
    device->put = commands;
    device->limit = std::end(commands) - PUSH_MARGIN / sizeof(*commands);
}

bool commands_queued()
{
    return D3D__pDevice->put > commands;
}

std::optional<unsigned> frame_clear()
{
    return ngb::color_clear(commands, D3D__pDevice->put);
}

// DrawVerticesUP takes vertex counts, not primitive counts. The original
// SetVertexShader has already expanded the flexible format into inputs.
// Validate that description once per submission, independently of the
// object that produced the vertices.
bool complete_primitive(unsigned type, unsigned count)
{
    switch (type) {
    case D3DPT_POINTLIST:
        return count > 0;
    case D3DPT_LINELIST:
        return count >= 2 && !(count % 2);
    case D3DPT_LINELOOP:
    case D3DPT_LINESTRIP:
        return count >= 2;
    case D3DPT_TRIANGLELIST:
        return count >= 3 && !(count % 3);
    case D3DPT_TRIANGLESTRIP:
        // The chip draws nothing for fewer than three. effect_ufo_draw queues
        // two when the beam has only started to sweep.
        return count > 0;
    case D3DPT_TRIANGLEFAN:
    case D3DPT_POLYGON:
        return count >= 3;
    case D3DPT_QUADLIST:
        return count >= 4 && !(count % 4);
    case D3DPT_QUADSTRIP:
        return count >= 4 && !(count % 2);
    default:
        return false;
    }
}

// The inputs that the bound textures take their coordinates from, one bit each.
static unsigned texture_inputs(const D3DDevice &device)
{
    unsigned inputs = 0;
    for (unsigned stage = 0; stage < D3DTSS_MAXSTAGES; ++stage) {
        if (device.textures[stage]) {
            inputs |= 1U << vertex_input_maps[VERTEX_INPUT_TEXCOORD0 + stage];
        }
    }
    return inputs;
}

// A vertex may be shorter than its inputs. The SDK copies every input and then
// steps back by the difference, so the rest comes from the bytes that follow.
// The game's lines do this, and so does the picture it scrolls under water:
// both name more coordinates than they supply. Accept that only for coordinates
// no bound texture reads.
//
// The SDK also steps over bytes after the last input. A vertex may end in as
// many of them as its format is known to leave unnamed.
bool inline_layout(const VertexShader &shader, unsigned stride, unsigned read,
                   unsigned unnamed)
{
    const auto &inputs = shader.inputs;
    const auto pos = inputs[VERTEX_INPUT_POSITION].format;
    if (pos != VERTEX_FORMAT_FLOATS(3) && pos != VERTEX_FORMAT_FLOATS(4)) {
        return false;
    }
    unsigned end = 0;
    for (const auto &input : inputs) {
        const unsigned format = input.format;
        if (format == D3DVSDT_NONE) {
            continue;
        }
        const auto kind = VERTEX_FORMAT_KIND(format);
        const auto n = VERTEX_FORMAT_COUNT(format);
        if (kind >= std::size(vertex_type_sizes) ||
            n >= std::size(vertex_type_counts)) {
            return false;
        }
        const unsigned bytes = vertex_type_counts[n] * vertex_type_sizes[kind];
        if (!bytes || input.offset != end) {
            return false;
        }
        end += bytes;
        const auto which = &input - inputs;
        if (end > stride &&
            (which < VERTEX_INPUT_TEXCOORD0 || (read >> which & 1))) {
            return false;
        }
    }
    return end + unnamed >= stride;
}

static void draw_inline(unsigned type, unsigned count, const void *data,
                        unsigned stride)
{
    auto *device = D3D__pDevice;
    auto fvf = device->vertex_shader_handle;
    if (!data || !device->render_target || !complete_primitive(type, count) ||
        (fvf & 1) || device->vertex_shader != &fvf_vertex_shader ||
        !inline_layout(*device->vertex_shader, stride, texture_inputs(*device),
                       fvf == WARP_VERTEX_FORMAT ? sizeof(WarpVertex::pad_38)
                                                 : 0)) {
        std::fprintf(stderr,
                     "Invalid DrawVerticesUP type %u count %u stride %u shader "
                     "%lx task %d\n",
                     type, count, stride, (unsigned long)fvf, task_current);
        std::abort();
    }
    const auto &position = device->vertex_shader->inputs[VERTEX_INPUT_POSITION];
    for (unsigned i = 0; i < count; ++i) {
        float point[4]{};
        std::memcpy(point,
                    static_cast<const unsigned char *>(data) +
                        size_t(i) * stride + position.offset,
                    VERTEX_FORMAT_COUNT(position.format) * sizeof(float));
        for (float component : point) {
            assert(std::isfinite(component));
        }
    }
    picture_inline(type, count, data, stride);
    if (session_watch.vertices) {
        session_watch.vertices(type, count, data, stride);
    }
}

void D3DDevice_DrawVerticesUP(unsigned type, unsigned count, const void *data,
                              unsigned stride)
{
    if (data != movie_quad) {
        draw_inline(type, count, data, stride);
        return;
    }
    assert(type == D3DPT_TRIANGLESTRIP && count == 4 &&
           stride == sizeof(ScreenVertex));
    picture_movie();
    if (session_watch.movie_picture) {
        session_watch.movie_picture();
    }
}

// Point sprites and ripples fill a vertex buffer and draw it without indices.
// The chip reads count whole vertices of the bound stream from start on.
void D3DDevice_DrawVertices(unsigned type, unsigned start, unsigned count)
{
    const auto &stream = vertex_streams[0];
    assert(stream.buffer && stream.stride && count);
    const auto *data =
        ngb::vertex_data(stream.buffer, (start + count) * stream.stride);
    draw_inline(type, count, data + size_t(start) * stream.stride,
                stream.stride);
}

// Between mirror_draw_begin and mirror_draw_end the game draws the reflected
// scene into a texture of the stage's model. Both of its surfaces and the
// reflected view have to belong to one mirror in use.
static bool draws_in_mirror(const D3DDevice &device)
{
    return std::any_of(
        std::begin(mirrors), std::end(mirrors), [&](const Mirror &mirror) {
            const auto *target = mirror.used ? mirror.mirror_target : nullptr;
            return target && target->saved_target == device.buffers[0] &&
                   target->color_surface == device.render_target &&
                   target->depth_surface == device.depth_buffer &&
                   !std::memcmp(&device.transforms[D3DTS_VIEW],
                                &mirror.mirrored_view, sizeof(D3DMATRIX));
        });
}

// The pyramid's stage has a mirror of its own, which is not in that registry.
// Between pyramid_mirror_begin and pyramid_mirror_end the game draws into two
// textures of the mirror's model, by a camera that it has reflected, and keeps
// the targets that it will put back.
static bool draws_in_pyramid_mirror(const D3DDevice &device)
{
    const auto *depth = device.depth_buffer;
    return pyramid_kept_target == device.buffers[0] &&
           pyramid_kept_depth == device.depth_surface &&
           device.render_target->Parent && depth && depth->Parent &&
           !std::memcmp(&device.transforms[D3DTS_VIEW], &camera_matrices.view,
                        sizeof(D3DMATRIX));
}

// Where the game now draws a strip. Any other place stops the run.
static StripTarget strip_target(const D3DDevice &device)
{
    // Each shadow buffer keeps only depth, in its own texture.
    const bool focus = device.render_target == focus_color_target;
    const bool casters = !focus && caster_color_target &&
                         device.render_target == caster_color_target;
    if (focus || casters) {
        assert(device.depth_buffer &&
               device.depth_buffer->Parent ==
                   (focus ? focus_shadow_texture : caster_shadow_texture));
        return focus ? StripTarget::focus : StripTarget::casters;
    }
    const auto *surface = device.render_target;
    assert(surface && (surface->Common & D3DCOMMON_INTREFCOUNT_MASK));
    if (draw_queue_group == DRAW_GROUP_BUFFER) {
        assert(buffer_pass_on && !device.depth_buffer);
        assert(surface->Parent && surface->Parent == screen_buffers[1].texture);
        return StripTarget::buffer;
    }
    if (surface != device.buffers[0]) {
        assert(draws_in_mirror(device) || draws_in_pyramid_mirror(device));
        return StripTarget::mirror;
    }
    assert(device.depth_buffer && !device.depth_buffer->Parent);
    return StripTarget::screen;
}

void D3DDevice_DrawIndexedVertices(unsigned type, unsigned count,
                                   const unsigned short *indices)
{
    const auto target = strip_target(*D3D__pDevice);
    assert(type == D3DPT_TRIANGLESTRIP && count >= 3 && indices);
    const auto &stream = vertex_streams[0];
    assert(stream.buffer && stream.stride >= 3 * sizeof(float));
    assert(source_vertex_data(stream.buffer));
    if (session_watch.strip) {
        session_watch.strip(target, count);
    }
    picture_strip(draw_queue_group, {indices, count});
}

void D3DDevice_RunPushBuffer(D3DPushBuffer *commands, D3DFixup *fixup)
{
    assert(commands && !fixup);
    for (const auto &strip : ngb::model_strips(commands)) {
        assert(strip.size() <= UINT32_MAX);
        D3DDevice_DrawIndexedVertices(D3DPT_TRIANGLESTRIP,
                                      unsigned(strip.size()), strip.data());
    }
}
