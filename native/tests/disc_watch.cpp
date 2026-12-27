// What the tests of the disc watch in each draw and each turn of a session. The
// device in native/app does without any of it.
#include "disc_input.h"
#include "disc_picture.h"
#include "disc_sound.h"
#include "app/draws.h"
#include "app/session.h"
#include "app/watch.h"
#include "vertex_data.h"
#include "camera/view.h"
#include "d3d8/device.h"
#include "d3d8/pixel_shader.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"
#include "game/world.h"
#include "object/drift.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/pass_states.h"
#include "render/shader.h"
#include "render/state_cache.h"
#include "render/vertex.h"
#include "render/vertex_draw.h"
#include "scene/scene.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/receiver.h"
#include "system/main.h"
#include "system/task.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <set>
#include <utility>

extern DriftVertex *drift_vertices;
extern Drift *drifts;
extern int draw_queue_group;
extern D3DSurface *buffer_pass_saved_depth;
extern D3DSurface *buffer_pass_saved_target;
extern void focus_receiver_states(const VertexRun *);
extern void caster_receiver_states(const VertexRun *);
extern ShaderPair shader_pairs[SHADER_PAIRS];
extern PixelShader *screen_filter_taps_shader;
extern VertexShaderHandle pyramid_mirror_shader;
extern D3DXMATRIX focus_world_view_projection_transposed;
extern D3DXMATRIX focus_draw_texture_transposed;
extern D3DXMATRIX caster_world_view_projection_transposed;
extern D3DXMATRIX caster_draw_texture_transposed;
extern D3DXMATRIX camera_view_projection_transposed;
extern float focus_lift_normals[4];
extern float focus_lift_no_normals[4];
extern float focus_pixel_level[4];
extern void frame_game_begin();
extern void trace_turn();
extern void check_movie_picture();
extern void note_flicker_filter(unsigned level);
extern void note_luma_filter();
extern void note_vertex_program(unsigned address);
extern void note_av_pack();
extern void note_reverb(int preset);

static SubmittedDraws counts;
static unsigned mirrored_strips, caster_strips, caster_receivers;
static const D3DResource *mirror_texture; // of the last reflected strip
static unsigned draws_by_type[D3DPT_POLYGON + 1];

void (*observe_strip)();
void (*observe_turn)();

const SubmittedDraws &submitted()
{
    return counts;
}

// The app's own answer. Print the first of each kind that a report gets.
static unsigned report_answer(unsigned report)
{
    static std::set<std::pair<unsigned, unsigned>> told;
    const unsigned samples = picture_samples(report);
    if (told.insert({report, (std::min)(samples, 2U)}).second) {
        std::fprintf(stderr, "Visibility report %u answered with %u\n", report,
                     samples);
    }
    return samples;
}
unsigned submitted_strips()
{
    return counts.strips;
}

unsigned submitted_mirrored_strips()
{
    return mirrored_strips;
}

StageShadow stage_shadow()
{
    return {caster_strips, caster_receivers};
}

unsigned submitted_draws(unsigned type)
{
    assert(type < std::size(draws_by_type));
    return draws_by_type[type];
}

// Begin a frame for the fixtures that have no loop and call the game's parts
// themselves.
void begin_draw_frame()
{
    begin_device_frame();
    frame_game_begin();
}

void picture_frame(const char *label, unsigned color)
{
    picture_screen(label, 0);
    clear_color = color;
    frame_game_begin();
}

