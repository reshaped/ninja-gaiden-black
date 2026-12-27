#include "disc_input.h"
#include "disc_link.h"
#include "disc_picture.h"
#include "disc_walk.h"
#include "observed.h"
#include "system/main.h"
#include "pack_bindings.h"
#include "event/action_codes.h"
#include "save/saved_game.h"
#include "map/play.h"
#include "map/file.h"
#include "probe_observer.h"
#include "camera/view.h"
#include "character/info.h"
#include "character/move.h"
#include "character/state.h"
#include "collision/probe.h"
#include "collision/query.h"
#include "event/event.h"
#include "game/play.h"
#include "game/world.h"
#include "map/map.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/unit.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>

namespace
{
const auto &player = units[0];
// The two doors and the chest of stage 29.
constexpr unsigned short openings[] = {14, 15, 218};

// Snapshot only the IDs used by the latest stage triangle probe on this
// controller turn. A stage in the file cache may have no active pieces.
struct Piece {
    unsigned stage, part;
    bool operator==(const Piece &) const = default;
};

struct Probe {
    std::array<Piece, PLACED_MESHES> bound{};
    std::array<Piece, QUERY_HITS> kept{};
    std::array<float, 4> sphere{};
    int count{}, hits{};

    bool on_neighbour() const
    {
        return hits && std::all_of(kept.begin(), kept.begin() + hits,
                                   [](Piece p) { return p == Piece{28, 5}; });
    }

    void check() const
    {
        bool origin = false, destination = false;
        std::fprintf(stderr, "Stage %u room %u, bound", player.stage,
                     player.room);
        for (int i = 0; i < count; ++i) {
            const auto p = bound[i];
            std::fprintf(stderr, " %u.%u", p.stage, p.part);
            origin |= p.stage == 27;
            destination |= p == Piece{28, 5};
        }
        std::fprintf(stderr, ", %d hits on", hits);
        for (int i = 0; i < hits; ++i) {
            if (!i || kept[i] != kept[i - 1]) {
                std::fprintf(stderr, " %u.%u", kept[i].stage, kept[i].part);
            }
        }
        const auto &rest = character_states[player.record].surroundings;
        std::fprintf(stderr, ", supported %u at %.3f, player %.3f\n",
                     rest.found, rest.rest_point.y, player.position[1]);
        assert(origin && destination && on_neighbour());
        assert(rest.found && rest.rest_unit == UNIT_NONE);
    }
};
thread_local Probe probe;

void observe(const Unit *unit, const float *sphere, const PlacedMesh *pieces,
             int count, const unsigned char *indexes,
             const unsigned char *parts, int hits)
{
    if (unit != &player) {
        return;
    }
    assert(count >= 0 && count <= PLACED_MESHES && hits >= 0 &&
           hits <= QUERY_HITS);
    std::copy_n(sphere, probe.sphere.size(), probe.sphere.begin());
    probe.count = count;
    probe.hits = hits;
    for (int i = 0; i < count; ++i) {
        probe.bound[i] = {stages[pieces[i].index].id, pieces[i].part};
    }
    for (int i = 0; i < hits; ++i) {
        probe.kept[i] = {stages[indexes[i]].id, parts[i]};
    }
}

// This is the terminal operation of a separate disposable fixture. No
// game frame resumes after the fixture removes the neighbouring stage.
void check_residency()
{
    assert(route_end == RouteEnd::Support && player.stage == 27);
    probe.check();
    const auto live = probe;
    auto repeat = [&] {
        Vector points[QUERY_HITS], normals[QUERY_HITS];
        float depths[QUERY_HITS];
        unsigned short surfaces[QUERY_HITS];
        Matrix corners[QUERY_HITS];
        probe.count = probe.hits = 0;
        auto hits =
            probe_sphere_stage_triangles(&units[0], live.sphere.data(), points,
                                         normals, depths, surfaces, corners);
        assert(probe.count && probe.hits == hits);
        return hits;
    };

    placed_meshes_collect_pieces();
    assert(repeat() == live.hits);
    probe.check();
    assert(probe.count == live.count);
    for (int i = 0; i < probe.count; ++i) {
        assert(probe.bound[i] == live.bound[i]);
    }

    auto slot = stage_find(28);
    assert(slot < STAGES && stages[slot].used && stages[slot].collision);
    stage_unload(&stages[slot]);
    placed_meshes_collect_pieces();
    assert(stage_find(28) == STAGE_NONE && !repeat());
    std::fprintf(stderr, "Isolated removal, bound");
    bool origin = false;
    for (int i = 0; i < probe.count; ++i) {
        auto p = probe.bound[i];
        std::fprintf(stderr, " %u.%u", p.stage, p.part);
        assert(p.stage != 28);
        origin |= p.stage == 27;
    }
    std::fprintf(stderr, ", %d hits\n", probe.hits);
    assert(origin);
}

} // namespace

