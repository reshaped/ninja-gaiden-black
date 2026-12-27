// Take one placed glare through its own step, draw_task and the device. The
// fixture chooses the camera, the pixel counts and when the chip catches up.
#include "disc_input.h"
#include "disc_picture.h"
#include "held_tasks.h"
#include "source_frame.h"
#include "app/draws.h"
#include "camera/view.h"
#include "d3d8/device.h"
#include "game/play.h"
#include "render/state_cache.h"
#include "render/draw_queue.h"
#include "render/vertex.h"
#include "stage/piece.h"
#include "stage/piece/glare.h"
#include "stage/stage.h"
#include "system/main.h"
#include "system/task.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>

extern unsigned glare_reports_passed[GLARE_REPORTS];
extern unsigned glare_report_values[GLARE_REPORTS];
extern GlareBounds glare_default_bounds;
extern void begin_draw_frame();
extern void frame_game_begin();
extern "C" int ngb_game_rand();
extern "C" void ngb_game_srand(unsigned seed);

namespace
{
constexpr unsigned seed = 0x57;
std::array<unsigned, GLARE_REPORTS> counts;

// Stand a wall right in front of the camera, from the left edge of the screen
// up to a column.
float wall_end;
void draw_wall(DrawArgument)
{
    constexpr std::pair<int, unsigned> wall[] = {
        {D3DRS_ZENABLE, D3DZB_TRUE},    {D3DRS_ZWRITEENABLE, 1},
        {D3DRS_STENCILENABLE, 0},       {D3DRS_ALPHABLENDENABLE, 0},
        {D3DRS_CULLMODE, D3DCULL_NONE}, {D3DRS_FOGENABLE, 0}};
    std::array<unsigned, std::size(wall)> kept;
    for (size_t i = 0; i < kept.size(); ++i) {
        kept[i] = state_cache.render_states[wall[i].first];
        render_state_set_cached(wall[i].first, wall[i].second);
    }
    for (int stage = 0; stage < D3DTSS_MAXSTAGES; ++stage) {
        texture_set_cached(stage, nullptr);
    }
    vertex_shader_set_cached(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    const ScreenColorVertex corners[] = {{{0, 0, 0, 1}, 0xff808080},
                                         {{wall_end, 0, 0, 1}, 0xff808080},
                                         {{0, 480, 0, 1}, 0xff808080},
                                         {{wall_end, 480, 0, 1}, 0xff808080}};
    D3DDevice_DrawVerticesUP(D3DPT_TRIANGLESTRIP, 4, corners, sizeof *corners);
    for (size_t i = 0; i < kept.size(); ++i) {
        render_state_set_cached(wall[i].first, kept[i]);
    }
}

struct Light {
    Stage &stage;
    int stage_index, index;
    const Glare &glare = *stage.pieces[index].glare;
    unsigned before = glare.reports[0], after = glare.reports[1];

    // Stand in front of the piece, with the light in the middle of the view.
    void step() const
    {
        ++system_state.frame_count;
        frame_game_begin();
        camera.position = camera.target = stage.pieces[index].position;
        camera.position.z += 10;
        camera.angle_x = camera.angle_y = 0;
        matrix_look_at(&camera_matrices.view, &camera.position, &camera.target,
                       0);
        camera_projection_update();
        view_set_cached(&camera_matrices.view);
        piece_glare_step(&stage, stage_index, index);
    }

    // Have draw_task run what the step queued. Return the strips it submits.
    unsigned draw() const
    {
        const auto strips = submitted_strips();
        const OnlyTasks drawing{DRAW_TASK};
        ngb_game_srand(seed);
        tasks_run();
        assert(D3D__RenderState[D3DRS_COLORWRITEENABLE] ==
               D3DCOLORWRITEENABLE_ALL);
        return submitted_strips() - strips;
    }

    // Draw the same turn into a picture, as a window does. Return its draws
    // that show and the ones that it only counts.
    std::pair<size_t, unsigned> picture() const
    {
        picture_screen("glare", 0);
        draw();
        const auto skipped = picture_skipped();
        const auto taken = picture_take();
        const auto draws = taken.draws();
        const auto counted = std::ranges::count_if(
            draws, [](const auto &draw) { return draw.state.counter; });
        assert(counted == skipped);
        return {draws.size() - counted, skipped};
    }

    // Let the chip finish everything before end with these two counts.
    void answer(unsigned first, unsigned second,
                const volatile unsigned *end = D3D__pDevice->put) const
    {
        counts[before] = first;
        counts[after] = second;
        finish_device_commands(end);
        for (auto report : {before, after}) {
            assert(!unwritten(report) && glare_reports_passed[report] == 1);
        }
    }

    // Play a turn as a session does, with a wall between the two tests. The
    // renderer draws the picture only after the game has had its answers.
    std::pair<unsigned, unsigned> turn(float wall, bool lit = true) const
    {
        if (lit) {
            step();
        }
        wall_end = wall;
        DrawItem item{};
        item.function = draw_wall;
        draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_NEAR_FIRST);
        picture_screen("light", 0);
        draw();
        begin_device_frame();
        draw_picture(picture_take(), NGB_SHADER_DIRECTORY);
        return {written(before).value, written(after).value};
    }

    const VisibilityReport &written(unsigned report) const
    {
        const auto *page = D3D__pDevice->reports[report / VISIBILITY_PAGE];
        return page[report % VISIBILITY_PAGE];
    }
    bool unwritten(unsigned report) const
    {
        return written(report).status == REPORT_UNWRITTEN;
    }

    bool holds(unsigned passed, unsigned first, unsigned second) const
    {
        return glare_reports_passed[before] == passed &&
               glare_reports_passed[after] == passed &&
               glare_report_values[before] == first &&
               glare_report_values[after] == second;
    }

    // The alpha that the last flare of a paused world fades by.
    int last_alpha(float shown) const
    {
        auto *flare = glare.flares;
        while (flare[1].mesh != FLARE_END) {
            ++flare;
        }
        const auto &bounds =
            glare.bounds ? *glare.bounds : glare_default_bounds;
        const float most = bounds.most < 1 ? bounds.most : 1;
        return int((flare->alpha - flare->spread / 2) * most * shown * 255);
    }
};

// Count the numbers the flares took from the sequence that play shares.
unsigned random_used()
{
    const int next = ngb_game_rand();
    ngb_game_srand(seed);
    unsigned used = 0;
    while (ngb_game_rand() != next) {
        assert(++used < 100);
    }
    return used;
}
} // namespace

