#include "disc_picture.h"
#include "disc_input.h"
#include "frame_copies.h"
#include "mac/window.h"
#include "source_frame.h"
#include "app/draws.h"
#include "app/watch.h"
#include "graphics_memory.h"
#include <d3d8.h>
#include "content/xpr.h"
#include "camera/view.h"
#include "d3d8/device.h"
#include "d3d8/resource.h"
#include "d3d8/vertex_shader.h"
#include "model/mesh.h"
#include "model/model.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/receiver.h"
#include "system/main.h"
#include "unit/unit.h"

#include <bit>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <exception>
#include <set>
#include <stdexcept>
#include <string>

const char *picture_path;
bool draw_pictures;
thread_local ngb::mac::Window *presentation_window;
namespace
{
// Every reason with its number of draws, whether it left them out or not.
std::map<std::string_view, unsigned> untranslated(const ngb::SourceFrame &from)
{
    std::map<std::string_view, unsigned> counts;
    for (const auto *losses : {&from.omitted(), &from.approximated()}) {
        for (const auto &[name, loss] : *losses) {
            counts[name] += loss.draws;
        }
    }
    return counts;
}

// The same session can reach two observations with the same local turn
// number. Count the pictures begun for the display.
thread_local uint64_t display_tick;
struct Capture {
    unsigned turn;
    bool streaming = false;
    const char *screen = nullptr;
    bool movie = false;
    float shape = 0;
    FrameCopies copies;
    // What the picture itself said at its end.
    std::map<const D3DResource *, ngb::SourceFrame::DepthImage> depth_images;
    std::map<std::string_view, unsigned> untranslated;
    unsigned skipped = 0;
    std::vector<size_t> subject;
    unsigned quads = 0, panels = 0, shapes = 0, effects = 0;
    unsigned strips = 0, other = 0, programs = 0;
    unsigned tests = 0; // strips that only count what can be seen of a light
    std::vector<size_t> additions; // of the draws, those that the port adds
    unsigned casters = 0; // in the passes that fill shadow buffers
    unsigned receivers = 0; // of the strips, those that receive a shadow
    std::optional<unsigned> clear;
    unsigned unasked = 0; // left out although no visibility test was open
    explicit Capture(unsigned turn) : turn(turn)
    {
    }
    // How many draws the picture has so far.
    size_t draws() const
    {
        return size_t(strips) + quads + shapes + tests + additions.size();
    }
};
thread_local std::optional<Capture> current;
// The picture of a turn that is over, until the test that began it takes it.
thread_local std::shared_ptr<const ngb::frame::Frame> finished;

thread_local std::vector<Picture> saved;
thread_local std::shared_ptr<const ngb::frame::Frame> latest;
thread_local std::vector<ShadowPass> shadows;
thread_local std::vector<size_t> latest_added;

// The matrices are those of the turn that the picture shows.
std::vector<ShadowPass> shadow_passes(const Capture &c,
                                      const ngb::frame::Frame &frame)
{
    std::vector<ShadowPass> passes;
    size_t strips = 0;
    for (const auto &[texture, image] : c.depth_images) {
        if (image.kept) {
            continue; // its casters and its matrix are of an earlier turn
        }
        const bool focus = texture == focus_shadow_texture;
        assert(focus || texture == caster_shadow_texture);
        // A source frame has no boundary but those that make an image.
        const auto &pass = frame.boundaries()[image.id - 1].nested;
        assert(pass->depth_only());
        if (pass->draws().empty()) {
            continue; // no caster to compare the image with
        }
        strips += pass->draws().size();
        const auto &texels =
            focus ? focus_texture_matrix : caster_texture_matrix;
        passes.push_back({focus ? "focus" : "casters", pass,
                          std::bit_cast<ngb::frame::Matrix>(texels)});
    }
    // The rest had a view without a width.
    const auto &counts = c.untranslated;
    const auto lost = counts.find("D3DTS_PROJECTION");
    assert(strips + (lost == counts.end() ? 0 : lost->second) == c.casters);
    return passes;
}
} // namespace

