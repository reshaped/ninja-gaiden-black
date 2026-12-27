// The ink of Flash Step in the pictures of the first fight. Only the controller
// starts it. The crowded queue, the ink below the floor and the trail over the
// screen are synthetic.
#include "disc_flash_step.h"
#include "disc_input.h"
#include "disc_picture.h"
#include "app/picture.h"
#include "camera/request.h"
#include "camera/rig.h"
#include "camera/view.h"
#include "character/move.h"
#include "flash_step/flash_step.h"
#include "flash_step/numbers.h"
#include "flash_step_hooks.h"
#include "game/frame.h"
#include "game/play.h"
#include "map/play.h"
#include "render/draw_queue.h"
#include "save/saved_game.h"
#include "screen/overlay.h"
#include "unit/unit.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace
{
using flash_test::press, flash_test::step_button;
using ngb::flash::back_ink_steps;
using ngb::flash::counts;
using ngb::flash::departure;
using ngb::flash::leave_ink_steps;
using ngb::flash::Phase;
using ngb::flash::shown_at;
using ngb::frame::Frame;

// The ink is in the world. The mark on the life meter is on screen.
std::vector<size_t> ink_draws()
{
    auto draws = latest_additions();
    std::erase_if(draws, [](size_t i) {
        return latest_picture().draws()[i].state.screen;
    });
    return draws;
}

// The last picture and pose before he left.
struct Before {
    Frame picture;
    std::vector<Vector> joints;
};

std::vector<Vector> joints()
{
    std::vector<Vector> found;
    for (int i = 0; i < UNIT_PARTS; ++i) {
        if (units[0].part_used[i]) {
            found.push_back(units[0].points[i]);
        }
    }
    return found;
}

// Press until a step leaves. The turn of the press is over then.
Before leave()
{
    for (int tries = 0; tries < 32; ++tries) {
        for (int i = 0; i < 40; ++i) {
            device_step({});
        }
        const auto left = counts().left;
        assert(ink_draws().empty());
        Before before{latest_picture(), joints()};
        // A blocked direction no longer produces ink. Try another aim.
        device_step(tries ? flash_test::sample_of(flash_test::around(tries * 5),
                                                  step_button)
                          : press(step_button));
        if (counts().left != left) {
            return before;
        }
    }
    assert(!"No step left in 32 tries");
    return {latest_picture(), {}};
}

// The mark shares the border's layer and fade, including in widescreen.
ngb::frame::Color mark_light()
{
    const auto &added = latest_additions();
    assert(added.size() == ink_draws().size() + 1);
    const auto all = latest_picture().draws();
    const auto i = added.back();
    assert(i && all[i].state.screen && all[i].state.texture);
    const auto cap = all[i - 1].vertices;
    const auto mark = all[i].vertices;
    assert(all[i - 1].state.screen && cap.size() == 4 && mark.size() == 4);
    assert(std::abs(mark[0].x - cap[1].x) < 5 && mark[2].y - mark[0].y == 24);
    assert(mark[0].color[3] == cap[0].color[3]);
    return mark[0].color;
}

void check_mark()
{
    float low = 1, high = 0;
    for (int i = 0; i < 60; ++i) {
        device_step({});
        const auto color = mark_light();
        assert(color[0] < color[1] && color[1] < color[2]);
        low = (std::min)(low, color[2]);
        high = (std::max)(high, color[2]);
    }
    assert(high - low > .01F && high - low < .1F);
    const auto pixels = pixels_changed_by(latest_picture(), latest_additions(),
                                          NGB_SHADER_DIRECTORY);
    assert(pixels > 100 && pixels <= 40 * 24);
    std::printf("Flash Step mark on %zu pixels, idle blue %.3f to %.3f\n",
                pixels, low, high);
    leave();
    assert(mark_light()[0] >= 1);
    // While he's hidden, the move must finish even if the mark goes away.
    ngb::flash::turn_off();
    device_step({});
    assert(ngb::flash_step && ink_draws().size() == 1 &&
           latest_additions().size() == 1);
    ngb::flash::turn_on();
    device_step({});
    mark_light();
    flash_test::wait_until_over();
}

// The mesh that the port added to the world in the last picture.
const ngb::frame::Draw &ink()
{
    assert(ink_draws().size() == 1);
    return latest_picture().draws()[ink_draws()[0]];
}

bool inked(int age)
{
    return age < leave_ink_steps ||
           (age >= shown_at && age < shown_at + back_ink_steps);
}

// Blended over all that is opaque and under the interface, behind what stands
// nearer, and marking every joint of the pose that the last picture showed.
void check_first(const Before &before)
{
    const auto &draw = ink();
    const auto &state = draw.state;
    assert(state.blend == ngb::frame::Blend::alpha && state.depth_test &&
           !state.depth_write);
    const auto all = latest_picture().draws();
    const auto at = all.begin() + ptrdiff_t(ink_draws()[0]);
    assert(at != all.begin() && all.back().state.screen);
    assert(std::none_of(at + 1, all.end(), [](const auto &later) {
        return !later.state.screen &&
               later.state.blend == ngb::frame::Blend::opaque;
    }));
    assert(!before.joints.empty());
    for (const auto &joint : before.joints) {
        assert(std::ranges::any_of(draw.vertices, [&](const auto &v) {
            return v.color[3] > .9F * ngb::flash::ink_strength &&
                   std::hypot(v.x - joint.x, v.y - joint.y, v.z - joint.z) <
                       .001F;
        }));
    }
}

// Every mesh that is in a copy of the screen in this picture and among these.
std::vector<ngb::frame::Geometry>
copied(const Frame &picture, std::span<const ngb::frame::Geometry> meshes)
{
    std::vector<ngb::frame::Geometry> found;
    for (const auto &boundary : picture.boundaries()) {
        if (!boundary.nested) {
            continue;
        }
        for (const auto &draw : boundary.nested->draws()) {
            if (std::ranges::find(meshes, draw.geometry) != meshes.end()) {
                found.push_back(draw.geometry);
            }
        }
    }
    return found;
}

// Every picture of one step, from the last one before it. The copy of the
// screen that a blade's trail shows has the ink of its own turn and no other.
std::vector<Frame> check_step()
{
    const auto before = leave();
    check_first(before);
    std::vector<Frame> pictures{before.picture};
    std::vector<ngb::frame::Geometry> strokes;
    size_t first = 0, back = 0;
    for (int age = 0;; device_step({}), ++age) {
        assert(ink_draws().size() == inked(age));
        if (inked(age)) {
            strokes.push_back(ink().geometry);
        }
        const auto in_copy = copied(latest_picture(), strokes);
        assert(in_copy.size() == inked(age));
        assert(in_copy.empty() || in_copy[0] == strokes.back());
        pictures.push_back(latest_picture());
        if (age == 0 || age == shown_at) {
            (age ? back : first) = pixels_changed_by(
                latest_picture(), ink_draws(), NGB_SHADER_DIRECTORY);
        }
        if (departure().phase == Phase::idle) {
            assert(age == ngb::flash::leaves_again_at);
            break;
        }
    }
    std::printf("Ink on %zu pixels as he leaves and on %zu as he is back, of "
                "%zu joints\n",
                first, back, before.joints.size());
    assert(first > 1000 && back > 300);
    return pictures;
}

// What the hook does in one of the runs below, before or instead of the ink.
const ngb::FlashStepHooks *game_hooks;
template <class Run> void with_draw(void (*draw)(), Run run)
{
    game_hooks = ngb::flash_step;
    auto hooks = *game_hooks;
    hooks.draw = draw;
    ngb::flash_step = &hooks;
    run();
    ngb::flash_step = game_hooks;
}

// The pool is full before the ink comes, so the ink is dropped, and nothing of
// the game is.
void check_full_queue()
{
    leave();
    device_step({});
    const auto others = latest_picture().draws().size() - 1;
    static int filled;
    filled = 0;
    with_draw(
        [] {
            DrawItem nothing{};
            nothing.function = [](DrawArgument) {};
            while (draw_queue_node_next != std::end(draw_queue_nodes)) {
                draw_queue_add(DRAW_GROUP_FRAME, &nothing, DRAW_FAR_FIRST);
                ++filled;
            }
            // Every item with its links, and where each tree begins.
            static DrawNode nodes[DRAW_NODES];
            static DrawNode *roots[DRAW_GROUPS][DRAW_BUCKETS];
            std::memcpy(nodes, draw_queue_nodes, sizeof nodes);
            std::memcpy(roots, draw_queue_roots, sizeof roots);
            game_hooks->draw();
            assert(draw_queue_node_next == std::end(draw_queue_nodes) &&
                   !std::memcmp(nodes, draw_queue_nodes, sizeof nodes) &&
                   !std::memcmp(roots, draw_queue_roots, sizeof roots));
        },
        [] { device_step({}); });
    assert(filled && ink_draws().empty());
    std::printf("Synthetic. With %d more items in the queue the picture had "
                "%zu draws and no ink, after %zu and the ink\n",
                filled, latest_picture().draws().size(), others);
    device_step({});
    assert(ink_draws().size() == 1);
    flash_test::wait_until_over();
}

// The queue draws what is farther first. The ink's key is as far ahead of the
// eye as the ink itself.
void check_order()
{
    leave();
    static float key;
    with_draw(
        [] {
            const auto *node = draw_queue_node_next;
            game_hooks->draw();
            // The second one is for the copy of the screen.
            assert(draw_queue_node_next == node + 2);
            key = node->item.key.depth;
        },
        [] { device_step({}); });
    const auto &m = ink().state.view_projection;
    float sum = 0;
    for (const auto &v : ink().vertices) {
        sum += v.x * m[3] + v.y * m[7] + v.z * m[11] + m[15];
    }
    const float middle = sum / float(ink().vertices.size());
    std::printf("The ink is %.2f metres ahead and sorts at %.2f\n", middle,
                key);
    assert(middle > 1 && std::fabs(middle - key) < .5F);
    flash_test::wait_until_over();
}

// Synthetic. The ink of the last picture, far below the floor.
struct Sunk {
    ngb::frame::State state;
    ngb::frame::Geometry mesh;
};
Sunk sunk;

// The floor hides it there, as a wall would.
void check_hidden()
{
    leave();
    device_step({});
    auto seen = [] {
        return pixels_changed_by(latest_picture(), ink_draws(),
                                 NGB_SHADER_DIRECTORY);
    };
    size_t found[2];
    for (const float down : {0.F, 4.F}) {
        const auto &from = down ? sunk.mesh : ink().geometry;
        auto vertices = from->vertices;
        for (auto &v : vertices) {
            v.y -= down;
        }
        sunk = {ink().state, std::make_shared<const ngb::frame::MeshData>(
                                 std::move(vertices), from->indices)};
        with_draw(
            [] {
                DrawItem item{};
                item.function = [](DrawArgument) {
                    picture_addition(sunk.state, sunk.mesh);
                };
                draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FAR_FIRST);
            },
            [] { device_step({}); });
        found[down > 0] = seen();
    }
    sunk = {};
    std::printf("Synthetic. The ink shows on %zu pixels, and on %zu from 4 "
                "metres below the floor\n",
                found[0], found[1]);
    assert(found[0] > 1000 && !found[1]);
    flash_test::wait_until_over();
}