// The fights end at different places. Read only the current position and
// camera to choose a controller direction, as in the comparison recording.
static XINPUT_GAMEPAD tilt(float x, float z, float length)
{
    XINPUT_GAMEPAD sample{};
    const auto *v = camera_matrices.view.m;
    float heading = std::atan2(x - player.position[0], z - player.position[2]) -
                    std::atan2(v[2], v[10]);
    sample.sThumbLY = test_stick(std::lround(length * std::cos(heading)));
    sample.sThumbLX = test_stick(std::lround(-length * std::sin(heading)));
    return sample;
}

// The button that cuts. X also opens a door or a chest that stands in reach,
// and a soldier can back the player into one. A press still counts a few turns
// later, so look further than the reach.
unsigned cut_button()
{
    const bool opens =
        std::any_of(std::begin(units), std::end(units), [](const Unit &u) {
            return u.family == UNIT_OBJECT &&
                   std::find(std::begin(openings), std::end(openings),
                             u.kind) != std::end(openings) &&
                   std::hypot(u.position[0] - player.position[0],
                              u.position[2] - player.position[2]) < 3;
        });
    return opens ? 3 : 2; // Y or X
}

namespace
{
// Every turn of a walk, a jump or a kick goes through here, so that a crossing
// under way can check it.
struct Crossing;
Crossing *crossing{};
void turn(const XINPUT_GAMEPAD &sample);
} // namespace

// Tilt toward a point as someone playing would. Within a meter tilt halfway, so
// that the player walks. At a run the player needs more room to turn and can
// circle the point.
//
// Let go for one turn when the camera cuts. The game reads a stick that stays
// tilted through a cut by the old camera for half a second. A tilt already
// aimed by the new camera would then send the player somewhere else, often back
// across the line where the camera cuts.
XINPUT_GAMEPAD head_for(float x, float z)
{
    static thread_local unsigned last;
    static thread_local float before;
    const auto *v = camera_matrices.view.m;
    const float now = std::atan2(v[2], v[10]);
    const unsigned turn = system_state.frame_count;
    const bool cut = turn == last + 1 && std::cos(now - before) < .98F;
    last = turn;
    before = now;
    if (cut) {
        return {};
    }
    const float distance =
        std::hypot(x - player.position[0], z - player.position[2]);
    return tilt(x, z, distance < 1 ? 64 : 127);
}

// Go to a point by the live camera. Stop there, when the game takes control
// away, or once two seconds of pushing have brought the player no nearer.
bool steer(float x, float z, bool careful)
{
    float nearest = INFINITY;
    for (unsigned stuck = 0; player_control && stuck < 120; ++stuck) {
        const auto distance =
            std::hypot(x - player.position[0], z - player.position[2]);
        if (distance < .18F) {
            return true;
        }
        if (distance < nearest - .01F) {
            nearest = distance;
            stuck = 0;
        }
        turn(careful ? head_for(x, z) : toward(x, z));
    }
    return false;
}

