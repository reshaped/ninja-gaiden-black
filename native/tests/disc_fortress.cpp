// Go on from the first save point through the fortress. Every step starts from
// a save that play has reached, and from there only the controller drives the
// game. fortress_runs.py runs the steps. The numbers of events, stages, rooms
// and items belong to the real disc.
#include "disc_fortress.h"
#include "disc_link.h"
#include "disc_picture.h"
#include "disc_walk.h"
#include "character/info.h"
#include "character/state.h"
#include "event/event.h"
#include "game/chapter.h"
#include "game/play.h"
#include "game/world.h"
#include "item/inventory.h"
#include "map/map.h"
#include "map/play.h"
#include "menu/banner.h"
#include "menu/inventory_lists.h"
#include "menu/level.h"
#include "menu/request.h"
#include "menu/saves_screen.h"
#include "menu/tabs.h"
#include "system/main.h"
#include "system/task.h"
#include "ui/chapter_screen.h"
#include "ui/results.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <iterator>

using namespace link_test;

namespace
{
constexpr unsigned save_stage = 32, save_room = 49, hall_stage = 30;
constexpr unsigned bats_gone = 217;
constexpr float statue_x = -10.55F, statue_z = -36.55F;
// What the boxes hold on the way.
constexpr int elixir = 191, fangs = 189, talisman = 251, lives = 266;
constexpr int key = 218;
} // namespace

namespace link_test
{
int health()
{
    return character_infos[player.record].health_total;
}

void go(std::initializer_list<Point> way)
{
    for (const auto &point : way) {
        walk(point.x, point.z, true);
    }
}

void show(const char *label)
{
    if (pictures_enabled()) {
        picture_screen(label, system_state.frame_count + 1);
    }
    device_step({});
}

void read_on()
{
    step_until(
        "control", [] { return player_control && !page_open(); }, accept);
}
} // namespace link_test