// The menu stops the world and shows none of it. The ink goes on where it was.
void check_pause()
{
    leave();
    constexpr int age = shown_at + 3;
    flash_test::wait_until(age);
    const std::vector<ngb::frame::Vertex> shown(ink().vertices.begin(),
                                                ink().vertices.end());
    XINPUT_GAMEPAD start{};
    start.wButtons = XINPUT_GAMEPAD_START;
    device_step(start);
    for (int turn = 0; turn < 70; ++turn) {
        assert(departure().age == age && latest_additions().empty());
        device_step({});
    }
    device_step(start);
    int turns = 0;
    for (; ink_draws().empty(); device_step({})) {
        assert(departure().age == age && ++turns < 120);
    }
    std::printf("Back from the menu after %d turns, at age %d\n", turns,
                departure().age);
    assert(departure().age == age && shown.size() == ink().vertices.size() &&
           !std::memcmp(shown.data(), ink().vertices.data(),
                        shown.size() * sizeof shown[0]));
    for (; departure().phase != Phase::idle; device_step({})) {
        assert(ink_draws().size() == inked(departure().age));
    }
}

// Press in a jump until a step leaves.
Before leave_jump()
{
    using flash_test::around, flash_test::sample_of;
    const auto &player = units[0];
    for (int tries = 0; tries < 24; ++tries) {
        // On his guard, and then not, or he would roll.
        for (int i = 0; i < 60 || player.move_class != MOVE_CLASS_GROUND; ++i) {
            assert(i < 300);
            device_step(sample_of({}, i < 50 ? flash_test::guard : -1));
        }
        const auto left = counts().left;
        for (int turn = 1, leaves = 15 + tries % 8; turn <= leaves; ++turn) {
            Before before{latest_picture(), joints()};
            device_step(turn == leaves
                            ? sample_of(around(tries * 5), step_button)
                        : turn <= 3 ? press(flash_test::jump)
                                    : XINPUT_GAMEPAD{});
            if (counts().left != left) {
                assert(player.move == MOVE_NONE && departure().landing);
                return before;
            }
        }
    }
    assert(!"No step left a jump in 24 tries");
    return {latest_picture(), {}};
}

