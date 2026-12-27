#include "picture.h"
#include "mac/window.h"
#include "draws.h"
#include "kept_inputs.h"
#include "source_frame.h"
#include "vertex_data.h"
#include "watch.h"
#include <d3d8.h>
#include "d3d8/device.h"
#include "d3d8/resource.h"
#include "d3d8/vertex_shader.h"
#include "movie/player.h"
#include "render/draw_queue.h"
#include "shadow/buffer.h"
#include "system/main.h"
#include "system/task.h"
#include <algorithm>
#include <cassert>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <optional>
#include <map>
#include <string>
#include <string_view>
#include <utility>

thread_local bool stream_pictures;
thread_local std::function<void(std::shared_ptr<const ngb::frame::Frame>)>
    show_picture;

namespace
{
thread_local ngb::SourceImages images;
struct Current {
    ngb::SourceFrame frame{images};
    bool cleared = false;
};
thread_local std::optional<Current> current;

// The visibility tests of the pictures of the last turns, the oldest first. A
// session draws a picture without a wait for its answers. Its window queues two
// pictures at most, and the renderer has two more under way, so the fifth one
// before a picture under way is always done.
struct Tested {
    std::vector<ngb::SourceFrame::Test> tests;
    std::shared_ptr<const ngb::frame::Counts> counts;

    // The place of a report among the tests, or their number.
    static size_t place(std::span<const ngb::SourceFrame::Test> tests,
                        unsigned report)
    {
        return size_t(std::ranges::find(tests, std::optional(report),
                                        &ngb::SourceFrame::Test::report) -
                      tests.begin());
    }
};
constexpr size_t counting_turns = ngb::mac::picture_delay;
thread_local std::deque<Tested> tested;

StripUse add_strip(int group, std::span<const uint16_t> indices)
{
    auto &frame = current->frame;
    frame.begin_submission(system_state.frame_count, task_current,
                           D3DPT_TRIANGLESTRIP);
    const auto *device = D3D__pDevice;
    if (frame.depth_strip(indices)) {
        return StripUse::caster;
    }
    if (group != DRAW_GROUP_FRAME ||
        device->render_target != device->buffers[0]) {
        if (!frame.held_strip(indices).keep) {
            frame.screen_copy({}, 0);
        }
        return StripUse::elsewhere;
    }
    if (device->vertex_shader != &fvf_vertex_shader ||
        !device->vertex_shader_handle) {
        if (!frame.program_strip(indices)) {
            return StripUse::program;
        }
        return device->pixel_shader == shadow_pixel_shader ? StripUse::receiver
                                                           : StripUse::colored;
    }
    if (frame.strip(indices)) {
        return StripUse::joined;
    }
    return frame.test_strip(indices) ? StripUse::counted : StripUse::unseen;
}

// Keep the frequency without filling the log on every turn.
void name_loss(const char *how, std::string_view what,
               const ngb::SourceFrame::Loss &loss)
{
    thread_local std::map<std::pair<std::string_view, std::string_view>,
                          uint64_t>
        totals;
    auto &count = totals[{how, what}];
    const auto previous = count;
    count += loss.draws;
    if (previous && previous / 10000 == count / 10000) {
        return;
    }
    std::fprintf(stderr, "Picture %s %.*s, %llu occurrences", how,
                 int(what.size()), what.data(), (unsigned long long)count);
    if (loss.first) {
        const auto &e = *loss.first;
        std::fprintf(
            stderr,
            " (turn %d task %d target %#x primitive %u shader %#x value %#x)",
            e.turn, e.task, e.target, e.primitive, e.shader, e.value);
    }
    std::fputc('\n', stderr);
}
} // namespace

void picture_start()
{
    assert(!current);
    current.emplace();
    if (session_watch.picture) {
        session_watch.picture->start();
    }
}

bool picture_started()
{
    return current.has_value();
}

const ngb::SourceFrame &picture_under_way()
{
    return current.value().frame;
}

std::shared_ptr<const ngb::frame::Frame> picture_finish()
{
    assert(current);
    auto frame = current->frame.finish();
    if (session_watch.picture) {
        session_watch.picture->finish(current->frame, *frame);
    }
    if (tested.size() == counting_turns) {
        tested.pop_front();
    }
    tested.push_back({current->frame.tests(), frame->counts()});
    current.reset();
    return frame;
}

void picture_end()
{
    if (!current) {
        return;
    }
    for (const auto &[name, loss] : current->frame.omitted()) {
        name_loss("omitted", name, loss);
    }
    for (const auto &[name, loss] : current->frame.approximated()) {
        name_loss("approximated", name, loss);
    }
    auto frame = picture_finish();
    if (show_picture) {
        show_picture(std::move(frame));
    }
}

void picture_drop()
{
    current.reset();
}

// Whether there is a picture must not decide anything in the game. It takes a
// random number for each flare of a light whose first count is not zero, and
// the second count only fades the flares. So the first one is never zero here,
// even where the light is out of the picture and the chip would count none.
unsigned picture_samples(unsigned report)
{
    constexpr unsigned unobstructed = 1;
    if (!current || tested.size() < counting_turns) {
        return unobstructed;
    }
    const auto &now = current->frame.tests();
    const auto asked = Tested::place(now, report);
    const auto &then = tested.front();
    const auto *samples = then.counts->samples();
    if (asked == now.size() || !samples) {
        return unobstructed;
    }
    // A light that was not tested then has only now come into view. The game
    // shows none before its first count.
    const auto counted = Tested::place(then.tests, report);
    const auto seen =
        counted < then.tests.size() ? then.tests[counted].samples(*samples) : 0;
    return unsigned(now[asked].whole ? std::max<uint64_t>(seen, 1) : seen);
}