namespace
{
// Open what stands at a point, or take what lies there.
void open(float x, float z, int item)
{
    assert(!inventory_count(item));
    use(x, z);
    read_on();
    if (inventory_count(item) != 1) {
        print_state("Opened");
    }
    assert(inventory_count(item) == 1);
}

// Tilt along a heading of the map.
XINPUT_GAMEPAD along(float x, float z)
{
    return toward(player.position[0] + x, player.position[2] + z);
}

// Jump from a stand and keep pushing along the heading. The push that goes on
// at a wall runs the player up it, and over an edge that is near enough.
void leap(float x, float z, unsigned pushes, float height)
{
    settle();
    for (unsigned i = 0; i < 6 + pushes; ++i) {
        auto sample = along(x, z);
        sample.bAnalogButtons[a] = i < 6 ? 255 : 0;
        device_step(sample);
    }
    settle();
    if (std::abs(player.position[1] - height) >= .1F) {
        print_state("Leapt");
    }
    assert(std::abs(player.position[1] - height) < .1F);
}

// Cut toward a point until what stands there breaks and its event is spent.
void cut_down(unsigned event, float x, float z)
{
    for (unsigned turn = 0; events[event].state != EVENT_SPENT; ++turn) {
        assert(turn < 600);
        const bool push = turn % 30 < 2;
        auto sample = push ? toward(x, z) : XINPUT_GAMEPAD{};
        sample.bAnalogButtons[2] = turn % 30 ? 0 : 255;
        device_step(sample);
    }
    settle();
}

const Unit *nearest_foe(float &distance)
{
    const Unit *nearest = nullptr;
    for (const auto &unit : units) {
        if (unit.family != UNIT_CHARACTER || unit.record >= CHARACTERS ||
            character_infos[unit.record].side != 1 ||
            !character_infos[unit.record].health_total) {
            continue;
        }
        const float to = std::hypot(unit.position[0] - player.position[0],
                                    unit.position[2] - player.position[2]);
        if (!nearest || to < distance) {
            nearest = &unit;
            distance = to;
        }
    }
    return nearest;
}

// Bats sit on perches out of reach, fly down and go back. Throw at the nearest,
// but walk up to one that is too far to hit or that flies low, and cut it. Some
// leave a light behind that heals.
void swat()
{
    unsigned since = 99, turn = 0;
    for (; events[bats_gone].state != EVENT_SPENT; ++turn) {
        if (turn >= 6000 || health() <= 0) {
            print_state("Bats");
        }
        assert(turn < 6000 && health() > 0);
        float distance = 0;
        const auto *foe = nearest_foe(distance);
        XINPUT_GAMEPAD sample{};
        if (!foe) {
            device_step(sample);
            continue;
        }
        const auto face = [&] {
            sample = toward(foe->position[0], foe->position[2]);
        };
        const bool low = foe->position[1] - player.position[1] < 2.5F;
        if (low && distance < 2.2F) {
            if (since > 10) {
                face();
                sample.bAnalogButtons[2] = 255;
                since = 0;
            } else if (since < 2) {
                face();
            }
        } else if (distance > 7 || (low && distance < 4.5F)) {
            sample = head_for(foe->position[0], foe->position[2]);
        } else if (since > 24) {
            face();
            if (since > 27) {
                sample.bAnalogButtons[b] = 255;
                since = 0;
            }
        }
        ++since;
        device_step(sample);
    }
    std::printf("No bat is left after %u turns, health %d\n", turn, health());
}

// Step on the trapdoor behind the wall and fall into the pit. Its two boxes
// hold an elixir and what the armour lacks.
void cross_pit()
{
    go({{-10.4F, -35}, {-10.3F, -33.4F}, {-8.2F, -33.4F}});
    assert(events[205].state == EVENT_TESTING);
    const float floor = player.position[1];
    for (unsigned turn = 0; player.position[1] > floor - .5F; ++turn) {
        assert(turn < 300);
        device_step(head_for(-6.3F, -33.4F));
    }
    assert(events[205].state != EVENT_TESTING);
    step_until("fall", [] {
        return player_control && player.position[1] < 15 &&
               character_states[player.record].surroundings.found;
    });
    check_standing("In the pit", hall_stage, 41);
    show("pit");
    // Jars stand in front of the box.
    go({{-6.6F, -29.1F}});
    open(-6.28F, -28.17F, elixir);
    go({{-7, -30.5F}, {-6.5F, -33}});
    swat();
    // What stands along the middle is too high to climb. A fight can end on
    // either side of it.
    const float x = player.position[0], z = player.position[2];
    if (x > -5.8F && z < -37 + .2F * (x + 5.8F)) {
        if (x < -1) {
            go({{-1, -38}});
        }
        go({{4.6F, -36.2F}});
    } else {
        go({{-3, -33}, {3, -33}});
    }
    go({{6, -34.6F}, {7, -36}, {9, -36.2F}, {11.7F, -36.9F}});
    open(12.76F, -37.73F, fangs);
}

// Two braziers stand in the tunnel. Climb the shaft behind it by a ledge and a
// shelf. The last wall is too high to jump, and the player runs up it.
void climb_shaft()
{
    go({{12.6F, -36}, {12.6F, -34.9F}});
    cut_down(480, 14.03F, -35.54F);
    cut_down(481, 13.58F, -34.46F);
    go({{13.8F, -34.4F}, {15.8F, -33.8F}, {16.8F, -33.4F}, {18.8F, -32.6F}});
    go({{19.8F, -31.8F}, {21, -30.6F}, {21.8F, -31.6F}});
    leap(0, 1, 40, 21.06F);
    leap(-.3F, 1, 35, 23.06F);
    go({{22.2F, -25.9F}});
    leap(-1, -.15F, 36, 26);
    check_standing("Up the shaft", 31, 42);
    show("walkway");
}

// Two soldiers hold the ramp around the tower. Its loft has a hole over the
// hall.
void climb_tower()
{
    go({{18.7F, -28.5F}, {19.6F, -30.6F}, {20.2F, -31.6F}, {20.6F, -32.6F}});
    go({{20.8F, -34}, {20.8F, -36}});
    step_until("soldiers", [] { return events[234].state == EVENT_TESTING; });
    defeat(234, 20.8F, -35.2F);
    go({{20.8F, -37.6F}, {20.8F, -39.6F}, {20.2F, -40.6F}, {18.4F, -40.8F}});
    go({{15.4F, -40.8F}, {12.4F, -40.8F}, {9.4F, -40.8F}, {8.3F, -40.4F}});
    go({{8.4F, -39.3F}, {9.8F, -38.4F}, {11.4F, -37}, {12.1F, -36.7F}});
    open(12.35F, -37.9F, talisman);
    go({{10.6F, -37}, {9.6F, -36}, {9, -35}, {9.2F, -33.4F}});
    for (unsigned turn = 0; player.position[1] > 31; ++turn) {
        assert(turn < 300 && player_control);
        device_step(head_for(10.5F, -33.4F));
    }
    settle();
    check_standing("Down in the hall", hall_stage, 37);
    go({{9.2F, -31}, {11, -30.2F}});
    open(10.55F, -29.13F, lives);
}

// The armour in the next hall gives a key for what the second box held.
void take_key()
{
    go({{10.4F, -33.5F}, {10.4F, -37.8F}, {16.3F, -38.3F}});
    use(16.6F, -36);
    read_on();
    go({{16.35F, -34.6F}, {16.2F, -28.7F}, {13, -25.7F}, {8, -26.3F}});
    go({{4, -26.3F}, {3.5F, -26.3F}});
    assert(events[155].state == EVENT_TESTING);
    use(1.5F, -26.3F);
    // The page holds play, and the world stays drawn behind it.
    step_until("page", [] { return world_paused != 0; });
    for (int i = 0; i < 40; ++i) {
        device_step({});
    }
    assert(world_paused && !player_control);
    show("armour");
    read_on();
    assert(inventory_count(key) == 1 && !inventory_count(fangs));
}

// Save the game at the statue, over the one that is there.
void save_at_statue()
{
    go({{-10.5F, -35.2F}});
    settle();
    check_standing("Back at the statue", save_stage, save_room);
    use(statue_x, statue_z);
    wait_screen(MENU_TASK_SAVE_GAME, SAVE_BANNER_IMAGE);
    write_save();
    std::printf("Saved at the statue, health %d\n", health());
}

void bring_key_back()
{
    go({{8, -26.2F}, {13, -25.7F}, {16.2F, -28.7F}, {16.35F, -34.6F}});
    use(16.35F, -40.3F);
    read_on();
    go({{16.3F, -38.3F}, {10.4F, -37.8F}, {10.4F, -33.3F}, {6, -33.4F}});
    go({{3.8F, -33.3F}, {1, -31.4F}, {-8.4F, -31.6F}, {-10.2F, -33.4F}});
}
} // namespace