// The same out of a jump. The ink of his return stays in the air where he was
// seen, and his jump goes on out of it.
void check_air()
{
    const auto before = leave_jump();
    check_first(before);
    float height = 0, lowest = 0, moved = 0;
    for (; departure().phase != Phase::idle; device_step({})) {
        const int age = departure().age;
        assert(ink_draws().size() == inked(age));
        if (age == shown_at) {
            assert(units[0].move_class == MOVE_CLASS_ALOFT ||
                   departure().landing->grounded);
            height = units[0].positions[0].y;
        }
        if (age < shown_at || !inked(age)) {
            continue;
        }
        const auto drawn = ink().vertices;
        const auto [low, high] =
            std::ranges::minmax_element(drawn, {}, &ngb::frame::Vertex::y);
        if (age == shown_at && units[0].move_class == MOVE_CLASS_ALOFT) {
            // Tucking his feet up must not lift the strokes above his body.
            assert(std::fabs((low->y + high->y) * .5F - height) < .2F);
        }
        lowest = age == shown_at ? low->y : (std::min)(lowest, low->y);
        const auto &to = departure().landing->at;
        const auto &at = units[0].positions[0];
        moved = (std::max)(moved,
                           std::hypot(at.x - to.x, at.y - to.y, at.z - to.z));
    }
    std::printf("In the air the ink reached %.2f m below his place, and he "
                "went %.2f m on out of it\n",
                height - lowest, moved);
    assert(height - lowest < 1.5F);
}