static void check_vertices(unsigned type, unsigned count, const void *data,
                           unsigned stride)
{
    const auto *device = D3D__pDevice;
    const auto fvf = device->vertex_shader_handle;
    ++draws_by_type[type];
    // Check these draws against what the game made them from.
    if (data == drift_vertices) {
        assert(type == D3DPT_POINTLIST && fvf == (D3DFVF_XYZ | D3DFVF_DIFFUSE));
        assert(task_current == DRAW_TASK && count && count <= DRIFTS);
        assert(stride == sizeof(DriftVertex) && data == drift_vertices &&
               drifts);
        assert(device->textures[3] &&
               device->textures[3] == state_cache.textures[3]);
        assert(D3D__RenderState[D3DRS_POINTSPRITEENABLE] &&
               D3D__RenderState[D3DRS_POINTSCALEENABLE]);
        unsigned n = 0;
        for (unsigned i = 0; i < DRIFTS; ++i) {
            const Drift &d = drifts[i];
            if (d.life >= 0 && d.life <= d.move_life) {
                assert(n < count);
                const auto &v = drift_vertices[n++];
                for (int k = 0; k < 3; ++k) {
                    assert(std::isfinite(v.position[k]) &&
                           v.position[k] == d.position[k]);
                }
                assert((v.color & 0xffffff) == (unsigned(d.color) & 0xffffff));
            }
        }
        assert(n == count);
        return;
    }
    if (type == D3DPT_TRIANGLESTRIP && count == 4 &&
        fvf == (D3DFVF_XYZRHW | D3DFVF_TEX4)) {
        assert(stride == 12 * sizeof(float) && device->textures[0]);
        assert(device->pixel_shader &&
               device->pixel_shader == screen_filter_taps_shader);
        unsigned used = 0;
        while (used < 4 && device->textures[used]) {
            assert(device->textures[used] == device->textures[0]);
            ++used;
        }
        for (unsigned i = used; i < 4; ++i) {
            assert(!device->textures[i]);
        }
        for (unsigned i = 0; i < count; ++i) {
            float vertex[12];
            std::memcpy(vertex,
                        static_cast<const unsigned char *>(data) + i * stride,
                        stride);
            for (unsigned j = 0; j < 4 + 2 * used; ++j) {
                assert(std::isfinite(vertex[j]));
            }
        }
        return;
    }
    if (type == D3DPT_QUADSTRIP && count == 4 &&
        fvf == (D3DFVF_XYZRHW | D3DFVF_TEX1)) {
        assert(stride == sizeof(ScreenVertex));
        auto *corners = static_cast<const ScreenVertex *>(data);
        auto *tex = device->textures[0];
        assert(tex && tex == state_cache.textures[0] &&
               (tex->Common & D3DCOMMON_INTREFCOUNT_MASK));
        assert(device->pixel_shader == state_cache.pixel_shader);
        for (unsigned i = 0; i < count; ++i) {
            auto &v = corners[i];
            assert(std::isfinite(v.position.x) && std::isfinite(v.position.y) &&
                   std::isfinite(v.position.z) && std::isfinite(v.position.w));
            assert(std::isfinite(v.u) && std::isfinite(v.v));
        }
        return;
    }
    if (type == D3DPT_TRIANGLESTRIP && count == 4 &&
        fvf == (D3DFVF_XYZRHW | D3DFVF_DIFFUSE)) {
        assert(stride == sizeof(ScreenColorVertex));
        auto *corners = static_cast<const ScreenColorVertex *>(data);
        for (unsigned i = 0; i < count; ++i) {
            auto &p = corners[i].position;
            assert(std::isfinite(p.x) && std::isfinite(p.y) &&
                   std::isfinite(p.z) && std::isfinite(p.w));
        }
        ++counts.tints;
        return;
    }
    if (type == D3DPT_TRIANGLESTRIP && count == 4 &&
        fvf == (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1)) {
        assert(stride == sizeof(QuadVertex));
        auto *corners = static_cast<const QuadVertex *>(data);
        auto *tex = device->textures[0];
        assert(tex == state_cache.textures[0]);
        if (tex) {
            assert(tex->Common & D3DCOMMON_INTREFCOUNT_MASK);
            ++counts.quads;
        } else {
            // draw_list_draw also emits plain colored panels.
            assert(D3D__TextureState[0][D3DTSS_COLORARG2] == D3DTA_DIFFUSE);
            ++counts.panels;
        }
        for (unsigned i = 0; i < count; ++i) {
            auto &v = corners[i];
            assert(std::isfinite(v.x) && std::isfinite(v.y) &&
                   std::isfinite(v.z) && std::isfinite(v.w) &&
                   std::isfinite(v.u) && std::isfinite(v.v));
        }
        return;
    }
}

