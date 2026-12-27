// Give back what the game keeps from its devices until the console is switched
// off. Nothing else may be left by then, so this also finds a leak.
#include "teardown.h"
#include "console.h"
#include "display_device.h"
#include "fiber.h"
#include "session.h"
#include "utility_drive.h"
#include <d3d8.h>
#include <xgraphics.h>
#include "d3d8/resource.h"
#include "effect/run.h"
#include "file/block.h"
#include "file/install.h"
#include "file/load.h"
#include "game/world.h"
#include "model/cloth.h"
#include "model/material_fade.h"
#include "model/model.h"
#include "render/point_sprite.h"
#include "render/shader.h"
#include "render/vertex_draw.h"
#include "screen/buffer.h"
#include "screen/overlay.h"
#include "screen/ripple.h"
#include "screen/shade.h"
#include "shadow/buffer.h"
#include "system/disc_error.h"
#include "system/main.h"
#include "system/task.h"
#include "ui/image_bank.h"
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <utility>
#include <vector>

extern D3DSurface *saved_render_target, *saved_depth_buffer;
extern D3DSurface *screen_render_target, *screen_depth_buffer;
extern PixelShader *screen_filter_taps_shader, *screen_filter_glow_shader,
    *screen_filter_texture_shader, *screen_filter_shade_shader;
extern ShaderPair shader_pairs[SHADER_PAIRS];
extern PixelShader *bump_pixel_shader;
extern VertexShaderHandle pyramid_mirror_shader;
extern void vertex_buffer_pool_destroy();

// frame_task clears this word when it starts, and nothing reads it.
extern int unread_8c4958;
static unsigned frame_task_starts;
void watch_frame_task_starts()
{
    unread_8c4958 = 1;
}
void count_frame_task_starts()
{
    frame_task_starts += !std::exchange(unread_8c4958, 1);
}

static void release_last(D3DResource *resource)
{
    [[maybe_unused]] const auto remaining = D3DResource_Release(resource);
    assert(!remaining);
}

static void release_pair(ShaderPair &pair)
{
    assert(pair.references == 1);
    [[maybe_unused]] const auto remaining = shader_pair_release(&pair);
    assert(!remaining);
}

// screen_capture_draw clears a texture by a surface that it never releases,
// once for each clear. Every one of them holds the texture, and only the
// device's allocations still know where it is.
static void release_kept_surfaces(const D3DTexture &texture)
{
    std::vector<D3DSurface *> kept;
    for (const auto &[data, bytes] : device_allocations()) {
        auto *surface = static_cast<D3DSurface *>(data);
        if (bytes == sizeof(D3DSurface) &&
            (surface->Common & D3DCOMMON_TYPE_MASK) == D3DCOMMON_TYPE_SURFACE &&
            surface->Parent == &texture) {
            kept.push_back(surface);
        }
    }
    for (auto *surface : kept) {
        release_last(surface);
    }
}

// pyramid_mirror_depth_prepare keeps a surface for each start of its stage. The
// texture went with the stage's model, so nothing tells whose surface it was.
// Every other one has gone by now.
static void release_pyramid_surfaces()
{
    std::vector<void *> kept;
    for (const auto &[data, bytes] : device_allocations()) {
        if (bytes == sizeof(D3DSurface) &&
            (static_cast<D3DSurface *>(data)->Common & D3DCOMMON_TYPE_MASK) ==
                D3DCOMMON_TYPE_SURFACE) {
            kept.push_back(data);
        }
    }
    for (auto *surface : kept) {
        XMemFreeDefault(surface, device_memory);
    }
}

static void release_screen_files()
{
    for (auto &bank : image_banks) {
        if (bank.loaded) {
            image_bank_release(&bank);
        }
    }
    for (auto *shader :
         {&screen_filter_taps_shader, &screen_filter_glow_shader,
          &screen_filter_texture_shader, &screen_filter_shade_shader}) {
        assert(*shader);
        D3DDevice_DeletePixelShader(*shader);
        *shader = nullptr;
    }
    for (auto &shader : shader_block.distortion_shaders) {
        assert(shader);
        D3DDevice_DeletePixelShader(shader);
        shader = nullptr;
    }
    for (auto &buffer : point_buffers) {
        release_last(buffer);
        buffer = nullptr;
    }
    point_buffer = nullptr;
    point_buffer_address = 0;
    release_kept_surfaces(*screen_buffers[0].texture);
    for (auto &buffer : screen_buffers) {
        release_last(buffer.texture);
        buffer.texture = nullptr;
    }
    for (auto &texture : screen_shade.textures) {
        release_last(texture);
        texture = nullptr;
    }
    for (auto *surface :
         {&screen_overlay.shown_buffer, &screen_overlay.drawn_buffer,
          &screen_render_target, &screen_depth_buffer}) {
        [[maybe_unused]] const auto remaining = D3DResource_Release(*surface);
        assert(remaining);
        *surface = nullptr;
    }
}
// The renderer normally keeps the global shaders for the life of the app.
static void release_shader_pairs()
{
    for (auto &pair : shader_pairs) {
        if (pair.references) {
            release_pair(pair);
        }
    }
}
static void release_ripples()
{
    for (auto &ripple : screen_ripples) {
        for (auto &buffer : ripple.buffers) {
            assert(buffer);
            release_last(buffer);
            buffer = nullptr;
        }
    }
    for (auto &texture : ripple_textures) {
        assert(texture);
        release_last(texture);
        texture = nullptr;
    }
    D3DDevice_DeletePixelShader(ripple_pixel_shader);
    ripple_pixel_shader = nullptr;
}