// Have a renderer count, as in a session. Each answer is the one of the picture
// five turns before.
static void check_counted(const Light &light, Glare &glare)
{
    using Answer = std::pair<unsigned, unsigned>;
    constexpr Answer unobstructed{1, 1}, unknown{1, 0};
    constexpr float none = 0, half = 360, all = 720;
    begin_device_frame();
    for (int i = 0; i < 5; ++i) {
        assert(light.turn(none) == unobstructed);
    }
    const auto open = light.turn(half);
    assert(open.first > 1 && open.second == open.first);
    assert(light.turn(all) == open);
    // Then once without the mesh and once without the light.
    const float scale = std::exchange(glare.scale, 0.0F);
    assert(light.turn(none) == open);
    glare.scale = scale;
    light.turn(none, false);
    assert(light.turn(none) == open);

    const auto [whole, cut] = light.turn(none);
    assert(whole == open.first && std::abs(2.0 * cut / whole - 1) < .25);
    assert(light.turn(none) == Answer(whole, 0));
    // The game takes its random numbers where the light is out of the picture
    // too, and no flare shows before the first count of a light.
    assert(light.turn(none) == unknown);
    assert(light.turn(none) == unknown);
    assert(light.turn(none) == open);
    // Nobody counts in a turn without a picture, and the next ones start over.
    light.step();
    light.draw();
    begin_device_frame();
    assert(light.written(light.after).value == 1);
    assert(light.turn(none) == unobstructed);
    std::printf("Five turns later the renderer has counted %u samples of the "
                "light, and %u of them beside a wall\n",
                whole, cut);
}