// How far the chip has read the commands beside the draws.
static const volatile unsigned *inputs_read;

// Every draw comes through here before a picture takes it, and so does the end
// of a frame that draws nothing.
void picture_commands(const volatile unsigned *next)
{
    auto *watch = session_watch.picture;
    const auto *end = D3D__pDevice->put;
    if (current && !current->cleared) {
        if (const auto color = frame_clear()) {
            current->cleared = true;
            current->frame.clear(*color);
            if (watch) {
                watch->clear(*color);
            }
        }
    }
    ngb::keep_inputs(inputs_read, end);
    if (current) {
        current->frame.commands(inputs_read, end);
        if (watch) {
            watch->commands(inputs_read, end);
        }
    } else {
        images.forget();
        tested.clear();
        if (watch) {
            watch->forget();
        }
    }
    inputs_read = next;
}

// Every draw names a last vertex, whether or not a picture shows the draw.
static void keep_last(const void *vertex, unsigned stride)
{
    picture_commands(D3D__pDevice->put);
    ngb::keep_inputs(static_cast<const unsigned char *>(vertex), stride);
}

void picture_strip(int group, std::span<const uint16_t> indices)
{
    assert(!indices.empty());
    const auto &stream = vertex_streams[0];
    const size_t last = stream.offset + size_t(indices.back()) * stream.stride;
    assert(last + stream.stride <= UINT_MAX);
    keep_last(ngb::vertex_data(stream.buffer, unsigned(last) + stream.stride) +
                  last,
              stream.stride);
    if (!current) {
        return;
    }
    const auto use = add_strip(group, indices);
    if (session_watch.picture) {
        session_watch.picture->strip(indices, use);
    }
}

void picture_movie()
{
    keep_last(&movie_quad[3], sizeof *movie_quad);
    if (current) {
        current->frame.begin_submission(system_state.frame_count, task_current,
                                        D3DPT_TRIANGLESTRIP);
        current->frame.movie();
        if (session_watch.picture) {
            session_watch.picture->movie();
        }
    }
}

void picture_inline(unsigned type, unsigned count, const void *data,
                    unsigned stride)
{
    assert(count);
    keep_last(static_cast<const std::byte *>(data) + size_t(count - 1) * stride,
              stride);
    if (!current) {
        return;
    }
    const auto *device = D3D__pDevice;
    const std::span bytes(static_cast<const std::byte *>(data),
                          size_t(count) * stride);
    // The fades have no image, and so no coordinates in one. The filters and
    // the captures give no color, and one filter reads four images. A dock's
    // pass brings coordinates for three and reads two.
    constexpr unsigned long colors = D3DFVF_XYZRHW | D3DFVF_DIFFUSE;
    constexpr unsigned long plain = D3DFVF_XYZRHW | D3DFVF_TEX1;
    const auto format = device->vertex_shader_handle;
    // Both kinds of strip have their four corners in the same order.
    const bool quad =
        (type == D3DPT_TRIANGLESTRIP || type == D3DPT_QUADSTRIP) &&
        count == 4 &&
        (format == colors || format == (colors | D3DFVF_TEX1) ||
         format == plain || format == (D3DFVF_XYZRHW | D3DFVF_TEX3) ||
         format == (D3DFVF_XYZRHW | D3DFVF_TEX4));
    auto *watch = session_watch.picture;
    auto &frame = current->frame;
    frame.begin_submission(system_state.frame_count, task_current, type);
    if (device->render_target != device->buffers[0]) {
        const auto held = frame.held_shape(type, bytes, stride);
        if (held.keep) {
            if (watch) {
                held.joined ? watch->held_shape(type, bytes, stride)
                            : watch->left_out();
            }
            return;
        }
        const bool warp = format == WARP_VERTEX_FORMAT && count == 4;
        const auto corners =
            quad || warp ? bytes : std::span<const std::byte>{};
        const bool copied = current->frame.screen_copy(corners, stride);
        if (!copied) {
            frame.leave_out();
        }
        if (watch) {
            watch->copied(corners, stride);
            if (!copied) {
                watch->left_out();
            }
        }
        return;
    }
    if ((format & D3DFVF_POSITION_MASK) == D3DFVF_XYZ) {
        // The picture names what it cannot take.
        const bool joined = frame.shape(type, bytes, stride);
        if (watch) {
            joined ? watch->shape(type, bytes, stride) : watch->left_out();
        }
        return;
    }
    if (type == D3DPT_LINELIST &&
        (format & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW) {
        // The picture names what it cannot take.
        const bool joined = frame.screen_lines(bytes, stride);
        if (watch) {
            joined ? watch->lines(bytes, stride) : watch->left_out();
        }
        return;
    }
    const bool joined = quad && current->frame.screen_quad(bytes, stride);
    if (!joined) {
        frame.leave_out();
    }
    if (watch) {
        joined ? watch->quad(bytes, stride) : watch->left_out();
    }
}

void picture_addition(const ngb::frame::State &state, ngb::frame::Geometry mesh)
{
    // The first draw of the game brings the clear, which can only come first.
    if (!current || !current->cleared) {
        return;
    }
    if (current->frame.addition(state, mesh) && session_watch.picture) {
        const auto *device = D3D__pDevice;
        session_watch.picture->addition(mesh, device->render_target !=
                                                  device->buffers[0]);
    }
}
