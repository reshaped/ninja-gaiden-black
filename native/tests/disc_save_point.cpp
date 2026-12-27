// Go on from the soldiers in front of the fortress to the save point inside
// it. Positions and event numbers here belong to map 0 of the real disc.
#include "disc_input.h"
#include "disc_picture.h"
#include "disc_walk.h"
#include "character/info.h"
#include "character/state.h"
#include "event/event.h"
#include "game/world.h"
#include "map/play.h"
#include "save/saved_game.h"
#include "stage/stage.h"
#include "system/main.h"
#include "ui/text_box.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>

namespace
{
const Unit &player = units[0];

int health()
{
    return character_infos[player.record].health_total;
}

bool enemy(const Unit &unit)
{
    return unit.family == UNIT_CHARACTER && unit.record < CHARACTERS &&
           character_infos[unit.record].side == 1 &&
           character_infos[unit.record].health_total > 0;
}

float reach(const Unit &unit)
{
    return std::hypot(unit.position[0] - player.position[0],
                      unit.position[2] - player.position[2]);
}

void print_state(const char *label)
{
    std::fprintf(stderr,
                 "%s, stage %u room %u, at %.2f %.2f %.2f, move %u, control "
                 "%u, health %d\n",
                 label, player.stage, player.room, player.position[0],
                 player.position[1], player.position[2], player.move,
                 player_control, health());
    for (const auto &u : units) {
        if (enemy(u)) {
            std::fprintf(stderr,
                         "  kind %u number %u health %d move %u stage %u room "
                         "%u at %.2f %.2f %.2f\n",
                         u.kind, u.number,
                         character_infos[u.record].health_total, u.move,
                         u.stage, u.room, u.position[0], u.position[1],
                         u.position[2]);
        }
    }
}

} // namespace

void check_standing(const char *label, unsigned stage, unsigned room,
                    unsigned map)
{
    if (player.stage != stage || player.room != room || !player_control ||
        health() <= 0) {
        print_state(label);
    }
    assert(player.family == UNIT_CHARACTER && player_control && health() > 0);
    assert(player.stage == stage && player.room == room && map_current == map);
    assert(character_states[player.record].surroundings.found);
    std::printf("%s, stage %u room %u, health %d\n", label, stage, room,
                health());
}

void check_events(std::initializer_list<unsigned> spent,
                  std::initializer_list<unsigned> waiting)
{
    bool good = true;
    const auto check = [&](unsigned event, int state) {
        if (events[event].state != state) {
            std::fprintf(stderr, "Event %u in state %d, not %d\n", event,
                         events[event].state, state);
            good = false;
        }
    };
    for (const auto event : spent) {
        check(event, EVENT_SPENT);
    }
    for (const auto event : waiting) {
        check(event, EVENT_TESTING);
    }
    assert(good);
}

bool page_open()
{
    return world_paused && text_boxes[MAIN_BOX].open;
}

void use(float x, float z)
{
    unsigned tries = 0;
    const auto waits = [] { return player_control && !page_open(); };
    assert(waits());
    while (waits()) {
        assert(++tries <= 8);
        settle();
        for (int i = 0; i < 3; ++i) {
            auto sample = head_for(x, z);
            sample.bAnalogButtons[2] = 255;
            device_step(sample);
        }
        for (int i = 0; i < 20 && waits(); ++i) {
            device_step({});
        }
    }
    std::printf("X worked on try %u\n", tries);
}

void wait_control()
{
    unsigned turns = 0;
    while (!player_control) {
        assert(++turns < 900);
        device_step({});
    }
}

namespace
{
void capture()
{
    if (pictures_enabled()) {
        picture_begin(system_state.frame_count + 1);
    }
    device_step({});
}
} // namespace