static void observe_receiver(const D3DDevice *device)
{
    unsigned i = 0;
    while (i < RECEIVER_SHADERS &&
           device->vertex_shader_handle != shadow_vertex_shaders[i]) {
        ++i;
    }
    assert(i < RECEIVER_SHADERS &&
           device->vertex_shader_address == shadow_program_slots[i]);
    assert(device->pixel_shader && device->pixel_shader == shadow_pixel_shader);
    assert(D3D__RenderState[D3DRS_SHADOWFUNC] == D3DCMP_GREATEREQUAL);
    assert(D3D__TextureState[0][D3DTSS_BORDERCOLOR] == 0xffffffff);
    auto matches = [](unsigned slot, const D3DXMATRIX &matrix) {
        return !std::memcmp(vertex_shader_constants[slot], matrix.m,
                            16 * sizeof(float));
    };
    auto lifts = [](const float *lift) {
        return !std::memcmp(vertex_shader_constants[0x74], lift,
                            4 * sizeof(float));
    };
    auto shades = [device](const float *level) {
        const auto grey = unsigned(std::nearbyint(level[0] * 255.0F));
        return (device->shader_constants[RECEIVER_PIXEL_LEVEL] & 0xffffff) ==
               grey * 0x010101;
    };
    assert(device->textures[0]);
    if (device->textures[0] == caster_shadow_texture) {
        // The source gives an unblended run no lift, so it can hold anything.
        // A blended run takes its last weight from a lift of ones.
        static constexpr float ones[]{1, 1, 1, 1};
        const bool blended =
            i == RECEIVER_SHADER_BLEND_1 || i == RECEIVER_SHADER_BLEND_2;
        assert(matches(0x60, blended
                                 ? camera_view_projection_transposed
                                 : caster_world_view_projection_transposed) &&
               matches(0x64, caster_draw_texture_transposed));
        assert(!blended || lifts(ones));
        assert(shades(caster_pixel_level));
        ++caster_receivers;
        return;
    }
    assert(device->textures[0] == focus_shadow_texture);
    assert((matches(0x60, focus_world_view_projection_transposed) &&
            matches(0x64, focus_draw_texture_transposed)) ||
           (matches(0x60, focus_to_screen_transposed) &&
            matches(0x64, focus_texture_transposed)));
    assert(lifts(i == RECEIVER_SHADER_DIFFUSE ? focus_lift_no_normals
                                              : focus_lift_normals));
    assert(shades(focus_pixel_level));
}

// The mirror of the pyramid's stage shows the texture that the reflected scene
// went into, by a program of the stage's own.
static void observe_pyramid_mirror(const D3DDevice *device)
{
    const auto *texture = device->textures[0];
    assert(texture && texture == mirror_texture);
    assert(device->render_target == device->buffers[0] &&
           !device->pixel_shader);
}

static void check_strip(StripTarget target, unsigned count)
{
    const auto *device = D3D__pDevice;
    const auto &stream = vertex_streams[0];
    const bool caster = target == StripTarget::casters;
    const bool shadow = caster || target == StripTarget::focus;
    if (caster) {
        assert(!D3D__RenderState[D3DRS_COLORWRITEENABLE] &&
               !std::memcmp(&device->transforms[D3DTS_VIEW], &caster_view.view,
                            sizeof(D3DMATRIX)) &&
               !std::memcmp(&device->transforms[D3DTS_PROJECTION],
                            &caster_view.projection, sizeof(D3DMATRIX)));
    } else if (!shadow) {
        assert(task_state(DRAW_TASK));
    }
    if (target == StripTarget::buffer) {
        assert(buffer_pass_saved_target == device->buffers[0]);
        assert(buffer_pass_saved_depth && !buffer_pass_saved_depth->Parent);
    }
    if (!device->vertex_shader_handle) {
        // The receiver clears both shaders for an untextured run. Verify
        // that the queued command for this exact stream requested it.
        assert(!shadow && !device->pixel_shader && !state_cache.vertex_shader);
        bool untextured_receiver = false;
        assert(state_command_count < STATE_COMMANDS);
        for (unsigned i = 0; i < state_command_count; ++i) {
            const auto &c = state_commands[i];
            if (c.kind == STATE_CALL &&
                (c.first == (StateWord)STATE_CALLBACK(focus_receiver_states) ||
                 c.first ==
                     (StateWord)STATE_CALLBACK(caster_receiver_states))) {
                auto *run = reinterpret_cast<const VertexRun *>(c.second);
                if (run->vertices == stream.buffer &&
                    !(run->vertex_shader & D3DFVF_TEXCOUNT_MASK)) {
                    untextured_receiver = true;
                }
            }
        }
        assert(untextured_receiver);
    } else if (device->vertex_shader != &fvf_vertex_shader) {
        bool pair = false;
        if (device->vertex_shader_handle) {
            for (auto &p : shader_pairs) {
                if (p.references &&
                    device->vertex_shader_handle == p.vertex_shader) {
                    pair = true;
                    // A pair may own just the vertex shader. Distortion,
                    // for example, binds its pixel shader separately.
                    assert(device->vertex_shader_address == 0);
                    auto *pixel = device->pixel_shader;
                    assert(state_cache.vertex_shader == p.vertex_shader &&
                           state_cache.pixel_shader == pixel);
                    if (p.pixel_definition) {
                        assert(pixel && pixel == p.pixel_shader);
                    }
                    if (pixel) {
                        assert(pixel->references > 0 &&
                               pixel->definition == &pixel->copy);
                    }
                }
            }
        }
        if (!pair) {
            if (!device->vertex_shader_handle ||
                device->pixel_shader != shadow_pixel_shader) {
                std::fprintf(stderr,
                             "nonstandard shader %lx cache %lx pixel %p stride "
                             "%u count %u shadow %d group %d clock %u\n",
                             (unsigned long)device->vertex_shader_handle,
                             (unsigned long)state_cache.vertex_shader,
                             (void *)device->pixel_shader, stream.stride, count,
                             int(shadow), draw_queue_group, scene_clock);
            }
            assert(!shadow && device->vertex_shader_handle);
            if (device->vertex_shader_handle == pyramid_mirror_shader) {
                observe_pyramid_mirror(device);
            } else {
                observe_receiver(device);
            }
        }
    }
    if (observe_strip && !shadow) {
        observe_strip();
    }
    assert(state_cache.transforms[D3DTS_WORLD]);
    if (caster) {
        ++caster_strips;
    } else if (shadow) {
        ++counts.focus_strips;
        counts.focus_indices += count;
    } else {
        // The cache begins each turn empty. A page of text can hold the
        // camera's task with the rest of play, and then the device keeps the
        // view and the projection of the turn before.
        auto kept = [device](unsigned index, const Matrix &matrix) {
            return state_cache.transforms[index] ||
                   !std::memcmp(&device->transforms[index], &matrix,
                                sizeof(D3DMATRIX));
        };
        assert(kept(D3DTS_VIEW, camera_matrices.view) &&
               kept(D3DTS_PROJECTION, camera_matrices.projection));
        if (D3D__RenderState[D3DRS_ZBIAS]) {
            assert(D3D__RenderState[D3DRS_SOLIDOFFSETENABLE]);
        }
        if (target == StripTarget::mirror) {
            mirror_texture = device->render_target->Parent;
            ++mirrored_strips;
        } else {
            ++counts.strips;
            counts.indices += count;
        }
    }
}

