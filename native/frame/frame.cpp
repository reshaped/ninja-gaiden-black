// capture only the submitted vertices. never refer back to game pools
#include "frame/frame.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace ngb::frame
{

static void require(bool valid, const char *reason)
{
    if (!valid) {
        throw std::invalid_argument(reason);
    }
}

static void check_extent(uint32_t width, uint32_t height)
{
    require(width && height && width <= 16384 && height <= 16384,
            "invalid frame image dimensions");
}

static void check_image(uint32_t width, uint32_t height, size_t bytes)
{
    check_extent(width, height);
    require(bytes == size_t(width) * height * 4, "invalid RGBA image extent");
}

static void validate(const Image &image)
{
    auto w = image.width;
    auto h = image.height;
    check_image(w, h, image.rgba.size());
    for (const auto &level : image.mips) {
        require(w > 1 || h > 1, "too many mip levels");
        w = std::max(1U, w / 2);
        h = std::max(1U, h / 2);
        check_image(w, h, level.size());
    }
}

Texture make_texture(uint32_t width, uint32_t height,
                     std::span<const uint8_t> rgba,
                     std::vector<std::vector<uint8_t>> mips, uint64_t revision)
{
    check_image(width, height, rgba.size());
    return std::make_shared<const Image>(
        ImageVersion{revision}, width, height,
        std::vector<uint8_t>(rgba.begin(), rgba.end()), std::move(mips));
}

static bool finite(const auto &values)
{
    return std::all_of(values.begin(), values.end(),
                       [](float x) { return std::isfinite(x); });
}

Builder::Builder(uint32_t width, uint32_t height) : frame_(width, height)
{
    check_extent(width, height);
}

Builder Builder::depth_pass(uint32_t width, uint32_t height, float depth,
                            uint8_t stencil)
{
    require(depth >= 0 && depth <= 1, "invalid clear depth");
    Builder out(width, height);
    out.frame_.start_ = {{}, depth, stencil};
    return out;
}

void Builder::need_color() const
{
    require(!frame_.depth_only(), "depth pass with more than draws");
}

void Builder::clear(Color color)
{
    need_color();
    require(frame_.draws_.empty() && frame_.boundaries_.empty(),
            "initial clear after frame operations");
    require(finite(color), "nonfinite clear color");
    frame_.start_.color = color;
}

void Builder::gamma(const Gamma &ramp)
{
    frame_.gamma_ = ramp;
}

void Builder::aspect(Aspect aspect)
{
    require(aspect == Aspect::wide || aspect == Aspect::standard,
            "invalid display aspect");
    frame_.aspect_ = aspect;
}

MeshData::MeshData(std::vector<Vertex> v, std::vector<uint32_t> i)
    : vertices(std::move(v)), indices(std::move(i))
{
    for (auto index : indices) {
        require(index < vertices.size(), "index outside vertex run");
    }
    for (const auto &v : vertices) {
        if (!finite(std::array{v.x, v.y, v.z, v.u, v.v, v.nx, v.ny, v.nz, v.rhw,
                               v.mask_u, v.mask_v}) ||
            !finite(v.color) || !finite(v.specular) || !finite(v.extra_uv)) {
            throw BadNumber("nonfinite vertex");
        }
        screen_ready_ &= v.rhw > 0;
    }
}

void Counts::answer(std::vector<uint64_t> samples)
{
    if (!known_.load(std::memory_order_relaxed)) {
        samples_ = std::move(samples);
        known_.store(true, std::memory_order_release);
    }
}

void Builder::count()
{
    need_color();
    frame_.counts_ = std::make_shared<Counts>();
}

void Builder::draw(const State &state, std::span<const Vertex> vertices,
                   std::span<const uint32_t> indices)
{
    draw_mesh(state,
              std::make_shared<const MeshData>(
                  std::vector<Vertex>(vertices.begin(), vertices.end()),
                  std::vector<uint32_t>(indices.begin(), indices.end())));
}

void Builder::draw_mesh(const State &state, Geometry geometry)
{
    require(bool(geometry), "no geometry");
    if (state.screen && !geometry->screen_ready()) {
        throw BadNumber("screen vertex behind the eye");
    }
    if (!finite(state.world) || !finite(state.view_projection) ||
        !finite(
            std::array{state.depth_offset.steps, state.depth_offset.slopes}) ||
        (state.projector && !finite(*state.projector)) ||
        (state.bend && !finite(state.bend->matrix)) ||
        (state.fog && !finite(std::array{state.fog->start, state.fog->end,
                                         state.fog->density}))) {
        throw BadNumber("nonfinite number in the state of a draw");
    }
    require(state.primitive == Primitive::triangles ||
                state.primitive == Primitive::strip,
            "invalid primitive");
    require(
        state.blend >= Blend::opaque && state.blend < Blend::count &&
            state.blend_operation >= BlendOperation::add &&
            state.blend_operation < BlendOperation::count &&
            state.filter >= Filter::nearest && state.filter <= Filter::linear &&
            state.address >= Address::clamp && state.address <= Address::mirror,
        "invalid draw state");
    require(!frame_.depth_only() || !state.alpha_test,
            "depth pass that reads an image");
    require(!state.counter || (!frame_.depth_only() &&
                               state.counter <= frame_.draws_.size() + 1),
            "invalid counter");
    auto is_depth = [&](uint32_t id) {
        return std::ranges::binary_search(depth_images_, id);
    };
    require(!state.snapshot || (!state.texture &&
                                state.snapshot <= frame_.boundaries_.size() &&
                                !is_depth(state.snapshot)),
            "invalid texture snapshot");
    if (state.receiver) {
        const auto &r = *state.receiver;
        require(is_depth(r.depth_image) && !state.texture && !state.snapshot &&
                    !state.stage_count && !state.projector && !state.bump &&
                    !state.fog && finite(r.level) && finite(r.shaded) &&
                    finite(r.lit),
                "invalid shadow receiver");
    }
    if (state.screen_filter) {
        require(state.screen && !state.receiver && !state.fog && !state.bump &&
                    !state.projector && finite(state.screen_filter->numbers),
                "invalid screen filter");
    }
    if (state.texture) {
        validate(*state.texture);
    }
    require(state.cull >= Cull::none && state.cull <= Cull::clockwise &&
                state.stencil >= Stencil::keep &&
                state.stencil < Stencil::count,
            "invalid face or stencil mode");
    require(state.stage_count <= state.stages.size() && finite(state.factor) &&
                finite(state.blend_color) &&
                (!state.bump || state.stage_count == 3),
            "invalid fixed-function stages");
    for (size_t i = 0; i < state.stage_count; ++i) {
        const auto &stage = state.stages[i];
        require(stage.rgb >= Combine::current &&
                    stage.rgb <= Combine::current_4x &&
                    stage.alpha >= Combine::current &&
                    stage.alpha <= Combine::current_4x &&
                    std::isfinite(stage.lod_bias),
                "invalid fixed-function operation");
    }
    for (size_t i = 0; i < state.layers.size(); ++i) {
        const auto &layer = state.layers[i];
        auto snapshot = state.layer_snapshots[i];
        require(!snapshot || (!layer && snapshot <= frame_.boundaries_.size() &&
                              !is_depth(snapshot)),
                "invalid layer snapshot");
        if (layer) {
            validate(*layer);
        }
    }
    if (state.bend) {
        require(!state.screen && !state.bump && !state.receiver &&
                    !state.projector && !state.screen_filter &&
                    state.layers.back() && state.stage_count &&
                    state.stage_count < 4 &&
                    std::isfinite(state.stages.back().lod_bias),
                "invalid map of slopes");
        if (const auto &mirror = state.bend->mirror) {
            require(state.stage_count == 3 &&
                        (state.layers[0] || state.layer_snapshots[0]) &&
                        (state.layers[1] || state.layer_snapshots[1]) &&
                        finite(mirror->seen) && finite(mirror->share),
                    "invalid mirror under a map of slopes");
        }
    }
    require(!state.divided ||
                (!state.screen && !state.bump && !state.bend &&
                 !state.receiver && !state.projector && !state.screen_filter &&
                 state.stage_count && state.stage_count < 3),
            "invalid divided coordinates");
    if (state.fog) {
        const auto &fog = *state.fog;
        require(finite(fog.color) && fog.mode >= 0 && fog.mode <= 3 &&
                    (fog.mode != 3 || fog.end != fog.start),
                "invalid fog parameters");
    }
    require(!state.projector || !state.screen,
            "projective texture transform on the screen");

    std::span vertices(geometry->vertices);
    std::span indices(geometry->indices);
    size_t count = indices.empty() ? vertices.size() : indices.size();
    require(count >= 3 && count <= UINT32_MAX &&
                vertices.size() <= UINT32_MAX &&
                (state.primitive == Primitive::strip || count % 3 == 0),
            "invalid triangle count");
    require(frame_.draws_.size() < UINT32_MAX, "too many draws");
    frame_.draws_.push_back({state, std::move(geometry), vertices, indices});
}

uint32_t Builder::capture(Boundary operation)
{
    need_color();
    require(frame_.boundaries_.size() < UINT32_MAX, "too many snapshots");
    operation.draws = uint32_t(frame_.draws_.size());
    frame_.boundaries_.push_back(std::move(operation));
    return uint32_t(frame_.boundaries_.size());
}

uint32_t Builder::snapshot()
{
    return capture({Boundary::Action::snapshot, 0});
}

bool Frame::reads_outer() const
{
    return std::ranges::any_of(boundaries_, [](const Boundary &b) {
        return b.action == Boundary::Action::outer;
    });
}

uint32_t Builder::outer(uint32_t number)
{
    require(number, "missing image of the frame around");
    Boundary op{Boundary::Action::outer, 0};
    op.outer = number;
    return capture(std::move(op));
}

std::shared_ptr<const Capture> Builder::keep(uint32_t image)
{
    require(image && image <= frame_.boundaries_.size() &&
                !std::ranges::binary_search(depth_images_, image),
            "invalid image to keep");
    return frame_.kept_.emplace_back(image, std::make_shared<const Capture>())
        .token;
}

uint32_t Builder::kept(std::shared_ptr<const Capture> token)
{
    require(bool(token), "missing capture identity");
    Boundary op{Boundary::Action::read, 0};
    op.retained = std::move(token);
    return capture(std::move(op));
}

uint32_t Builder::image(std::shared_ptr<const Frame> picture)
{
    require(picture && !picture->depth_only(), "image without a picture");
    for (const auto &b : picture->boundaries_) {
        require(b.action != Boundary::Action::outer ||
                    (b.outer <= frame_.boundaries_.size() &&
                     !std::ranges::binary_search(depth_images_, b.outer)),
                "invalid image of the frame around");
    }
    const unsigned levels = picture->nesting_ + 1;
    require(levels <= nesting_limit, "target nesting limit exceeded");
    const auto id = capture({Boundary::Action::render, 0, std::move(picture)});
    frame_.nesting_ = std::max(frame_.nesting_, levels);
    return id;
}

uint32_t Builder::depth_image(std::shared_ptr<const Frame> pass)
{
    require(pass && pass->depth_only(), "depth image from a picture");
    const auto id = capture({Boundary::Action::render, 0, std::move(pass)});
    frame_.nesting_ = std::max(frame_.nesting_, 1U);
    depth_images_.push_back(id);
    return id;
}

Frame Builder::finish()
{
    Frame next(frame_.width_, frame_.height_);
    next.aspect_ = frame_.aspect_;
    if (frame_.depth_only()) {
        next.start_ = frame_.start_;
    }
    depth_images_.clear();
    return std::exchange(frame_, std::move(next));
}

Rectangle destination(Aspect aspect, uint32_t width, uint32_t height)
{
    if (!width || !height) {
        return {};
    }
    uint64_t w = aspect == Aspect::wide ? 16 : 4;
    uint64_t h = aspect == Aspect::wide ? 9 : 3;
    uint32_t x = width;
    uint32_t y = height;
    if (width * h > height * w) {
        x = static_cast<uint32_t>((height * w + h / 2) / h);
    } else {
        y = std::max(1U, static_cast<uint32_t>((width * h + w / 2) / w));
    }
    return {(width - x) / 2, (height - y) / 2, x, y};
}

} // namespace ngb::frame