// Fight until the game spends the event. Stay at a post with walls behind it,
// so that the soldiers come one at a time and from the front, where the guard
// stops them. Go after them only when none has come for ten seconds.
//
// Guard while a soldier is in reach. Answer once the guard has stopped a blow,
// or cut first when none comes. The second X throws the soldier and the two Y
// cuts follow. The guard goes up again as the last one lands.
bool defeat(unsigned event, float x, float z, const Cuts &cuts)
{
    constexpr unsigned short stopped = 345; // The move of a blow on the guard
    constexpr unsigned patience = 25;
    const unsigned apart = cuts.apart, answer = (cuts.count - 1) * apart + 6;
    unsigned waited = 0, alone = 0, answers = 0, around = 0, quiet = 0;
    unsigned cutting = answer;
    int left = 0;
    float side = 1;
    bool hit = false;
    const int before = health();
    assert(events[event].state != EVENT_SPENT);
    while (events[event].state != EVENT_SPENT) {
        if (player.position[1] < cuts.floor) {
            return false;
        }
        const Unit *foe = nullptr;
        int total = 0;
        for (const auto &u : units) {
            if (enemy(u)) {
                total += character_infos[u.record].health_total;
                if (!foe || reach(u) < reach(*foe)) {
                    foe = &u;
                }
            }
        }
        // A cut landed, or another soldier came.
        if (total != left) {
            left = total;
            answers = quiet = 0;
        }
        if (++quiet > 3600 || health() <= 0) {
            std::fprintf(stderr, "Event %u still in state %d\n", event,
                         events[event].state);
            print_state("Fight");
        }
        assert(quiet <= 3600 && health() > 0);

        XINPUT_GAMEPAD sample{};
        const auto guard = [&] { sample.bAnalogButtons[6] = 255; }; // Trigger
        const bool stops = player.move == stopped;
        if (cutting == answer && foe) {
            const float distance = reach(*foe);
            const float to[2]{foe->position[0], foe->position[2]};
            if (around) {
                --around;
                sample = toward(
                    player.position[0] - side * (to[1] - player.position[2]),
                    player.position[2] + side * (to[0] - player.position[0]));
            } else if (distance < 2.1F) {
                alone = 0;
                if ((hit && !stops) || ++waited > patience) {
                    waited = cutting = 0;
                } else {
                    guard();
                }
            } else if (alone < cuts.post) {
                ++alone;
                if (std::hypot(x - player.position[0], z - player.position[2]) >
                    .6F) {
                    sample = head_for(x, z);
                } else {
                    guard();
                }
            } else if (distance < 3.5F && waited < patience) {
                ++waited;
                guard();
            } else {
                sample = toward(to[0], to[1]);
            }
        }
        hit = stops;
        if (cutting != answer) {
            const unsigned turn = cutting % apart, cut = cutting / apart;
            if (foe && turn < 2) {
                sample = toward(foe->position[0], foe->position[2]);
            }
            if (!turn) {
                sample.bAnalogButtons[cut < cuts.first ? cut_button() : 3] =
                    255;
            }
            // Something can stand between the two. After a few answers that
            // reach nobody go sideways, and the other way the next time.
            if (++cutting == answer && ++answers > 4) {
                answers = 0;
                around = 90;
                side = -side;
            }
        }
        device_step(sample);
        assert(player.family == UNIT_CHARACTER);
    }
    std::printf("Event %u spent, stage %u room %u, health %d of %d\n", event,
                player.stage, player.room, health(), before);
    return true;
}