void check_glare(Stage &stage, int stage_index, int index)
{
    const Light light{stage, stage_index, index};
    auto *device = D3D__pDevice;
    const auto prescribed = visible_pixels;
    const auto paused = world_paused;
    visible_pixels = [](unsigned report) { return counts[report]; };
    world_paused = 0;
    unsigned flares = 0;
    while (light.glare.flares[flares].mesh != FLARE_END) {
        ++flares;
    }
    assert(flares && light.before != light.after);

    // The chip has read nothing. Both tests are out and no flare shows.
    begin_draw_frame();
    light.step();
    const auto tests = light.draw();
    assert(tests && tests % 2 == 0 && !random_used());
    assert(light.holds(0, 0, 0) && light.unwritten(light.before) &&
           light.unwritten(light.after));

    // The chip passes the first pair after the second is queued. Ending that
    // pair takes both reports back. The first read asks for a fence, and
    // neither count reaches the game.
    const volatile unsigned *first = device->put;
    const auto time = device->time;
    light.step();
    light.answer(100, 100, first);
    assert(light.draw() == tests && !random_used());
    assert(light.holds(1, 0, 0) && light.unwritten(light.before) &&
           light.unwritten(light.after));
    assert(device->time == time + TIME_PER_FENCE);

    // The reads are tried again. Neither test may go out in the meantime.
    light.step();
    assert(!light.draw() && !random_used() && light.holds(1, 0, 0));
    assert(device->time == time + TIME_PER_FENCE);

    // An empty count is an answer. It frees the tests but shows no flare.
    light.answer(0, 0);
    light.step();
    assert(light.holds(0, 0, 0));
    assert(light.draw() == tests && !random_used());

    // A hidden light still draws from the random sequence for each flare.
    light.answer(100, 0);
    light.step();
    assert(light.holds(0, 100, 0));
    assert(light.draw() == tests && random_used() == flares);

    // The second count over the first sets the opacity of the flares.
    light.answer(100, 40);
    light.step();
    assert(light.holds(0, 100, 40));
    const auto shown = light.draw() - tests;
    assert(shown && random_used() == flares);

    world_paused = 1;
    int alpha[2];
    for (unsigned count : {40U, 100U}) {
        light.answer(100, count);
        light.step();
        assert(light.holds(0, 100, count));
        assert(light.draw() == tests + shown && !random_used());
        alpha[count == 100] = D3D__RenderState[D3DRS_TEXTUREFACTOR] >> 24;
    }
    assert(std::abs(alpha[0] - light.last_alpha((.4F - .25F) / .35F)) <= 1);
    assert(std::abs(alpha[1] - light.last_alpha(1)) <= 1);
    assert(alpha[0] < alpha[1]);

    // The tests write no pixel. A picture shows only the flares, and it counts
    // the strips of the tests and no other.
    light.answer(100, 100);
    light.step();
    const auto [drawn, skipped] = light.picture();
    assert(drawn == shown && skipped == tests);
    light.answer(0, 0);
    if (picture_device()) {
        visible_pixels = picture_samples;
        check_counted(light, *stage.pieces[index].glare);
    }
    world_paused = paused;
    visible_pixels = prescribed;
    std::printf("piece_glare_step -> %u test strips, held while pending and "
                "left out of the picture, zero count no flares, 40 of 100 -> "
                "%u strips alpha %d, 100 of 100 "
                "-> alpha %d, %u random numbers when unpaused\n",
                tests, shown, alpha[0], alpha[1], flares);
}