// What the console and the game have done in a turn that is over. A test may
// call the devices between two turns, so last is from the start of this one.
static void check_turn(const DeviceCalls &last)
{
    const auto calls = device_calls();
    // The next picture is cleared before the game chooses a target or a
    // viewport for it.
    const auto *device = D3D__pDevice;
    const auto &view = device->viewport;
    assert(device->render_target == device->buffers[0] &&
           device->depth_buffer == device->depth_surface);
    assert(!view.X && !view.Y &&
           view.Width == unsigned(present_parameters.BackBufferWidth) &&
           view.Height == unsigned(present_parameters.BackBufferHeight));
    assert(!buffer_pass_saved_target && !buffer_pass_saved_depth);
    assert(calls.polls == calls.feedbacks + calls.empty_ports);
    if (calls.commits == last.commits) {
        // A loop inside a task shows its own pictures. It never ends, and only
        // the pads and the sound go on beside it.
        assert(task_current != TASK_NONE && calls.polls > last.polls);
    } else {
        assert(calls.polls == last.polls + tasks_steps_made &&
               calls.commits == last.commits + 1);
        // frame_loop keeps the chip at most one picture behind. Its first two
        // frames have nothing to wait for.
        assert(calls.pictures_waiting <= 1 || system_state.frame_count < 2);
    }
    trace_turn();
    if (observe_turn) {
        observe_turn();
    }
}

// A full buffer stops the app in play, so no route may come near one.
static size_t most_commands, command_room;
static void check_commands(size_t queued, size_t room)
{
    assert(queued <= room / 2);
    most_commands = (std::max)(most_commands, queued);
    command_room = room;
}

void report_commands()
{
    if (command_room) {
        std::fprintf(stderr, "The fullest frame queued %zu of %zu words\n",
                     most_commands, command_room);
    }
}

static unsigned (*played_light)(unsigned);

void unwatch_session()
{
    session_watch = {};
    visible_pixels = played_light;
}

void watch_session()
{
    played_light = visible_pixels;
    session_watch.turn = check_turn;
    session_watch.blank = trace_streams;
    session_watch.commands = check_commands;
    session_watch.strip = check_strip;
    session_watch.vertices = check_vertices;
    session_watch.movie_picture = check_movie_picture;
    session_watch.flicker_filter = note_flicker_filter;
    session_watch.luma_filter = note_luma_filter;
    session_watch.vertex_program = note_vertex_program;
    session_watch.av_pack = note_av_pack;
    session_watch.reverb = note_reverb;
    session_watch.picture = watch_pictures();
    visible_pixels = report_answer;
}
