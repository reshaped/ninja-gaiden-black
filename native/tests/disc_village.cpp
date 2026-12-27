// Chapter 2, from the well into the village. Every step starts from a save that
// play has reached, and from there only the controller drives the game.
// fortress_runs.py runs the steps. The numbers of events, stages, rooms and
// items belong to the real disc.
#include "disc_fortress.h"
#include "disc_link.h"
#include "disc_picture.h"
#include "disc_walk.h"
#include "character/info.h"
#include "character/state.h"
#include "event/event.h"
#include "game/play.h"
#include "game/world.h"
#include "item/inventory.h"
#include "map/map.h"
#include "map/play.h"
#include "menu/banner.h"
#include "menu/request.h"
#include "menu/saves_screen.h"
#include "save/saved_game.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace link_test;

namespace
{
constexpr unsigned village = 1; // the map
constexpr int medicine = 190, elixir = 191, bow = 141, arrows = 142;
constexpr int wheels = 154, incense = 192; // a ninpo, and what refills it
constexpr float water = -51.13F; // where a swimmer's feet are
// Between the lowest floor beside the first cave's pit and the highest in it.
constexpr float pit = -27.5F;

// Keep pushing toward a point, and hold A for the first of the turns.
void push(float x, float z, unsigned turns, unsigned jumping = 0)
{
    assert(player_control);
    for (unsigned i = 0; i < turns; ++i) {
        auto sample = toward(x, z);
        sample.bAnalogButtons[a] = i < jumping ? 255 : 0;
        device_step(sample);
    }
}

void check_height(const char *what, float height)
{
    if (std::abs(player.position[1] - height) >= .3F) {
        print_state(what);
    }
    assert(std::abs(player.position[1] - height) < .3F);
}

// Stand or float until the height no longer changes.
void come_to_rest()
{
    float height = player.position[1];
    for (unsigned turns = 0, still = 0; still < 30; ++turns) {
        assert(turns < 900 && player_control);
        device_step({});
        still = std::abs(player.position[1] - height) < .001F ? still + 1 : 0;
        height = player.position[1];
    }
}

float reach(const Unit &unit)
{
    return std::hypot(unit.position[0] - player.position[0],
                      unit.position[2] - player.position[2]);
}

bool is_foe(const Unit &unit)
{
    return unit.family == UNIT_CHARACTER && unit.record < CHARACTERS &&
           character_infos[unit.record].side == 1 &&
           character_infos[unit.record].health_total > 0;
}

// Along the ledge, which is narrow at its end, and over the pit.
void jump_pit()
{
    go({{-1.45F, 8.25F}, {-.7F, 7.35F}, {2.05F, 7.15F}});
    settle();
    push(8.4F, 5, 70, 20);
    settle();
}

// Climb back to the ledge. A jump at the wall below it ends on a step or with
// the hands on the ledge, and one more goes up from either.
void climb_pit()
{
    std::printf("Down in the pit, health %d\n", health());
    const auto &under = character_states[player.record].surroundings;
    for (unsigned tries = 0; player.position[1] < -24.5F || !under.found;
         ++tries) {
        if (tries == 6) {
            print_state("Climb");
        }
        assert(tries < 6);
        if (player.position[1] < pit) {
            go({{3.4F, 11.7F}});
            settle();
        }
        push(-2, 11.7F, 100, 6);
    }
}

// Out of the well and over the pit, to where the cave slides down to the river.
// A blow can throw the player into the pit, and the foes stay above it.
void leave_well()
{
    const Cuts above{.floor = pit};
    jump(-9.2F, 21.5F, true);
    go({{-8.2F, 14}});
    jump_pit();
    check_height("Over the pit", -24.76F);
    while (!defeat(116, 7, 4, above)) {
        climb_pit();
        jump_pit();
    }
    show("cave");
    go({{7.25F, 2.5F}, {6, -1.25F}, {-1, -5}, {-7.5F, -10}, {-8.5F, -17}});
    go({{-8.5F, -19}, {-6, -22}});
    push(-4, -24, 20);
    push(-2, -27, 12);
    come_to_rest();
}

// Swim to the bank, beat who waits there and follow the river to the statue.
void follow_river()
{
    // The strong cut alone, after a guard.
    const Cuts strong{.first = 0, .count = 1, .apart = 20, .post = 0};
    // The slide can end in the water or on the rock before it.
    if (player.position[1] > water) {
        push(6, -36, 60);
        come_to_rest();
    }
    check_height("In the river", water);
    go({{7, -40}, {8.5F, -43}});
    // The bank stops the swimmer. There it is low enough to climb.
    steer(9, -52, true);
    push(14, -52, 80);
    settle();
    check_height("On the bank", -50.9F);
    defeat(126, 12, -52, strong);
    show("bank");
    go({{21.8F, -57.4F},
        {31, -58.8F},
        {36.5F, -59.5F},
        {41, -60.25F},
        {44.26F, -64.25F},
        {47.26F, -71.25F}});
    go({{48, -73}});
    settle();
    push(48, -86, 90, 6);
    come_to_rest();
    go({{51, -83}});
    push(51, -88, 150);
    push(51, -92, 66, 6);
    settle();
    check_height("Up from the stream", -53.89F);
    go({{54.3F, -86.6F}});
    settle();
}

void save_at(const char *label, unsigned stage, unsigned room, float x, float z)
{
    settle();
    check_standing(label, stage, room, village);
    use(x, z);
    wait_screen(MENU_TASK_SAVE_GAME, SAVE_BANNER_IMAGE);
    write_save();
    std::printf("Saved, health %d\n", health());
}

// Walk on until the game takes control, and wait until it gives it back.
void walk_into(float x, float z)
{
    for (unsigned turn = 0; player_control; ++turn) {
        assert(turn < 600);
        device_step(head_for(x, z));
    }
    step_until("control", [] { return player_control != 0; });
}

// Open what stands at a point, and read what the game says of it.
void take(float x, float z, int item, int count)
{
    const int held = inventory_count(item);
    use(x, z);
    read_on();
    if (inventory_count(item) != held + count) {
        print_state("Taken");
    }
    assert(inventory_count(item) == held + count);
}

// Before a fight, use up medicine if much health is gone.
void heal()
{
    if (health() < 900) {
        use_item(medicine);
    }
}

// Up the steps to the gate of the village, and past those behind it to the
// scaffold of a house.
void enter_village()
{
    go({{50, -88}, {46, -87}, {45, -90}, {44, -94}, {42.5F, -97}});
    go({{41, -100.2F}});
    walk_into(37, -102.8F);
    show("gate");
    go({{30.75F, -109.25F}, {27, -112}});
    defeat(145, 27, -112);
    go({{21.17F, -117.25F}, {19.67F, -124.25F}, {16.17F, -124}});
}

// Climb the scaffold and go in by the window. A woman there gives a bow. A hole
// in the floor leads to the shop, where the gate can be opened.
void visit_shop()
{
    settle();
    push(12, -123.5F, 56, 6);
    settle();
    check_height("On the scaffold", -51.95F);
    steer(12.2F, -124, true);
    settle();
    push(9, -124, 66, 6);
    settle();
    check_height("Under the window", -48.28F);
    push(9, -124, 66, 6);
    step_until("bow", [] { return inventory_count(bow) == 1; }, accept);
    read_on();
    go({{8, -120.77F}, {6, -120.27F}});
    for (unsigned turn = 0; player.position[1] > -50; ++turn) {
        assert(turn < 300);
        device_step(head_for(5.5F, -122));
    }
    settle();
    check_standing("In the shop", 91, 14, village);
    show("shop");
    go({{9.28F, -121.8F}});
    use(10.23F, -123.38F);
    step_until(
        "medicine", [] { return inventory_count(medicine) == 4; }, accept);
    step_until(
        "end of the shop", [] { return player_control && !world_paused; },
        [](unsigned turn) { return turn % 40 ? XINPUT_GAMEPAD{} : button(b); });
    go({{2.25F, -120.35F}, {5.3F, -120.1F}});
    take(5.28F, -118.98F, medicine, 1);
    go({{3.45F, -119.7F}});
    take(3.45F, -118.58F, 192, 1);
    go({{.5F, -120.5F}});
    heal();
    use(-.47F, -120.56F);
    step_until("control", [] { return player_control != 0; });
    settle();
    check_standing("Behind the gate", 92, 21, village);
}

// Guard, and give the strong cut to who comes near, until the game spends the
// event. Use up medicine when health runs low.
void stand_and_fight(unsigned event)
{
    constexpr unsigned short stopped = 345; // the move of a blow on the guard
    constexpr unsigned apart = 20, end = apart + 6, patience = 25;
    unsigned at = end, waited = 0, turn = 0;
    bool hit = false;
    for (; events[event].state != EVENT_SPENT; ++turn) {
        if (turn >= 12000 || health() <= 0) {
            print_state("Fight");
        }
        assert(turn < 12000 && health() > 0);
        if (!player_control) {
            device_step(accept(turn));
            continue;
        }
        if (health() < 400 && inventory_count(medicine)) {
            use_item(medicine);
            continue;
        }
        const Unit *foe = nullptr;
        for (const auto &unit : units) {
            if (is_foe(unit) && (!foe || reach(unit) < reach(*foe))) {
                foe = &unit;
            }
        }
        const bool stops = player.move == stopped;
        if (at == end && foe && reach(*foe) < 4) {
            const bool near = reach(*foe) < 2.3F;
            if (near && ((hit && !stops) || waited >= patience)) {
                at = waited = 0;
            } else if (waited < patience) {
                ++waited;
            }
        }
        hit = stops;
        XINPUT_GAMEPAD sample{};
        if (at == end || !foe) {
            sample.bAnalogButtons[6] = foe ? 255 : 0; // the guard
        } else {
            if (at % apart < 2) {
                sample = toward(foe->position[0], foe->position[2]);
            }
            sample.bAnalogButtons[3] = at++ % apart ? 0 : 255;
        }
        device_step(sample);
    }
    std::printf("Event %u spent in %u turns, health %d, medicine %d\n", event,
                turn, health(), inventory_count(medicine));
}

bool is_horse(const Unit &unit)
{
    return unit.kind == CHAR_HORSE || unit.kind == CHAR_S_HOR;
}

// Archers ride the horses from this number on.
bool is_archer(const Unit &unit)
{
    return unit.kind == CHAR_HORSE && unit.number >= 133;
}

// Who is there. A rider is where his horse is, and has no move of his own.
struct Field {
    const Unit *foe = nullptr; // the nearest
    const Unit *mark = nullptr; // whom to shoot
    bool rushed = false; // a horse comes at the player
    bool calm = true; // time enough for a shot before anyone strikes
};

Field look_around()
{
    // The moves of a horse. A lancer's leaves in the first two. The next ones
    // are his charge up to the blow, and those with which an archer rides the
    // player down.
    constexpr unsigned short leaves = 11, turns = 20, aims = 17, shoots = 19;
    constexpr unsigned short charge = 13, blows = 37, last_blow = 46;
    constexpr unsigned short tramples = 21, last_trample = 25;
    Field field;
    for (const auto &unit : units) {
        if (!is_foe(unit) || unit.move == MOVE_NONE) {
            continue;
        }
        const auto within = [&](unsigned first, unsigned last) {
            return unit.move >= first && unit.move <= last;
        };
        const float distance = reach(unit);
        if (!field.foe || distance < reach(*field.foe)) {
            field.foe = &unit;
        }
        if (!is_horse(unit)) {
            field.calm &= distance >= 8;
            continue;
        }
        if ((is_archer(unit) || unit.kind == CHAR_S_HOR) &&
            (!field.mark || distance < reach(*field.mark))) {
            field.mark = &unit;
        }
        bool rushes = false;
        if (is_archer(unit)) {
            rushes = within(tramples, last_trample);
            field.calm &= distance >= 4 && !within(aims, shoots);
        } else {
            rushes = within(charge, charge + 1) || within(blows, last_blow);
            field.calm &=
                distance >=
                (within(leaves, leaves) || within(turns, turns) ? 6 : 10);
        }
        field.rushed |= rushes && distance < 10;
        field.calm &= !field.rushed;
    }
    return field;
}

// Beat riders until the game spends the event. A guard stops nearly every
// blow of theirs, but a cut, a shot or a run leaves the player open. So guard,
// and cut a lancer when he has just struck the guard or turns for his next
// blow, and an archer as he halts to shoot or rides the player down. The
// arrows are for the archers, who keep their distance otherwise. The ninpo is
// for a horse that is about to arrive: its wheels of fire hold it there for the
// sword. The post is where horses can reach the player.
void beat_riders(unsigned event, float x, float z)
{
    // The player's moves, those of a lancer who turns after a charge, and
    // those of an archer who sets off, who halts to shoot and who rides the
    // player down
    constexpr unsigned short guards = 334, holds = 335, casts = 727;
    constexpr unsigned short light = 345, heavy = 351, wheels_round = 12;
    constexpr unsigned short rides = 16, aims = 17, shoots = 19;
    constexpr unsigned short rides_down = 22, tramples = 25;
    constexpr unsigned burning = 290, patience = 25, limit = 40000;
    unsigned turn = 0, cast = 0, waited = 0;
    // The move of the archer, and the turn in which it began
    unsigned short ridden = MOVE_NONE;
    unsigned since = 0;
    bool hit = false;
    const auto step = [&](const XINPUT_GAMEPAD &sample) {
        device_step(sample);
        ++turn;
        const auto *mark = look_around().mark;
        const unsigned short move = mark ? mark->move : MOVE_NONE;
        if (move != ridden) {
            ridden = move;
            since = turn;
        }
    };
    // The strong cut, once or twice. Tilted straight out of the guard, the
    // stick makes the player roll.
    const auto cut = [&](unsigned cuts) {
        step({});
        step({});
        for (unsigned i = 0; i < 20 * cuts; ++i) {
            const auto *foe = look_around().foe;
            XINPUT_GAMEPAD sample{};
            if (foe && i % 20 < 2) {
                sample = toward(foe->position[0], foe->position[2]);
            }
            sample.bAnalogButtons[3] = i % 20 ? 0 : 255;
            step(sample);
        }
        waited = 0;
        hit = false;
    };
    // Leave the guard, turn to him, draw the bow and let go.
    const auto shoot = [&](const Unit &mark) {
        for (unsigned i = 0; i < 44; ++i) {
            const bool tilts = i == 2 || i == 3;
            step(tilts              ? toward(mark.position[0], mark.position[2])
                 : i >= 4 && i < 24 ? button(b)
                                    : XINPUT_GAMEPAD{});
        }
    };
    while (events[event].state != EVENT_SPENT) {
        if (turn >= limit || health() <= 0) {
            print_state("Riders");
        }
        assert(turn < limit && health() > 0);
        if (!player_control) {
            step(accept(turn));
            continue;
        }
        const auto &self = character_infos[player.record];
        const auto [foe, mark, rushed, calm] = look_around();
        const bool near = foe && reach(*foe) < 2.8F;
        if (cast && turn - cast < burning) {
            if (near && turn - cast > 30) {
                cut(1);
            } else {
                step(button(6));
            }
            continue;
        }
        if (health() < 400 && inventory_count(medicine)) {
            use_item(medicine);
            continue;
        }
        if (!self.points && inventory_count(incense)) {
            use_item(incense);
            continue;
        }
        const bool ready = player.move == guards || player.move == holds;
        if (rushed && foe && is_horse(*foe) && reach(*foe) > 5 &&
            self.points == self.points_max) {
            // The wheels need the second that the horse still has to run.
            // Both buttons at once, or it becomes a cut.
            auto sample = button(3);
            sample.bAnalogButtons[b] = 255;
            for (unsigned i = 0; i < 8; ++i) {
                step(i < 3 ? sample : button(6));
            }
            cast = player.move == casts ? turn : 0;
            continue;
        }
        const bool alone = !foe || reach(*foe) > 6;
        if (alone &&
            std::hypot(x - player.position[0], z - player.position[2]) > 4.5F) {
            step(head_for(x, z));
        } else if (calm && mark && inventory_count(arrows) &&
                   reach(*mark) > 4 && reach(*mark) < 16 &&
                   (!is_archer(*mark) ||
                    (ridden == rides && turn - since < 16))) {
            shoot(*mark);
        } else {
            const bool stops = player.move == light || player.move == heavy;
            // Two lancers can strike in turn for ever, so a long wait ends
            // even while one of them comes.
            bool opens = (!rushed && hit && !stops) ||
                         waited >= (rushed ? 8 * patience : patience);
            if (foe && is_archer(*foe)) {
                opens = (foe->move >= aims && foe->move <= shoots) ||
                        (foe->move >= rides_down && foe->move <= tramples);
            } else if (foe && is_horse(*foe)) {
                opens |= foe->move == wheels_round;
            }
            if (foe && reach(*foe) < (is_archer(*foe) ? 3.6F : 2.8F) && ready &&
                opens) {
                cut(is_horse(*foe) ? 1 : 2);
                continue;
            }
            hit = stops;
            waited += foe && reach(*foe) < 4;
            step(button(6));
        }
    }
    std::printf("Event %u spent in %u turns, health %d, medicine %d, "
                "arrows %d\n",
                event, turn, health(), inventory_count(medicine),
                inventory_count(arrows));
}

// Beat those in the yard and get ready for the horsemen.
void clear_yard()
{
    stand_and_fight(185);
    // A level ends with the fight. The game pays its bonus on every turn until
    // the level's next step, and the inventory would hold that step off.
    settle();
    const auto score = saved_game.score;
    heal();
    assert(saved_game.score == score);
    // The fight can end behind a wall, seen from the chest. Go around it.
    if (player.position[2] > -109) {
        go({{-1.25F, -105.9F}, {-1.9F, -109.1F}, {-1.55F, -110.5F}});
        go({{-3.8F, -112.8F}});
    }
    go({{-6.3F, -113.2F}});
    const int held = inventory_count(arrows);
    use(-7.4F, -112.9F);
    read_on();
    assert(held < 15 && inventory_count(arrows) == 15);
    // The chest is never empty. Now it only shows a page.
    use(-7.4F, -112.9F);
    assert(player_control && page_open());
    read_on();
    assert(!page_open() && inventory_count(arrows) == 15);
    ready_projectile(bow);
    ready_ninpo(wheels);
    go({{-3.8F, -112.8F}, {-1.55F, -110.5F}, {-1.9F, -109.1F}});
    go({{-1.25F, -105.9F}, {-7.25F, -102.1F}, {-9, -100}});
    walk_into(-12, -99);
    settle();
    check_standing("Before the horsemen", 92, 23, village);
    show("horsemen");
}

// The gate behind them opens as the player nears it. A box beside the statue
// holds an elixir.
void leave_arena()
{
    settle();
    step_until(
        "open gate",
        [] { return events[210].state == EVENT_SPENT && player_control; },
        [](unsigned turn) {
            return player_control ? head_for(-22, -100) : accept(turn);
        });
    go({{-27.7F, -106.8F}, {-27.7F, -113.8F}, {-29.45F, -116.3F}});
    go({{-29.45F, -122}, {-26.5F, -123.26F}});
    take(-26.08F, -124.47F, elixir, 1);
    // One more page can open after the first has closed.
    step_until("play", [] { return player_control && !world_paused; }, accept);
    go({{-27.7F, -124.3F}, {-30.95F, -127.3F}});
}
} // namespace

// From the save of chapter 2, go down the well and through the cave to the
// first statue of the village's map, and save there.
void check_village_river()
{
    start_at_statue();
    leave_fortress();
    return_to_valley();
    reach_well();
    ride(down);
    leave_well();
    follow_river();
    show("river");
    save_at("At the river's statue", 94, 5, 54.73F, -88.03F);
    if (pictures_enabled()) {
        check_screen_pictures();
    }
}

// From there, get the bow in the village, open its gate and clear the yard
// behind it. Beat the horsemen who ride up there, and save at the statue past
// them.
void check_village_yard()
{
    load_save();
    step_until("control",
               [] { return map_state == MAP_STATE_RUNNING && player_control; });
    check_standing("From the river", 94, 4, village);
    enter_village();
    visit_shop();
    clear_yard();
    beat_riders(204, -16, -103);
    leave_arena();
    show("statue");
    save_at("Past the horsemen", 92, 24, -30.95F, -128.8F);
    if (pictures_enabled()) {
        check_screen_pictures(4);
    }
}
