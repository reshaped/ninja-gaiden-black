// frame lifetime and validation without Metal, a game session or a disc
#include "frame/frame.h"

#include <cassert>
#include <limits>
#include <stdexcept>

using namespace ngb::frame;

static void rejects(auto operation)
{
    try {
        operation();
    } catch (const std::invalid_argument &) {
        return;
    }
    assert(false);
}

static void lifetime()
{
    constexpr uint8_t red[] = {255, 0, 0, 255};
    constexpr uint8_t green[] = {0, 255, 0, 255};
    State state;
    state.primitive = Primitive::strip;
    state.texture = make_texture(1, 1, red);
    Vertex scratch[32]{};
    scratch[0].x = 1;
    scratch[26].x = 7;
    std::weak_ptr<const Image> first = state.texture;
    Builder builder;
    builder.draw(state, std::span(scratch).first(26));
    scratch[0].x = 3;
    state.world[12] = 9;
    state.texture = make_texture(1, 1, green, {}, 2);
    builder.draw(state, scratch);

    state.texture.reset();
    state.snapshot = builder.snapshot();
    builder.draw(state, scratch);
    {
        auto frame = builder.finish();
        auto draws = frame.draws();
        assert(draws.size() == 3);
        assert(draws[0].vertices.size() == 26);
        assert(draws[0].vertices[0].x == 1 && draws[1].vertices[0].x == 3);
        assert(draws[0].state.world[12] == 0 && draws[1].state.world[12] == 9);
        assert(draws[0].state.texture->rgba[0] == 255);
        assert(draws[1].state.texture->rgba[1] == 255);
        assert(draws[0].state.texture->version.revision == 1);
        assert(draws[1].state.texture->version.revision == 2);
        assert(draws[2].state.snapshot == 1 &&
               frame.boundaries()[0].draws == 2);
        assert(!first.expired());
        rejects([&] { builder.draw(state, scratch); });
    }
    assert(first.expired());
    std::weak_ptr<const Image> cancelled;
    {
        Builder abandoned;
        state.snapshot = 0;
        state.texture = make_texture(1, 1, red);
        cancelled = state.texture;
        abandoned.draw(state, scratch);
        state.texture.reset();
        assert(!cancelled.expired());
    }
    assert(cancelled.expired());
}

static void validation()
{
    rejects([] { Builder invalid(0, 10); });
    // The bytes of this one come to 0 in 64 bits, as many as it brings.
    rejects([] { make_texture(0x80000000, 0x80000000, {}); });
    rejects([] { make_texture(1, 1, {}); });
    Builder b;
    State state;
    Vertex v[4]{};
    uint32_t indices[] = {0, 2, 4};
    rejects([&] { b.draw(state, v, indices); });
    rejects([&] { b.draw(state, v); });
    indices[2] = 1;
    state.primitive = Primitive(100);
    rejects([&] { b.draw(state, v, indices); });
    state.primitive = Primitive::strip;
    state.screen = true;
    v[0].rhw = 0;
    rejects([&] { b.draw(state, v); });
    v[0].rhw = 1;
    v[2].y = std::numeric_limits<float>::quiet_NaN();
    rejects([&] { b.draw(state, v); });
    v[2].y = 1;
    State conflict = state;
    conflict.screen_filter.emplace();
    conflict.bump = true;
    conflict.stage_count = 3;
    rejects([&] { b.draw(conflict, v); });
    state.screen = false;
    b.draw(state, v);
    rejects([&] { b.clear(white); });
    assert(b.finish().draws().size() == 1);
    // Two draws can have one counter. None is higher than the draws so far.
    state.counter = 2;
    rejects([&] { b.draw(state, v); });
    state.counter = 1;
    b.draw(state, v);
    b.draw(state, v);
    state.counter = 4;
    rejects([&] { b.draw(state, v); });
    state.counter = 3;
    b.draw(state, v);
    assert(b.finish().draws().size() == 3);
}

static void submission_order()
{
    Builder b;
    State state;
    auto mesh = std::make_shared<const MeshData>(
        std::vector<Vertex>(3), std::vector<uint32_t>{0, 1, 2});
    auto submit = [&](uint8_t tag) {
        state.stencil_ref = tag;
        b.draw_mesh(state, mesh);
    };
    submit(0);
    submit(1);
    submit(2);
    b.snapshot();
    submit(3);
    b.image(std::make_shared<const Frame>(Builder{}.finish()));
    submit(4);
    auto f = b.finish();
    assert(f.boundaries().size() == 2);
    assert(f.boundaries()[0].draws == 3);
    assert(f.boundaries()[1].draws == 4);
    assert(f.draws().size() == 5);
    for (size_t i = 0; i < f.draws().size(); ++i) {
        assert(f.draws()[i].state.stencil_ref == i);
        assert(f.draws()[i].vertices.data() == mesh->vertices.data());
    }
    assert(b.finish().draws().empty());
}

static void images()
{
    Builder b(16, 12);
    State state;
    Vertex v[3]{};
    state.layer_snapshots[1] = 1;
    rejects([&] { b.draw(state, v); });
    const auto first = b.snapshot();
    assert(first == 1);
    b.draw(state, v);
    const auto token = std::make_shared<const Capture>();
    const auto nested =
        b.image(std::make_shared<const Frame>(Builder(32, 32).finish()));
    const auto last = b.kept(token);
    assert(nested == 2 && last == 3);
    auto frame = b.finish();
    auto ops = frame.boundaries();
    assert(ops.size() == 3 && ops[0].draws == 0 && ops[1].draws == 1);
    assert(ops[1].nested->width() == 32 && ops[2].retained == token);
}