// Another model of him, with parts of its own. An event asks for one like this.
void check_costume(unsigned char set)
{
    const auto parts = joints().size();
    player_files_pending = set;
    int turns = 0;
    while (player_files_pending != PLAYER_SET_NONE || !units[0].model) {
        assert(++turns < 600);
        device_step({});
    }
    assert(saved_game.player_set == set);
    const auto before = leave();
    std::printf("Synthetic. In costume %d he has %zu joints, not %zu\n", set,
                before.joints.size(), parts);
    check_first(before);
    for (; departure().phase != Phase::idle; device_step({})) {
        assert(ink_draws().size() == inked(departure().age));
    }
}

// How many pixels the picture before it left in the last one. A renderer that
// has not drawn that one leaves the trail out.
size_t trail(std::span<const Frame> pictures)
{
    const auto with = frame_pixels(pictures.last(2), NGB_SHADER_DIRECTORY);
    const auto without = frame_pixels(pictures.back(), NGB_SHADER_DIRECTORY);
    size_t pixels = 0;
    for (size_t i = 0; i < with.size(); i += 4) {
        pixels += std::memcmp(&with[i], &without[i], 4) != 0;
    }
    return pixels;
}

// The game can lay its last picture over the next one, as a trail. After a cut
// one picture must do without the view before it. Synthetic. The trail is, and
// the camera is asked to cut as he is seen, as a step asks it when the stage
// leaves its shot no way.
void check_cut()
{
    using flash_test::sample_of;
    for (int tries = 0; tries < 24; ++tries) {
        for (int i = 0; i < 60; ++i) {
            device_step(sample_of({}, i < 50 ? flash_test::guard : -1));
        }
        const ScreenOverlayParams params{
            SCREEN_OVERLAY_PARAMS_BLEND_VERSION, 1, EASE_LINE, 160, 0,
            SCREEN_OVERLAY_BLEND_SOURCE_ALPHA};
        screen_overlay.zoom_x = screen_overlay.zoom_y = 1.02F;
        screen_overlay_start(SCREEN_OVERLAY_PLACE_ZOOMED_CENTRE, &params);
        const auto left = counts().left;
        device_step(sample_of(flash_test::around(tries * 5), step_button));
        std::vector<Frame> pictures;
        bool cut = false;
        while (counts().left != left && departure().phase != Phase::idle) {
            pictures.push_back(latest_picture());
            if (departure().age >= ngb::flash::placed_at - 1 &&
                departure().age < shown_at + 3) {
                const auto pixels = trail(pictures);
                const bool now =
                    camera_system.rigs[camera_system.current].cut != 0;
                if (now) {
                    std::printf("The camera cut at age %d, where the trail had "
                                "%zu pixels\n",
                                departure().age, pixels);
                }
                // On a busy Mac the graphics chip now and then draws one frame
                // with a few pixels changed. 36 were the most in 3,000 draws.
                assert(now ? pixels < 1000 : pixels > 100000);
                cut |= now;
            }
            if (departure().age == ngb::flash::placed_at &&
                !departure().landing->in_place()) {
                camera_rig_request(camera_system.current, nullptr,
                                   CAMERA_MODE_START);
            }
            device_step({});
        }
        assert(screen_overlay_reset());
        device_step({});
        if (cut) {
            return;
        }
    }
    assert(!"The camera did not cut in 24 tries");
}

// Two steps to a picture. It shows the second one's ink, once.
void check_half_rate()
{
    frame_rate_request_30();
    device_step({});
    leave();
    int pictures = 0;
    for (; departure().phase != Phase::idle; device_step({})) {
        assert(tasks_steps_made == 2);
        assert(ink_draws().size() == inked(departure().age));
        pictures += !ink_draws().empty();
    }
    std::printf("Ink on %d pictures at 30 a second\n", pictures);
    assert(pictures == (leave_ink_steps + back_ink_steps) / 2);
    frame_rate_request_60();
    device_step({});
}
} // namespace

void check_flash_ink()
{
    if (!picture_device()) {
        std::exit(77);
    }
    stream_pictures = true;
    const auto pictures = check_step();
    if (picture_path) {
        save_frames(pictures, picture_path, NGB_SHADER_DIRECTORY);
    }
    check_full_queue();
    check_order();
    check_hidden();
    check_half_rate();
    check_pause();
    check_air();
    check_cut();
    check_costume(1);
    check_mark();
}