namespace link_test
{
void idle(unsigned turns)
{
    for (unsigned i = 0; i < turns; ++i) {
        device_step({});
    }
}

namespace
{
// Press a button and let the inventory follow.
void press_key(const XINPUT_GAMEPAD &sample)
{
    device_step(sample);
    idle(40);
}

void press_pad(unsigned short key)
{
    XINPUT_GAMEPAD sample{};
    sample.wButtons = key;
    press_key(sample);
}

void open_inventory(int tab)
{
    const auto open = [] {
        return task_state(TASK_MENUS) &&
               menu_task_request == MENU_REQUEST_INVENTORY;
    };
    step_until("inventory", open, [](unsigned turn) {
        XINPUT_GAMEPAD sample{};
        sample.wButtons = turn % 20 ? 0 : XINPUT_GAMEPAD_START;
        return sample;
    });
    idle(60);
    for (unsigned tries = 0; menu_tab != tab; ++tries) {
        assert(tries < MENU_TABS_MAX);
        press_key(button(7)); // the right trigger
    }
}

// Move the cursor to an item of the page's list. It rests where it was left.
void find_row(const unsigned short (&ids)[INVENTORY_LIST_SIZE], int item)
{
    const auto &row = menu_levels.levels[menu_levels.current].row;
    const auto *at = std::find(std::begin(ids), std::end(ids), item);
    assert(at != std::end(ids));
    for (unsigned tries = 0; row != at - ids; ++tries) {
        assert(tries < 10);
        press_pad(row < at - ids ? XINPUT_GAMEPAD_DPAD_DOWN
                                 : XINPUT_GAMEPAD_DPAD_UP);
    }
}

void leave_inventory()
{
    step_until(
        "play", [] { return player_control && !world_paused; },
        [](unsigned turn) { return turn % 40 ? XINPUT_GAMEPAD{} : button(b); });
}
} // namespace

void use_item(int item)
{
    const int held = inventory_count(item);
    assert(held);
    open_inventory(MENU_TAB_USABLE);
    find_row(inventory_usable_ids, item);
    press_key(button(a));
    press_key(button(a)); // it asks first
    step_until("use of the item",
               [&] { return inventory_count(item) == held - 1; });
    leave_inventory();
    std::printf("Used item %d, health %d of %d\n", item, health(),
                character_infos[player.record].health_max_total);
}

void ready_projectile(int item)
{
    open_inventory(MENU_TAB_EQUIP);
    press_pad(XINPUT_GAMEPAD_DPAD_RIGHT);
    find_row(inventory_slot_1_ids, item);
    press_key(button(a));
    step_until("projectile", [&] {
        return character_infos[player.record].slot_items[1] == item;
    });
    leave_inventory();
}

void ready_ninpo(int item)
{
    open_inventory(MENU_TAB_NINPO);
    find_row(inventory_slot_2_ids, item);
    press_key(button(a));
    step_until("ninpo", [&] {
        return character_infos[player.record].slot_items[2] == item;
    });
    leave_inventory();
}
} // namespace link_test