// Let go until the player has stood still for a third of a second in a world
// that goes on. The game can hold the world for any number of turns while it
// loads, so those count only for the wait.
void settle()
{
    const link_test::Wait wait("end to the hold on the world");
    float height = player.position[1];
    for (unsigned turns = 0, still = 0; still < 20; turns += !world_paused) {
        if (turns >= 600) {
            link_test::print_state("Never still");
        }
        assert(turns < 600);
        wait.check();
        turn({});
        const bool rests = character_states[player.record].surroundings.found &&
                           std::abs(player.position[1] - height) < .001F;
        still = rests && !world_paused ? still + 1 : 0;
        height = player.position[1];
    }
}

// Go to a point and arrive there. The player can run in circles round a point
// that is nearer than a turn is wide, or end a fight behind a crate. Stop then
// and set off again, and cut through what does not let the player move at all.
void walk(float x, float z, bool careful)
{
    for (unsigned tries = 1; tries <= 6; ++tries) {
        const float from[2]{player.position[0], player.position[2]};
        if (steer(x, z, careful)) {
            if (tries > 1) {
                std::printf("Reached %.2f %.2f on try %u\n", x, z, tries);
            }
            return;
        }
        std::fprintf(stderr,
                     "Missed %.2f %.2f, at %.3f %.3f %.3f, stage %u room %u, "
                     "move %u, control %u\n",
                     x, z, player.position[0], player.position[1],
                     player.position[2], player.stage, player.room, player.move,
                     player_control);
        assert(player_control);
        const bool blocked = std::hypot(from[0] - player.position[0],
                                        from[1] - player.position[2]) < .3F;
        settle();
        for (unsigned i = 0; blocked && i < 36; ++i) {
            XINPUT_GAMEPAD cut{};
            cut.bAnalogButtons[cut_button()] = i % 12 ? 0 : 255;
            turn(cut);
        }
    }
    assert(!"The player never arrived");
}