bool belongs_to_model(Model &model, const D3DResource *buffer)
{
    assert(model.file);
    for (int i = 0; i < model_mesh_count(&model); ++i) {
        auto *mesh = model_mesh(&model, i);
        if (!mesh || !mesh->runs) {
            continue;
        }
        for (unsigned n = 0; n < mesh->runs->count; ++n) {
            auto &run = mesh->runs->runs[n];
            if (buffer == run.vertices || buffer == run.copies_source) {
                return true;
            }
        }
    }
    return false;
}

bool belongs_to_player(D3DResource *buffer)
{
    assert(units[0].model);
    return belongs_to_model(*units[0].model, buffer);
}

void check_image_reuse()
{
    // Synthetic 1x1 P8 resource. Reuse the same header, pixels and palette
    // addresses while earlier submissions still own their decoded images.
    ngb::SourceImages pool;
    std::array<uint32_t, 5> header{0, 0, 0, 0x10b20, 0};
    std::array<uint32_t, 2> palette{0xff110000, 0xff330000};
    std::byte pixel{};
    ngb::content::XprResource page{
        ngb::content::ResourceKind::texture,
        {std::as_bytes(std::span(header)), "texture"},
        {{&pixel, 1}, "texels"}};
    const auto colors = std::as_bytes(std::span(palette));
    auto first = pool.resolve(page, colors);
    pool.end_frame();
    assert(first == pool.resolve(page, colors));
    palette[0] = 0xff220000;
    auto second = pool.resolve(page, colors);
    pixel = std::byte{1};
    auto third = pool.resolve(page, colors);
    header[3] = 0x11920; // A8 with identical pixel data
    auto fourth = pool.resolve(page, colors);
    assert(first->rgba[0] == 0x11 && second->rgba[0] == 0x22 &&
           third->rgba[0] == 0x33 && fourth->rgba[3] == 1);
    assert(first->version.revision == 1 && fourth->version.revision == 4);
    pool.end_frame();
    pool.end_frame();
    assert(fourth != pool.resolve(page, colors));
}

void check_image_surface()
{
    // Synthetic. A surface with its own pixels must reach all of them through
    // Data, and its release must free them.
    constexpr unsigned width = 64, height = 32, bytes = width * height * 4;
    auto *surface = image_surface_create(width, height, D3DFMT_LIN_D24S8);
    assert(surface);
    const auto data = surface->Data;
    std::memset(ngb::graphics_data(surface, data, bytes), 0x5a, bytes);
    assert(!D3DResource_Release(surface));
    // The allocator only compares the old pointer with those it still holds.
    bool freed = false;
    try {
        ngb::graphics_data(surface, data, bytes);
    } catch (const std::out_of_range &) {
        freed = true;
    }
    assert(freed);
}