namespace
{
// Two ninja wait above the stairs, and more come behind the door that the key
// opens. They fall to the strong cut.
void open_upper_hall()
{
    const Cuts strong{.first = 0, .count = 2, .apart = 20, .post = 0};
    go({{-12.5F, -34.6F}, {-12.5F, -38.9F}, {-12.4F, -39.5F}, {-6.4F, -39.5F}});
    go({{-6.4F, -42.2F}, {-3.5F, -46.6F}});
    defeat(263, -3.5F, -46.6F, strong);
    go({{-3.6F, -48.6F}, {-2.4F, -50.6F}, {-.4F, -53}, {-.2F, -56.6F}});
    go({{2.2F, -59.6F}, {6.2F, -63.6F}, {10.2F, -67.6F}, {11.8F, -69}});
    go({{16.6F, -69.14F}});
    use(18.3F, -69.14F);
    read_on();
    assert(!inventory_count(key));
    check_standing("Behind the locked door", 33, 54);
    show("upper-hall");
    defeat(293, 20.8F, -69.1F, strong);
    read_on();
}

// Round the yard to the last fight of the chapter.
void meet_master()
{
    go({{25, -69.5F}, {25.5F, -73.4F}, {27, -73.7F}, {29.5F, -73.8F}});
    go({{30, -72}, {30, -69.4F}});
    use(31.6F, -68.8F);
    step_until(
        "last fight",
        [] { return player_control && events[338].state == EVENT_TESTING; },
        accept);
    check_standing("Before the master", 33, 55);
    std::printf("Held, elixir %d and talisman %d\n", inventory_count(elixir),
                inventory_count(talisman));
    show("master");
}

// In either of the moves that the player holds a guard in.
bool on_guard()
{
    return player.move == 334 || player.move == 335;
}

// The master guards plain cuts and answers them, and his grab goes through a
// guard. Both miss a player who jumps away as they begin, and leave him open.
// Run back and cut him three times. A cut into his guard brings the answer on.
// Use the elixir up when health runs low.
void beat_master()
{
    // Tested once a sixth of his health is left, and runs on his next step.
    const auto &beaten = events[339];
    constexpr unsigned short guards = 12, answers = 13, grabs = 29;
    constexpr unsigned jump = 7, away = 23, apart = 14; // in turns
    constexpr unsigned last = away + 2 * apart, end = last + 4;
    unsigned at = end, turn = 0;
    const int before = health();
    for (; beaten.state != EVENT_RUNNING; ++turn) {
        if (turn >= 9000 || health() <= 0) {
            print_state("Master");
        }
        assert(turn < 9000 && health() > 0);
        float distance = 0;
        const auto *foe = nearest_foe(distance);
        XINPUT_GAMEPAD sample{};
        if (!foe || !player_control) {
            at = end;
            device_step(sample);
            continue;
        }
        if (at == end && health() <= 400 && inventory_count(elixir)) {
            use_item(elixir);
            continue;
        }
        if (at == end && distance < 3) {
            if (foe->move == answers || foe->move == grabs) {
                at = 0;
            } else if (foe->move == guards && on_guard()) {
                at = last;
            }
        }
        const float x = foe->position[0], z = foe->position[2];
        if (at < away) {
            sample =
                toward(2 * player.position[0] - x, 2 * player.position[2] - z);
            sample.bAnalogButtons[a] = at++ < jump ? 255 : 0;
        } else if (at < end) {
            sample = toward(x, z);
            sample.bAnalogButtons[cut_button()] =
                (at++ - away) % apart < 3 ? 255 : 0;
        } else if (distance > 2.4F) {
            sample = toward(x, z);
        } else {
            sample.bAnalogButtons[6] = 255; // the guard
        }
        device_step(sample);
    }
    std::printf("Beat the master in %u turns, health %d of %d\n", turn,
                health(), before);
}

void end_first_chapter()
{
    step_until("results", [] { return results_state != RESULTS_IDLE; }, accept);
    step_until(
        "next chapter",
        [] {
            return events[345].state == EVENT_SPENT && player_control &&
                   results_state == RESULTS_IDLE &&
                   chapter_screen_state == CHAPTER_SCREEN_IDLE;
        },
        accept);
    assert(chapter_current == 1);
    check_standing("In chapter 2", 33, 55);
    show("chapter-2");
}

// The way back from the master's hall. Nobody stands in it now.
void return_to_statue()
{
    go({{32.6F, -68.9F}});
    use(31, -69.2F);
    read_on();
    go({{30, -70}, {30, -72}, {29.5F, -73.8F}, {27, -73.7F}, {25.5F, -73.4F}});
    go({{25, -69.5F}, {20.5F, -69.1F}, {19.2F, -69.14F}});
    use(17.5F, -69.14F);
    read_on();
    go({{16.6F, -69.14F}, {11.8F, -69}, {10.2F, -67.6F}, {6.2F, -63.6F}});
    go({{2.2F, -59.6F}, {-.2F, -56.6F}, {-.4F, -53}, {-2.4F, -50.6F}});
    go({{-3.6F, -48.6F}, {-3.5F, -46.6F}, {-6.4F, -42.2F}, {-6.4F, -39.5F}});
    go({{-12.4F, -39.5F}, {-12.5F, -38.9F}, {-12.5F, -34.6F}});
}
} // namespace

