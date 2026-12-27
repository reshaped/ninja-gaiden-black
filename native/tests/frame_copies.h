#pragma once
#include "source_frame.h"
#include "app/watch.h"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <deque>
#include <memory>
#include <span>
#include <vector>

// How many pictures each turn builds of the same draws, set by
// NGB_TEST_PICTURES. A test needs only one. More of them show that taking a
// picture leaves the draws, and so the game, as they were.
inline unsigned pictures_per_turn = 1;

// The further copies of a picture. Each decodes images of its own and keeps its
// own shadow buffers, and must come out like the picture itself. None gets what
// the port adds, so the rest of a picture must be as it is without.
class FrameCopies
{
    static std::deque<ngb::SourceImages> &images()
    {
        thread_local std::deque<ngb::SourceImages> pools(pictures_per_turn - 1);
        return pools;
    }
    std::deque<ngb::SourceFrame> frames;

    template <class T>
    static bool same(std::span<const T> first, std::span<const T> second)
    {
        return first.size() == second.size() &&
               (first.empty() ||
                !std::memcmp(first.data(), second.data(), first.size_bytes()));
    }
    static bool same(const ngb::frame::Texture &first,
                     const ngb::frame::Texture &second)
    {
        return !first == !second && (!first || first->rgba == second->rgba);
    }
    // The meshes of the port's own in the pictures that are still there. A
    // picture can hold the ones before it.
    static std::vector<std::weak_ptr<const ngb::frame::MeshData>> &left_out()
    {
        thread_local std::vector<std::weak_ptr<const ngb::frame::MeshData>>
            meshes;
        return meshes;
    }
    static bool is_left_out(const ngb::frame::Draw &draw)
    {
        return std::ranges::any_of(left_out(), [&](const auto &mesh) {
            return mesh.lock() == draw.geometry;
        });
    }
    // The second has every draw of the first but the port's own.
    static void check(const ngb::frame::Frame &first,
                      const ngb::frame::Frame &second)
    {
        assert(first.gamma() == second.gamma());
        std::vector<uint32_t> both{0}; // of the first draws, how many
        for (const auto &draw : first.draws()) {
            both.push_back(both.back() + !is_left_out(draw));
        }
        assert(both.back() == second.draws().size());
        for (size_t i = 0; i < first.draws().size(); ++i) {
            if (both[i] == both[i + 1]) {
                continue;
            }
            const auto &a = first.draws()[i], &b = second.draws()[both[i]];
            assert(same(a.vertices, b.vertices) && same(a.indices, b.indices));
            assert(a.state.world == b.state.world &&
                   a.state.view_projection == b.state.view_projection &&
                   a.state.blend == b.state.blend &&
                   a.state.factor == b.state.factor);
            assert(same(a.state.texture, b.state.texture));
            assert(!a.state.receiver == !b.state.receiver);
            assert(a.state.snapshot == b.state.snapshot &&
                   a.state.layer_snapshots == b.state.layer_snapshots &&
                   a.state.counter == b.state.counter);
            const auto &one = a.state.screen_filter;
            const auto &other = b.state.screen_filter;
            assert(!one == !other);
            assert(!one || (one->kind == other->kind &&
                            one->numbers == other->numbers));
        }
        // The passes that fill shadow buffers, and the copies of a screen.
        assert(first.boundaries().size() == second.boundaries().size());
        for (size_t i = 0; i < first.boundaries().size(); ++i) {
            const auto &before = first.boundaries()[i];
            const auto &after = second.boundaries()[i];
            assert(before.action == after.action &&
                   both[before.draws] == after.draws &&
                   before.outer == after.outer);
            // Each picture names what it keeps for itself.
            assert(!before.retained == !after.retained);
            const auto &a = before.nested, &b = after.nested;
            assert(!a == !b);
            if (a) {
                check(*a, *b);
            }
        }
        assert(std::ranges::equal(first.kept(), second.kept(), {},
                                  &ngb::frame::Frame::Kept::image,
                                  &ngb::frame::Frame::Kept::image));
    }

    template <class Take> void each(Take take)
    {
        for (auto &frame : frames) {
            take(frame);
        }
    }

  public:
    // The port draws this mesh into the picture and not into its copies.
    static void leave_out(const ngb::frame::Geometry &mesh)
    {
        std::erase_if(left_out(),
                      [](const auto &one) { return one.expired(); });
        left_out().push_back(mesh);
    }
    // The game goes on without a picture.
    static void forget()
    {
        for (auto &pool : images()) {
            pool.forget();
        }
    }
    FrameCopies()
    {
        for (auto &pool : images()) {
            frames.emplace_back(pool);
        }
    }
    void clear(unsigned argb)
    {
        each([&](auto &frame) { frame.clear(argb); });
    }
    void movie()
    {
        each([](auto &frame) { frame.movie(); });
    }
    void commands(const volatile unsigned *at, const volatile unsigned *end)
    {
        each([&](auto &frame) { frame.commands(at, end); });
    }
    // Give every copy the strip. Each has to put it to the same use.
    void strip(std::span<const uint16_t> indices, StripUse use)
    {
        each([&](auto &frame) {
            const bool caster = frame.depth_strip(indices);
            assert(caster == (use == StripUse::caster));
            if (caster) {
                return;
            }
            if (use == StripUse::elsewhere) {
                if (!frame.held_strip(indices).keep) {
                    frame.screen_copy({}, 0);
                }
                return;
            }
            if (use == StripUse::receiver || use == StripUse::colored ||
                use == StripUse::program) {
                const bool joined = frame.program_strip(indices);
                assert(joined == (use != StripUse::program));
            } else {
                const bool joined = frame.strip(indices);
                assert(joined == (use == StripUse::joined));
                const bool counted = !joined && frame.test_strip(indices);
                assert(counted == (use == StripUse::counted));
            }
        });
    }
    void screen_quad(std::span<const std::byte> data, unsigned stride)
    {
        each([&](auto &frame) {
            const bool joined = frame.screen_quad(data, stride);
            assert(joined);
        });
    }
    void screen_lines(std::span<const std::byte> data, unsigned stride)
    {
        each([&](auto &frame) {
            const bool joined = frame.screen_lines(data, stride);
            assert(joined);
        });
    }
    void shape(unsigned type, std::span<const std::byte> data, unsigned stride)
    {
        each([&](auto &frame) {
            const bool joined = frame.shape(type, data, stride);
            assert(joined);
        });
    }
    void held_shape(unsigned type, std::span<const std::byte> data,
                    unsigned stride)
    {
        each([&](auto &frame) {
            const auto taken = frame.held_shape(type, data, stride);
            assert(taken.joined && taken.keep);
        });
    }
    void screen_copy(std::span<const std::byte> data, unsigned stride)
    {
        each([&](auto &frame) { frame.screen_copy(data, stride); });
    }
    void finish(const ngb::frame::Frame &first)
    {
        each([&](auto &frame) { check(first, *frame.finish()); });
    }
};