// The next frame has the shape of the last one, and nothing else of it.
static void next_frame()
{
    for (auto aspect : {Aspect::wide, Aspect::standard}) {
        Builder b(16, 12);
        b.aspect(aspect);
        b.gamma({});
        b.draw({}, std::array<Vertex, 3>{});
        b.snapshot();
        const auto last = b.finish(), next = b.finish();
        assert(last.gamma() == Gamma{} && last.draws().size() == 1);
        for (const auto &frame : {&last, &next}) {
            assert(frame->width() == 16 && frame->height() == 12 &&
                   frame->aspect() == aspect);
        }
        assert(next.draws().empty() && next.boundaries().empty());
        for (size_t i = 0; i < next.gamma().size(); ++i) {
            assert(next.gamma()[i] == i);
        }
    }
}

static void depth_passes()
{
    rejects([] { Builder::depth_pass(8, 8, 2, 0); });
    rejects([] { Builder::depth_pass(0, 8, 1, 0); });
    State state;
    Vertex v[3]{};
    auto pass = Builder::depth_pass(16, 8, 0.5F, 3);
    // It has no color, and nothing it holds may come from another image.
    rejects([&] { pass.clear(white); });
    rejects([&] { pass.snapshot(); });
    rejects([&] { pass.kept(std::make_shared<const Capture>()); });
    rejects([&] {
        pass.image(std::make_shared<const Frame>(Builder(8, 8).finish()));
    });
    state.alpha_test = true;
    rejects([&] { pass.draw(state, v); });
    state.alpha_test = false;
    state.counter = 1;
    rejects([&] { pass.draw(state, v); });
    state.counter = 0;
    pass.draw(state, v);

    Builder b(32, 32);
    rejects([&] {
        b.depth_image(std::make_shared<const Frame>(Builder(8, 8).finish()));
    });
    rejects([&] { b.depth_image(std::shared_ptr<const Frame>()); });
    rejects([&] {
        b.image(std::make_shared<const Frame>(
            Builder::depth_pass(8, 8, 1, 0).finish()));
    });
    const auto color = b.snapshot();
    const auto depth =
        b.depth_image(std::make_shared<const Frame>(pass.finish()));
    assert(color == 1 && depth == 2);
    // A depth image and a color one never stand in for each other.
    auto receives = [&](uint32_t image, auto change) {
        State s;
        s.receiver.emplace(Receiver{image});
        change(s);
        b.draw(s, v);
    };
    auto plain = [](State &) {};
    state.snapshot = depth;
    rejects([&] { b.draw(state, v); });
    state.snapshot = 0;
    state.layer_snapshots[0] = depth;
    rejects([&] { b.draw(state, v); });
    for (auto image : {0U, color, depth + 1}) {
        rejects([&] { receives(image, plain); });
    }
    // Its color comes from the comparison alone.
    rejects([&] { receives(depth, [&](State &s) { s.snapshot = color; }); });
    rejects([&] { receives(depth, [](State &s) { s.stage_count = 1; }); });
    rejects([&] { receives(depth, [](State &s) { s.projector = identity; }); });
    rejects([&] { receives(depth, [](State &s) { s.fog.emplace(); }); });
    rejects([&] {
        receives(depth, [](State &s) {
            s.receiver->lit[1] = std::numeric_limits<float>::quiet_NaN();
        });
    });
    receives(depth, plain);
    // An image that reads this frame can take what the frame has, less depth.
    auto inside = [&](uint32_t number) {
        Builder inner(8, 8);
        State s;
        s.snapshot = inner.outer(number);
        inner.draw(s, v);
        auto frame = inner.finish();
        assert(frame.reads_outer());
        return frame;
    };
    auto reads = [&](uint32_t number) {
        return b.image(std::make_shared<const Frame>(inside(number)));
    };
    for (auto image : {0U, depth, depth + 1}) {
        rejects([&] { reads(image); });
    }
    const auto third = reads(color);
    assert(third == depth + 1);
    const auto frame = b.finish();
    const auto &nested = *frame.boundaries()[1].nested;
    assert(!frame.depth_only() && nested.depth_only());
    assert(nested.width() == 16 && nested.height() == 8 &&
           nested.draws().size() == 1);
    assert(nested.start().depth == 0.5F && nested.start().stencil == 3);
    // The next frame knows nothing of this one's images.
    rejects([&] { receives(depth, plain); });
    b.snapshot();
    const auto second = b.snapshot();
    assert(second == depth);
    rejects([&] { receives(second, plain); });
    state.layer_snapshots[0] = 0;
    state.snapshot = second;
    b.draw(state, v);
}

int main()
{
    depth_passes();
    lifetime();
    validation();
    submission_order();
    images();
    next_frame();
    assert((destination(Aspect::wide, 2560, 1600) ==
            Rectangle{0, 80, 2560, 1440}));
    assert((destination(Aspect::standard, 2560, 1600) ==
            Rectangle{213, 0, 2133, 1600}));
    assert((destination(Aspect::wide, 0, 100) == Rectangle{}));
}