namespace
{
class Pictures : public PictureWatch
{
    void start() override
    {
        if (!current) {
            current.emplace(unsigned(display_tick)).streaming = true;
        }
        ++display_tick;
    }
    void clear(unsigned argb) override
    {
        current->clear = argb;
        current->copies.clear(argb);
    }
    void commands(const volatile unsigned *at,
                  const volatile unsigned *end) override
    {
        current->copies.commands(at, end);
    }
    void strip(std::span<const uint16_t> indices, StripUse use) override
    {
        auto &c = *current;
        c.copies.strip(indices, use);
        switch (use) {
        case StripUse::caster:
            ++c.casters;
            break;
        case StripUse::elsewhere:
            ++c.other;
            break;
        case StripUse::receiver:
            ++c.receivers;
            ++c.strips;
            break;
        case StripUse::colored:
            ++c.strips;
            break;
        case StripUse::program:
            ++c.programs;
            break;
        case StripUse::counted:
            assert(visibility_test_open());
            ++c.tests;
            break;
        case StripUse::unseen:
            c.unasked += !visibility_test_open();
            break;
        case StripUse::joined:
            note_player(c);
            ++c.strips;
            break;
        }
    }
    static void note_player(Capture &c)
    {
        if (c.streaming || c.screen ||
            !belongs_to_player(vertex_streams[0].buffer)) {
            return;
        }
        const auto *device = D3D__pDevice;
        assert(!std::memcmp(&device->transforms[D3DTS_VIEW],
                            &camera_matrices.view, sizeof(D3DMATRIX)));
        assert(!std::memcmp(&device->transforms[D3DTS_PROJECTION],
                            &camera_matrices.projection, sizeof(D3DMATRIX)));
        c.subject.push_back(c.draws());
        const auto &projection = device->transforms[D3DTS_PROJECTION];
        c.shape = projection._22 / projection._11;
    }
    void movie() override
    {
        if (current->screen) {
            current->subject.push_back(current->draws());
        }
        current->copies.movie();
        current->movie = true;
        ++current->quads;
    }
    void quad(std::span<const std::byte> data, unsigned stride) override
    {
        const auto *device = D3D__pDevice;
        current->copies.screen_quad(data, stride);
        if (current->screen && device->textures[0]) {
            current->subject.push_back(current->draws());
        }
        ++current->quads;
        current->panels += !device->textures[0];
    }
    void lines(std::span<const std::byte> data, unsigned stride) override
    {
        current->copies.screen_lines(data, stride);
        ++current->shapes;
    }
    void shape(unsigned type, std::span<const std::byte> data,
               unsigned stride) override
    {
        current->copies.shape(type, data, stride);
        ++current->shapes;
    }
    void held_shape(unsigned type, std::span<const std::byte> data,
                    unsigned stride) override
    {
        current->copies.held_shape(type, data, stride);
    }
    void copied(std::span<const std::byte> data, unsigned stride) override
    {
        current->copies.screen_copy(data, stride);
    }
    void left_out() override
    {
        ++current->effects;
    }
    void addition(const ngb::frame::Geometry &mesh, bool in_copy) override
    {
        FrameCopies::leave_out(mesh);
        if (!in_copy) {
            current->additions.push_back(current->draws());
        }
    }
    void finish(const ngb::SourceFrame &from,
                const ngb::frame::Frame &frame) override
    {
        current->copies.finish(frame);
        current->depth_images = from.depth_images();
        current->untranslated = untranslated(from);
        current->skipped = from.skipped();
    }
    void forget() override
    {
        FrameCopies::forget();
    }
} pictures;
} // namespace

PictureWatch *watch_pictures()
{
    return &pictures;
}

void picture_begin(unsigned turn)
{
    assert(!current);
    current.emplace(turn);
    picture_start();
}

void picture_screen(const char *label, unsigned turn)
{
    assert(!current);
    current.emplace(turn).screen = label;
    picture_start();
}

// Each name with its number of draws, or none.
static std::string names(const std::map<std::string_view, unsigned> &counts)
{
    std::string text;
    for (const auto &[name, draws] : counts) {
        text += " " + std::string(name) + " " + std::to_string(draws);
    }
    return text.empty() ? " none" : text;
}