void link_test::start_at_statue()
{
    load_save();
    step_until("control",
               [] { return map_state == MAP_STATE_RUNNING && player_control; });
    check_standing("From the statue", save_stage, save_room);
}

// From the save at the statue, get the key to the upper hall and save again.
void check_fortress_key()
{
    start_at_statue();
    cross_pit();
    climb_shaft();
    climb_tower();
    take_key();
    bring_key_back();
    save_at_statue();
    if (pictures_enabled()) {
        check_screen_pictures();
    }
}

// From there, go through the locked door and the yard to the master, beat him
// and play on until chapter 2 gives control. Save again at the statue.
void check_fortress_chapter_2()
{
    start_at_statue();
    use_item(lives);
    open_upper_hall();
    meet_master();
    beat_master();
    end_first_chapter();
    return_to_statue();
    save_at_statue();
    if (pictures_enabled()) {
        check_screen_pictures();
    }
}

namespace
{
// Jump off a ledge toward a point below. A walk would stop at the edge, and a
// jump can land on another ledge.
void drop(float x, float z, float height)
{
    for (unsigned jumps = 0; player.position[1] > height; ++jumps) {
        if (jumps == 4) {
            print_state("Drop");
        }
        assert(jumps < 4 && player_control);
        jump(x, z, true);
    }
}
} // namespace

void link_test::leave_fortress()
{
    go({{-10.2F, -33.4F}, {-9.2F, -33.4F}, {-8.4F, -32.6F}, {-8.4F, -31.6F}});
    go({{1, -31.4F}, {3.8F, -33.3F}, {6, -33.4F}, {10.4F, -33.3F}});
    go({{10.4F, -37.8F}, {16.3F, -38.3F}});
    use(16.6F, -36);
    read_on();
    go({{16.35F, -34.6F}, {16.2F, -28.7F}, {13, -25.7F}, {9.5F, -26}});
    use(9.5F, -23);
    read_on();
    check_standing("Back in the yard", 29, 27);
    go({{9.5F, -22.5F}, {5, -22}, {4.6F, -18.5F}});
    use(2.5F, -18.5F);
    read_on();
    go({{1.5F, -20.5F}, {0, -23}});
    use(-.3F, -27);
    read_on();
    check_standing("Out of the fortress", 28, 24);
}

void link_test::return_to_valley()
{
    go({{-6, -26.7F}, {-6, -16.5F}, {-4, -14.5F}, {0, -9.5F}, {8.4F, -11.2F}});
    go({{12.1F, -10.7F}, {13.9F, -11.8F}, {15.6F, -14.2F}, {14.8F, -14.4F}});
    jump(13, -14, false);
    check_standing("Down the shaft", 28, 5);
    go({{12, -10.5F}, {9, -8.3F}, {6.5F, -6.7F}, {4, -5}, {1, -3.3F}});
    go({{-2, -1.5F}, {-2.6F, -.4F}});
    drop(-3.6F, 1.6F, 14);
    go({{0, 3.6F}, {2.2F, 3.4F}});
    drop(8.5F, 4.3F, 0);
    go({{9.5F, 6}});
    drop(11, 9, -5);
    check_standing("Down in the valley", 27, 9);
}

// From the save of chapter 2, walk back to where the game began, go down the
// well to the next map and come up again.
void check_fortress_well()
{
    start_at_statue();
    assert(chapter_current == 1);
    leave_fortress();
    return_to_valley();
    follow_link();
}