namespace
{
// Tilt along a heading on the ground whatever the camera does. A run that meets
// a wall at the wrong slant goes up it and not along it, or the other way
// round.
XINPUT_GAMEPAD along(float x, float z, bool jump)
{
    auto sample = toward(player.position[0] + x, player.position[2] + z);
    sample.bAnalogButtons[0] = jump ? 255 : 0; // A
    return sample;
}

// Tilt that way for some turns, or until a move begins.
void push(float x, float z, bool jump, unsigned turns,
          unsigned short move = MOVE_NONE)
{
    for (unsigned i = 0; i < turns && player.move != move; ++i) {
        turn(along(x, z, jump));
    }
}

// Run up a wall and kick off it. Stand and face the wall first, because a jump
// in the middle of a turn meets it at a slant. From there on, take each step
// when the player's move shows that the last one happened.
void kick_off(float x, float z, unsigned short kick)
{
    constexpr unsigned short run_up = 306;
    settle();
    push(x, z, false, 4);
    settle();
    push(x, z, false, 16);
    push(x, z, true, 6);
    push(x, z, false, 40, run_up);
    assert(player.move == run_up);
    push(x, z, false, 14);
    push(-x, -z, true, 8, kick);
    assert(player.move == kick);
}

// Two walls of the shaft face each other. Kick off the first to the second and
// kick back over the rim.
void kick_walls()
{
    constexpr unsigned short meet = 287, kick_back = 299;
    constexpr float x = .81F, z = -.58F;
    kick_off(x, z, 296);
    push(-x, -z, false, 40, meet);
    assert(player.move == meet);
    push(-x, -z, false, 4);
    push(x, z, true, 8, kick_back);
    assert(player.move == kick_back);
    push(x, z, true, 8);
}

// Say who was left and where, when a fight outlasts its limit.
void print_fight(unsigned event)
{
    std::fprintf(stderr, "Event %u still in state %d\n", event,
                 events[event].state);
    for (const auto &u : units) {
        if (u.family == UNIT_CHARACTER && u.record < CHARACTERS) {
            std::fprintf(stderr,
                         "  unit %d kind %d health %d move %d stage %u room %u "
                         "at %.2f %.2f %.2f, %.2f from the player\n",
                         int(&u - units), u.kind,
                         character_infos[u.record].health_total, u.move,
                         u.stage, u.room, u.position[0], u.position[1],
                         u.position[2],
                         std::hypot(u.position[0] - player.position[0],
                                    u.position[2] - player.position[2]));
        }
    }
}

void fight(unsigned event, bool pursue, unsigned first = 1)
{
    assert(events[event].state != EVENT_SPENT);
    float from[2]{player.position[0], player.position[2]};
    unsigned blocked = 0, missed = 0, around = 0, idle = 0;
    int health = 0;
    float side = 1, start[2]{};
    for (unsigned i = first; events[event].state != EVENT_SPENT; ++i) {
        const Unit *foe = nullptr;
        float distance = 0;
        int left = 0;
        for (const auto &u : units) {
            if (u.family != UNIT_CHARACTER || u.kind != CHAR_GENIN ||
                u.record >= CHARACTERS ||
                character_infos[u.record].health_total <= 0) {
                continue;
            }
            left += character_infos[u.record].health_total;
            float d = std::hypot(u.position[0] - player.position[0],
                                 u.position[2] - player.position[2]);
            if (!foe || d < distance) {
                distance = d;
                foe = &u;
            }
        }
        // A cut landed, or another soldier came.
        if (left != health) {
            health = left;
            missed = idle = 0;
        }
        if (++idle > 1800) {
            print_fight(event);
        }
        assert(idle <= 1800);
        // Cuts carry the player forward, unless something is in the way. After
        // a few that hit nobody, get closer first. After a dozen, a wall may
        // stand between the two. Go two meters sideways to get round it, and
        // the other way the next time. The player finishes the last cut first.
        if (missed > 12) {
            missed = blocked = 0;
            around = 180;
            side = -side;
            start[0] = player.position[0];
            start[1] = player.position[2];
        }
        const bool closer = missed > 3;
        const bool chase =
            foe && pursue && (around || distance > (closer ? 1.2F : 1.8F));
        XINPUT_GAMEPAD sample{};
        if (chase) {
            const float x = foe->position[0] - player.position[0];
            const float z = foe->position[2] - player.position[2];
            sample = around ? toward(player.position[0] - side * z,
                                     player.position[2] + side * x)
                            : toward(foe->position[0], foe->position[2]);
        }
        // Breakable objects can stand between the two. After a second without
        // getting anywhere, cut through as someone playing would.
        if (!chase || std::hypot(from[0] - player.position[0],
                                 from[1] - player.position[2]) > .3F) {
            from[0] = player.position[0];
            from[1] = player.position[2];
            blocked = 0;
        } else {
            ++blocked;
        }
        if (foe && !around && i % 12 == 1 &&
            (!pursue || distance < (closer ? 1.4F : 2.1F) || blocked > 60)) {
            sample.bAnalogButtons[cut_button()] = 255;
            ++missed;
        }
        device_step(sample);
        if (around &&
            (--around == 0 || std::hypot(start[0] - player.position[0],
                                         start[1] - player.position[2]) > 2)) {
            around = 0;
        }
        assert(player.family == UNIT_CHARACTER &&
               character_infos[player.record].health_total > 0);
    }
    std::printf("Event %u spent, stage %u, health %d\n", event, player.stage,
                character_infos[player.record].health_total);
}

struct Crossing {
    unsigned caught{}, swung{}, released{}, crossed{}, resumed{};
    bool pole_picture{};

    Crossing()
    {
        crossing = this;
    }
    ~Crossing()
    {
        crossing = nullptr;
    }

    void press(unsigned frames, int forward = 0, int right = 0,
               bool jump = false)
    {
        for (unsigned i = 0; i < frames; ++i) {
            step(test_sample(forward, right, jump));
        }
    }