// device_destroy frees these pages with the rest of the device.
void release_reports()
{
    for (auto &page : D3D__pDevice->reports) {
        if (page) {
            XMemFreeDefault(page, report_memory);
            page = nullptr;
        }
    }
}

static void stop_install()
{
    if (install_copy_thread_handle) {
        std::fprintf(stderr,
                     "Closing install worker, live stacks before stop %d\n",
                     ngb::live_stacks());
    }
    task_start(0, install_copy_stop);
    auto began = std::chrono::steady_clock::now();
    while (task_state(0)) {
        assert(std::chrono::steady_clock::now() - began <
               std::chrono::seconds(20));
        tasks_run();
        pass_utility_blank();
        service_utility();
        std::this_thread::yield();
    }
    assert(!install_copy_thread_handle);
}

static void release(int number)
{
    std::free(system_state.blocks[number].address);
    system_state.blocks[number] = {};
}

// Take down what game_systems_init keeps in physical block 1.
static void release_models()
{
    vertex_buffer_pool_destroy();
    cloth_heap = nullptr;
    material_fades = nullptr;
    material_fade_capacity = 0;
    release(1);
}

static void release_vertex_shader(VertexShaderHandle &handle)
{
    ShaderPair temporary{};
    temporary.references = 1;
    temporary.vertex_shader = handle;
    release_pair(temporary);
    handle = 0;
}

static void release_shadows()
{
    for (auto &handle : shadow_vertex_shaders) {
        release_vertex_shader(handle);
    }
    D3DDevice_DeletePixelShader(shadow_pixel_shader);
    shadow_pixel_shader = nullptr;
    release_last(focus_shadow_texture);
    focus_shadow_texture = nullptr;
    // Every start of frame_task took a reference of both and kept it. The
    // device has the other one.
    const auto color = D3DResource_Release(saved_render_target);
    const auto depth = D3DResource_Release(saved_depth_buffer);
    assert(color == frame_task_starts && depth == frame_task_starts);
    saved_render_target = saved_depth_buffer = nullptr;
    // caster_shadow_texture_set keeps the level that it takes on every call.
    // Its textures are in the files of stages, some of them unloaded by now.
    const auto &files = system_state.blocks[0];
    const auto in_file = [&](const void *data) {
        return reinterpret_cast<uintptr_t>(data) -
                   reinterpret_cast<uintptr_t>(files.address) <
               files.size;
    };
    std::vector<D3DSurface *> levels;
    for (const auto &[data, bytes] : device_allocations()) {
        auto *level = static_cast<D3DSurface *>(data);
        if (bytes == sizeof(D3DSurface) && in_file(level->Parent)) {
            levels.push_back(level);
        }
    }
    for (auto *level : levels) {
        XMemFreeDefault(level, device_memory);
    }
    caster_shadow_texture = nullptr;
}

// Release what the game keeps from its device until the console is switched
// off. Nothing else may be left.
static void release_device()
{
    D3DDevice_SetStreamSource(0, nullptr, 0);
    release_screen_files();
    D3DDevice_DeletePixelShader(bump_pixel_shader);
    bump_pixel_shader = nullptr;
    auto *device = D3D__pDevice;
    if (device->lights) {
        XMemFreeDefault(device->lights, device_memory);
        device->lights = nullptr;
    }
    release_reports();
    // The map behind the title starts frame_task, which makes the rest.
    if (focus_shadow_texture) {
        release_shadows();
        effect_systems_end();
        release_ripples();
    }
    if (pyramid_mirror_shader) {
        release_vertex_shader(pyramid_mirror_shader);
        release_pyramid_surfaces();
    }
    // The notice of a bad disc never ends, so the game keeps its image.
    if (disc_error_memory) {
        XMemFreeDefault(disc_error_memory, notice_memory);
        disc_error_memory = nullptr;
    }
    release_shader_pairs();
    assert(device_allocations().empty());
}

void release_game()
{
    ngb::end_game();
    // The title may already have placed scene actors when Start wins.
    // Retire their model and vertex leases before the backing heap.
    load_queue_abort();
    units_and_stages_reset();
    models_release_all();
    for (int i = 0; i < TASKS; ++i) {
        task_end(i);
    }
    // At 30 frames a second tasks_run still polls the pads.
    if (install_copy_thread_handle) {
        stop_install();
    }
    // The load queue releases every file when it starts.
    task_start(LOAD_QUEUE_TASK, load_queue_task);
    tasks_run();
    for (auto &entry : file_blocks) {
        assert(!entry.used);
    }
    assert(!load_queue_busy_inline());
    task_end(LOAD_QUEUE_TASK);
    close_pads();
    assert(!ngb::live_stacks());
    release_device();
    release_models();
    release(0);
    ngb::release_display();
}