namespace
{
// Run by a point without stopping there.
void run_by(float x, float z)
{
    unsigned turns = 0;
    while (std::hypot(x - player.position[0], z - player.position[2]) > 1) {
        assert(++turns < 600 && player_control);
        device_step(head_for(x, z));
    }
}

// Cut a wall that breaks. One cut that lands is enough, and the wall takes a
// second to fall. Guard until it is down and the game has spent the event that
// waits for it. Soldiers can push the player away or stop a cut.
void break_wall(unsigned event, unsigned number, float x, float z)
{
    const auto *wall = std::find_if(
        std::begin(units), std::end(units), [number](const Unit &u) {
            return u.family == UNIT_OBJECT && u.kind == 166 &&
                   u.number == number;
        });
    assert(wall != std::end(units) && events[event].state == EVENT_TESTING);
    const auto standing = wall->move;
    unsigned cuts = 0, turns = 0;
    while (events[event].state != EVENT_SPENT) {
        if (++turns > 1200 || !player_control || health() <= 0) {
            print_state("Wall");
        }
        assert(turns <= 1200 && player_control && health() > 0);
        if (wall->move != standing) {
            XINPUT_GAMEPAD guard{};
            guard.bAnalogButtons[6] = 255;
            device_step(guard);
            continue;
        }
        if (std::hypot(x - player.position[0], z - player.position[2]) > .45F) {
            device_step(head_for(x, z));
            continue;
        }
        ++cuts;
        for (unsigned i = 0; i < 14 && wall->move == standing; ++i) {
            // Both walls of this route face the player who comes along -x.
            auto sample = i < 3 ? toward(x - 2, z) : XINPUT_GAMEPAD{};
            sample.bAnalogButtons[2] = i == 1 || i == 2 ? 255 : 0;
            device_step(sample);
        }
    }
    std::printf("Wall %u fell to cut %u, health %d\n", number, cuts, health());
}

// Through the side door into the walled yard, and the soldiers who come there.
void cross_yard()
{
    walk(2.60F, -20.20F, true);
    walk(2.80F, -18.50F, true);
    check_events({}, {112});
    use(4.40F, -18.50F);
    wait_control();
    check_standing("Through the side door", 29, 27);
    check_events({}, {116});
    steer(5.20F, -23.30F, true);
    assert(!player_control);
    wait_control();
    check_events({116, 118, 119, 120, 121, 122}, {124, 125});
    capture();
    defeat(125, 5.00F, -23.60F);
    // The game shows that the way out has opened.
    wait_control();
    settle();
    check_standing("The yard is clear", 29, 27);
    check_events({124, 125, 126, 127, 129, 130, 131, 132, 133}, {139});
}

// Out of the yard, past three soldiers, up the ramp and into the keep.
void climb_ramp()
{
    walk(9.50F, -22.50F, true);
    steer(9.48F, -26.00F, true);
    use(9.48F, -28.00F);
    wait_control();
    walk(13.00F, -25.70F, true);
    capture();
    check_events({140, 149}, {150});
    const auto count = saved_game.level_counts[3];
    defeat(150, 11.50F, -25.70F);
    assert(saved_game.level_counts[3] > count);
    walk(13.00F, -25.70F, true);
    walk(16.20F, -28.70F, true);
    walk(16.35F, -34.60F, true);
    capture();
    check_standing("Up the ramp", 29, 34);
    steer(16.35F, -38.00F, true);
    use(16.35F, -40.30F);
    wait_control();
    settle();
    check_standing("Into the keep", 30, 36);
    check_events({141, 150, 166, 175}, {177});
}

// The hall. Its soldiers follow into the passage beside the door.
void cross_hall()
{
    walk(16.30F, -38.30F, true);
    steer(10.10F, -37.80F, true);
    check_events({177, 178}, {181});
    capture();
    const auto count = saved_game.level_counts[4];
    defeat(181, 18.60F, -38.00F);
    assert(saved_game.level_counts[4] > count);
    walk(16.30F, -38.30F, true);
    walk(10.40F, -37.80F, true);
    walk(10.40F, -33.30F, true);
    settle();
    check_standing("The hall is clear", 30, 37);
    check_events({180, 181, 182, 183}, {184});
}

// Two walls that break, with a trapdoor between them. The game removes the
// soldiers who come here once the player is through the second wall, so go
// round the trapdoor and do not wait for them.
void pass_trapdoor()
{
    break_wall(184, 0, 5.60F, -33.40F);
    walk(3.80F, -33.30F, true);
    check_standing("Through the first wall", 30, 39);
    check_events({184, 185}, {189, 205, 253});
    run_by(1.00F, -31.40F);
    run_by(-8.40F, -31.60F);
    check_events({189}, {205, 253});
    capture();
    break_wall(253, 1, -8.75F, -33.40F);
    walk(-10.20F, -33.40F, true);
    settle();
    check_standing("Through the second wall", 32, 49);
    check_events({253, 254}, {205});
    assert(std::none_of(std::begin(units), std::end(units), enemy));
}
} // namespace

void check_save_point()
{
    const bool streaming = stream_pictures;
    // A picture on every turn meets each state that these rooms draw with.
    stream_pictures = pictures_enabled();
    cross_yard();
    climb_ramp();
    if (pictures_enabled()) {
        check_pictures();
    }
    cross_hall();
    pass_trapdoor();

    // Stop within reach of the save object and face it. X there would save.
    const auto *object =
        std::find_if(std::begin(units), std::end(units), [](const Unit &u) {
            return u.family == UNIT_OBJECT && u.kind == 232 && !u.number;
        });
    assert(object != std::end(units) && object->stage == 32);
    walk(object->position[0], object->position[2] + 1.10F, true);
    settle();
    capture();
    check_standing("At the save point", 32, 49);
    // The save event wants the object within 1.5 meters and 105 degrees.
    const auto &front = player.matrices[0];
    const float facing =
        ((object->position[0] - player.position[0]) * front._31 +
         (object->position[2] - player.position[2]) * front._33) /
        reach(*object);
    assert(reach(*object) < 1.5F && facing > .5F &&
           std::abs(player.position[1] - object->position[1]) < .1F);
    check_events({441, 445}, {205, 443, 444});
    assert(!world_paused);
    if (pictures_enabled()) {
        check_pictures();
    }
    stream_pictures = streaming;
}