    void step(const XINPUT_GAMEPAD &sample)
    {
        auto previous = player.stage;
        auto move = player.move;
        const auto position = player.positions[0];
        probe.count = probe.hits = 0;
        if (pictures_enabled() &&
            ((swung && !pole_picture) || (crossed && !resumed))) {
            picture_begin(system_state.frame_count + 1);
            pole_picture = true;
        }
        device_step(sample);
        const auto &state = character_states[player.record];
        if (move != player.move) {
            if (player.move == 1149) {
                const auto &target = state.hold_target;
                assert(target.found && target.kind == OBJECT_CLASS_POLE &&
                       target.unit < UNITS);
                const auto &pole = units[target.unit];
                assert(pole.family == UNIT_OBJECT &&
                       pole.kind == SOBJ_POLE_HIT);
                ++caught;
            }
            if (player.move == 1145) {
                assert(caught && state.hold_target.found);
                ++swung;
            }
            if (player.move == 1146) {
                assert(swung);
                ++released;
            }
        }
        if (player.stage != previous) {
            assert(released && previous == 27 && player.stage == 28 &&
                   player.room == 5);
            probe.check();
            ++crossed;
        } else if (crossed && !resumed) {
            probe.check();
            assert(std::hypot(position.x - player.position[0],
                              position.z - player.position[2]) > .001F);
            ++resumed;
        }
    }
};

void turn(const XINPUT_GAMEPAD &sample)
{
    if (crossing) {
        crossing->step(sample);
    } else {
        device_step(sample);
    }
}
} // namespace

XINPUT_GAMEPAD toward(float x, float z)
{
    return tilt(x, z, 127);
}

void check_crossing()
{
    // The combo check already supplied the first 36 physical samples.
    fight(30, false, 37);
    assert(player.stage == 27);
    Crossing route;
    route.press(50);
    walk(19.10F, -9.30F);
    route.press(40);
    walk(17.60F, -8.30F);
    route.press(38);
    // Jump at the wall beside the gap and run along it. A late wall contact
    // needs more than the first recording's 31 samples. Release A while still
    // running along the wall.
    push(-.99F, .16F, true, 41);
    assert(player.move == 308);
    route.press(40);
    assert(player.stage == 27 && player.room == 4 && player.position[1] > 13 &&
           character_states[player.record].surroundings.found);
    walk(8.53F, -2.98F);
    push(-.85F, .53F, true, 31);
    route.press(23);
    route.press(16, 0, 0, true);
    route.press(80);
    assert(route.caught == 1 && route.swung == 1 && route.released == 1);
    assert(player.stage == 27 && player.room == 7);

    // Kick off the wall up to the ledge behind.
    assert(!ngb::observe_stage_probe);
    ngb::observe_stage_probe = observe;
    walk(-1.6F, 2.8F);
    walk(-3.2F, 1.5F);
    kick_off(-.87F, .5F, 299);
    push(.87F, -.5F, false, 40);
    settle();
    assert(player.stage == 27 && player.position[1] > 17);
    steer(-1, -1.2F);
    for (int i = 0; i < 100; ++i) {
        turn(along(-.2F, -.98F, false));
        if (route_end == RouteEnd::Support && player.stage == 27 &&
            probe.on_neighbour() &&
            character_states[player.record].surroundings.found) {
            check_residency();
            ngb::observe_stage_probe = nullptr;
            return;
        }
    }
    assert(route_end != RouteEnd::Support);
    ngb::observe_stage_probe = nullptr;
    assert(route.crossed == 1 && route.resumed == 1 &&
           events[64].state == EVENT_SPENT);
    route.press(59);
    if (pictures_enabled()) {
        picture_begin(system_state.frame_count + 1);
    }
    route.press(1);
    fight(71, true);
    if (pictures_enabled()) {
        check_pictures();
    }
    assert(map_current == 0 && player.stage == 28 &&
           events[70].state == EVENT_SPENT);
}