void take_picture(std::shared_ptr<const ngb::frame::Frame> picture)
{
    if (!pictures_enabled()) {
        finished = std::move(picture);
        return;
    }
    auto &c = *current;
    const auto &frame = *picture;
    assert(frame.draws().size() == c.draws());
    if (draw_pictures && !presentation_window) {
        draw_picture(frame, NGB_SHADER_DIRECTORY);
    }
    auto passes = shadow_passes(c, frame);
    if (c.streaming) {
        // Every reason once, at its first draw. check_pictures.py knows them.
        // It also asks whether the two of an empty shadow buffer come together,
        // so these are named on each turn.
        static thread_local std::set<std::string_view> named;
        for (const auto &[name, draws] : c.untranslated) {
            if (named.insert(name).second || name == "D3DTS_PROJECTION" ||
                name == "RECEIVER_CONSTANT_TEXELS") {
                std::fprintf(stderr, "lost\tturn=%u\tdraws=%u\tname=%.*s\n",
                             c.turn, draws, int(name.size()), name.data());
            }
        }
        if (c.turn % 300 == 0) {
            std::fprintf(
                stderr,
                "picture\tturn=%u\tstrips=%u\treceivers=%u\tquads=%u\t"
                "shapes=%u\tcasters=%u\tshadow_buffers=%zu\toffscreen=%u\t"
                "programmable=%u\tinline=%u\tunseen=%u\tunasked=%u\t"
                "not_drawn=%s\n",
                c.turn, c.strips, c.receivers, c.quads, c.shapes, c.casters,
                passes.size(), c.other, c.programs, c.effects, c.skipped,
                c.unasked, names(c.untranslated).c_str());
        }
        if (presentation_window) {
            presentation_window->submit(std::move(picture), display_tick);
        } else {
            latest = std::move(picture);
            shadows = std::move(passes);
            latest_added = std::move(c.additions);
        }
        current.reset();
        return;
    }
    // The preview also has frames from before the game starts its draw task. No
    // clear begins those, and nothing is drawn in them.
    assert(c.clear && !c.subject.empty());
    if (!c.screen) {
        assert(c.panels && c.quads > c.panels && c.strips > c.subject.size());
    }
    std::printf(
        "Turn %u, fixed-function strips %u, measured draws %zu, strips in %zu "
        "shadow buffers %u, shadow receivers %u, separate targets %u, "
        "programmable strips left out %u\n",
        c.turn, c.strips - c.receivers, c.subject.size(), passes.size(),
        c.casters, c.receivers, c.other, c.programs);
    std::printf("Textured quads %u, panels %u, other inline submissions %u\n",
                c.quads - c.panels, c.panels, c.effects);
    // Only a glare's visibility tests draw what nobody can see.
    std::printf("Strips left out as unseen %u, cleared to %06x\n", c.skipped,
                *c.clear & 0xffffff);
    std::printf("States not drawn%s\n", names(c.untranslated).c_str());
    assert(!c.unasked);
    if (presentation_window) {
        presentation_window->submit(picture, display_tick);
        presentation_window->wait_for_display(display_tick);
    }
    // The game scales its movies when the console is set to widescreen. A texel
    // then has no pixel of its own to compare.
    const bool alone = c.movie && frame.draws().size() == 1;
    const bool movie =
        alone && !(system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN);
    assert(alone || !c.screen || std::strcmp(c.screen, "startup-movie"));
    saved.push_back({c.turn, frame, std::move(c.subject), c.screen, movie,
                     c.shape, std::move(passes)});
    current.reset();
}

const ngb::frame::Frame &latest_picture()
{
    if (!latest) {
        throw std::logic_error("no picture has been built");
    }
    return *latest;
}

const std::vector<size_t> &latest_additions()
{
    return latest_added;
}

const std::vector<ShadowPass> &latest_shadows()
{
    return shadows;
}

unsigned picture_skipped()
{
    return finished ? current->skipped : picture_under_way().skipped();
}

std::map<std::string_view, unsigned> picture_untranslated()
{
    return finished ? current->untranslated : untranslated(picture_under_way());
}

ngb::frame::Frame picture_take()
{
    assert(current && current->screen);
    auto frame = finished ? std::move(finished) : picture_finish();
    finished.reset();
    current.reset();
    return *frame;
}

static void render_saved(unsigned count = 3)
{
    assert(saved.size() == count && !current);
    if (picture_path) {
        try {
            render_pictures(saved, picture_path, NGB_SHADER_DIRECTORY);
        } catch (const std::exception &error) {
            // Models of a run cut short here are still in use, and taking
            // down their storage can abort before anything else reports this.
            std::fprintf(stderr, "Pictures: %s\n", error.what());
            throw;
        }
    }
    saved.clear();
}

void check_screen_pictures(unsigned count)
{
    render_saved(count);
}

void check_pictures()
{
    // No borrowed data can survive here. Two pool copies have been reused
    // repeatedly since the first submission.
    render_saved();
}
