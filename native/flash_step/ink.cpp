#include "ink.h"
#include "flash_step.h"
#include "numbers.h"
#include "sen.h"
#include "strokes.h"
#include "app/picture.h"
#include "camera/view.h"
#include "character/move.h"
#include "kept_shape.h"
#include "math/matrix.h"
#include "math/transform.h"
#include "render/draw_queue.h"
#include "render/frame_task.h"
#include "render/graphics.h"
#include "system/task.h"
#include "unit/unit.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace ngb::flash
{
namespace
{
// A picture of a moment, like the game's own after-images. He moves on and his
// points with him.
struct Stood {
    std::array<Point, UNIT_PARTS> joints;
    size_t count = 0;
    Point feet{};
    bool in_air = false;
};
thread_local Stood left, came;
// Of this turn, and its mesh once a picture asks for it.
thread_local std::optional<Burst> ink;
thread_local frame::Geometry mesh;

Stood stands()
{
    const auto &player = units[0];
    Stood now{};
    for (int i = 0; i < UNIT_PARTS; ++i) {
        if (player.part_used[i]) {
            const auto &p = player.points[i];
            now.joints[now.count++] = {p.x, p.y, p.z};
        }
    }
    const auto &at = player.positions[0];
    now.feet = {at.x, at.y, at.z};
    now.in_air = player.move_class != MOVE_CLASS_GROUND;
    // In a jump his origin is near his middle. A bent knee must not lift
    // the whole burst above him.
    if (now.in_air) {
        now.feet[1] -= burst_half_height;
    }
    return now;
}

// A menu holds the task that queues the world, and has a picture of its own.
bool world_is_queued()
{
    return std::any_of(std::begin(tasks), std::end(tasks), [](auto &task) {
        return task.function == frame_task &&
               (task.flags & (TASK_ALIVE | TASK_HELD)) == TASK_ALIVE;
    });
}

std::optional<Burst> burst(Phase phase, int age)
{
    if (phase == Phase::gone && age < leave_ink_steps) {
        return Burst{false, left.in_air, age, left.feet,
                     std::span(left.joints).first(left.count)};
    }
    if (phase == Phase::back && age < shown_at + back_ink_steps) {
        return Burst{true, came.in_air, age - shown_at, came.feet, {}};
    }
    return {};
}

void draw()
{
    if (!ink || !picture_started()) {
        return;
    }
    const auto &view = camera_matrices.view;
    const auto &projection = camera_matrices.projection;
    if (!mesh) {
        mesh = burst_mesh(*ink, {std::to_array(view.m), projection._22,
                                 present_parameters.BackBufferHeight});
    }
    if (!mesh) {
        return;
    }
    Matrix clip;
    matrix_product(&clip, &view, &projection);
    frame::State state;
    state.view_projection = std::to_array(clip.m);
    state.blend = frame::Blend::alpha;
    state.depth_write = false;
    picture_addition(state, mesh);
}
} // namespace

void ink_meter(const QuadVertex *cap, int steps, bool active)
{
    const float alpha = float(cap[0].color >> 24) / 255;
    if (!picture_started() || !alpha) {
        return;
    }
    // The strip runs 22 pixels below the top of the border sprite. Undo
    // the game's half pixel shift and line the fine strokes up with pixels.
    const float x = std::round(cap[1].x + .5F - KeptShape::shown(4));
    const float y = std::round(cap[0].y + .5F) + 22 - 12;
    const float width = KeptShape::shown(40);
    // A little light travels up the strokes. Only a step turns them white.
    const float t = float(steps) * .052F;
    const float pulse = active ? 1 - float(steps) / leaves_again_at : 0;
    auto light = [&](float phase) -> frame::Color {
        const float glow = .94F + .031F * std::sin(t + phase) +
                           .014F * std::sin(t * 2.7F - phase);
        const float blue = alpha * (glow + .1F * pulse);
        return {blue * (.74F + .53F * pulse), blue * (.95F + .12F * pulse),
                blue, alpha};
    };
    std::vector<frame::Vertex> vertices{
        {x, y, 0, 0, 0, light(0)},
        {x + width, y, 0, 1, 0, light(.8F)},
        {x, y + 24, 0, 0, 1, light(2)},
        {x + width, y + 24, 0, 1, 1, light(2.8F)}};
    static const auto mark = sen_texture();
    frame::State state;
    state.screen = true;
    state.depth_test = state.depth_write = false;
    state.filter = frame::Filter::linear;
    state.stages[0].mips = frame::MipFilter::linear;
    state.texture = mark;
    state.blend = frame::Blend::premultiplied;
    picture_addition(state, std::make_shared<frame::MeshData>(
                                std::move(vertices),
                                std::vector<uint32_t>{0, 1, 2, 2, 1, 3}));
}

void ink_leave()
{
    left = stands();
}

void ink_return()
{
    came = stands();
}

void ink_queue(Phase phase, int age)
{
    mesh = nullptr;
    ink = burst(phase, age);
    // At 30 pictures a second the first step's queue is run for nobody.
    if (!ink || steps_left().count || !world_is_queued()) {
        return;
    }
    const auto middle = burst_middle(*ink);
    const Vector ball{middle[0], middle[1], middle[2], burst_reach};
    if (!camera_sphere_visible(&ball)) {
        return;
    }
    Vector seen;
    matrix_transform_point(&camera_matrices.view, &seen.x, &ball.x);
    DrawItem item{};
    item.function = DRAW_CALLBACK(draw);
    item.key.depth = seen.z;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FAR_FIRST);
    // The trail of a blade shows the small copy of the screen, and would have a
    // hole in the ink. The game puts its large effects in there too.
    draw_queue_add(DRAW_GROUP_BUFFER, &item, DRAW_FAR_FIRST);
}
} // namespace ngb::flash