// Adapted from shaft_original at 544fda5. The camera turns as the second
// encounter ends, so steer into the shaft and aim the kicks by heading.
void check_fortress()
{
    auto hold = [](int frames) {
        for (int i = 0; i < frames; ++i) {
            device_step({});
        }
    };
    auto capture = [] {
        if (pictures_enabled()) {
            picture_begin(system_state.frame_count + 1);
        }
    };
    settle();
    walk(13.70F, -12.70F);
    steer(12.80F, -13.90F);
    // The second wall is uneven, and a kick that meets one of its bumps lands
    // too low. This line misses them.
    walk(12.30F, -14.56F);
    kick_walls();
    settle();
    capture();
    hold(1);
    assert(player.stage == 28 && player.room == 6 && player.position[1] >= 23 &&
           character_states[player.record].surroundings.found);
    std::puts("Two wall kicks, landed in stage 28 room 6");

    // Round the rim and enter the authored camera sequence.
    walk(15.60F, -13.80F);
    // The corner can deflect the player sideways. Check that the player
    // reached the far side of the rim before turning toward the camera cue.
    steer(13.90F, -11.80F);
    assert(player.stage == 28 && player.room == 6 &&
           player.position[2] > -12.3F);
    steer(12.10F, -10.70F);
    steer(8.40F, -11.20F);
    assert(!player_control && events[81].state == EVENT_IDLE);
    fight(83, true);
    assert(events[81].state == EVENT_SPENT && player_control);
    hold(60);
    walk(0, -9.50F);
    walk(-4, -14.50F);
    walk(-6, -16.50F);
    walk(-6, -26.72F);
    walk(.32F, -26.84F);

    const auto *door =
        std::find_if(std::begin(units), std::end(units), [](const Unit &u) {
            return u.family == UNIT_OBJECT && u.kind == 14 && !u.number;
        });
    assert(door != std::end(units) && door->stage == 29 && door->room == 26);
    unsigned blocked = 0;
    for (int i = 0; i < 240 && blocked < 24; ++i) {
        if (blocked == 23) {
            capture();
        }
        device_step(toward(door->position[0], door->position[2]));
        if (std::hypot(door->position[0] - player.position[0],
                       door->position[2] - player.position[2]) < .8F) {
            ++blocked;
            assert(player.room == 24 &&
                   std::abs(player.position[1] - door->position[1]) < .01F);
        }
        assert(player.stage == 28 && player.position[2] < door->position[2] &&
               player_control);
    }
    assert(blocked == 24 && events[104].state == EVENT_IDLE);
    XINPUT_GAMEPAD x{};
    x.bAnalogButtons[2] = 255;
    for (int i = 0; i < 3; ++i) {
        device_step(x);
    }
    assert(!player_control && events[104].state != EVENT_IDLE);
    unsigned transitions = 0;
    for (int i = 0; i < 120; ++i) {
        auto before = player.stage;
        if (i == 119) {
            capture();
        }
        device_step({});
        assert(map_current == 0);
        if (before != player.stage) {
            assert(before == 28 && player.stage == 29 && player.room == 26 &&
                   player.move == 32);
            ++transitions;
        }
    }
    assert(transitions == 1 && player_control && player.stage == 29 &&
           character_states[player.record].surroundings.found);
    const auto &spawn = events[104];
    assert(spawn.state == EVENT_SPENT &&
           spawn.actions[1] == EVENT_ACTION_TIME &&
           spawn.actions[3] == EVENT_ACTION_POINTS_FREE_ALL &&
           spawn.actions[5] == 16);
    const auto *points = ngb::map_event_list(reinterpret_cast<Pack *>(map_file),
                                             spawn.actions[4], 16, 4);
    assert(points[0] && points[4] && points[8] && !points[12]);
    for (unsigned number : {133U, 134U, 135U}) {
        assert(std::count_if(
                   std::begin(units), std::end(units), [&](const Unit &u) {
                       return u.family == UNIT_CHARACTER &&
                              u.kind == CHAR_GENIN && u.number == number &&
                              u.record < CHARACTERS &&
                              character_infos[u.record].health_total > 0;
                   }) == 1);
    }
    std::printf("Door blocked %u turns, X opened stage 29, event 104 used "
                "three of four points at %#x\n",
                blocked, spawn.actions[4]);
    assert(!saved_game.level_counts[2]);
    fight(106, true);
    assert(saved_game.level_counts[2] == 1 && player.stage == 29 &&
           map_current == 0);
    if (pictures_enabled()) {
        check_pictures();
    }
}
