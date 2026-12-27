#include "flash_step.h"
#include "air.h"
#include "areas.h"
#include "flash_step_hooks.h"
#include "ink.h"
#include "numbers.h"
#include "sounds.h"
#include "view.h"
#include "character/current.h"
#include "character/heading.h"
#include "character/info.h"
#include "character/move.h"
#include "character/query.h"
#include "character/state.h"
#include "game/pads.h"
#include "input/pad.h"
#include "math/angle.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "sound_output.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>

namespace ngb::flash
{
namespace
{
// One clock, and nothing that the game keeps itself.
thread_local Departure now;
thread_local Counts total;
thread_local SearchObserver observer;
// Whether the button is down, and whether it was on the last step.
thread_local bool down, down_before;
// A press that he has not left on yet.
struct Press {
    int steps; // that it may still wait
    std::optional<Way> aim; // the newest since then
};
thread_local std::optional<Press> press;
// Which way he is to face if there is no opponent.
thread_local Way ahead;
// The stick has been held since it aimed, at this angle of the pad.
struct HeldStick {
    bool held = false;
    int angle = 0;
};
thread_local HeldStick stick;
// What the camera does on this step.
enum class Lead {
    none, // its own
    leads, // it goes ahead of him
    holds, // leave the game in control and check the view on arrival
};
thread_local Lead camera_does;
// Steps since he left, for the camera. It can still be on its way back when the
// step is over, so nothing stops this.
thread_local int shot_age;
// The menu can switch off the mark while a jump is still finishing.
thread_local bool enabled;
// From breaking off an attack or a throw in the air until the fall that follows
// ends.
thread_local std::optional<Flight> flight;
// keep the original jump so a canceled attack can lead into another
thread_local unsigned short jump = MOVE_NONE;

bool is_away()
{
    return now.phase == Phase::gone || now.phase == Phase::placed;
}

// How fast he is to fall on, upward.
float fall()
{
    return flight ? flight->fall : 0;
}

// End the step early and give him back all that is his.
void interrupt(Refusal why)
{
    sounds_stop();
    body_restore(fall());
    now.phase = Phase::idle;
    flight.reset();
    camera_does = Lead::none;
    ++total.interrupted;
    total.why = why;
    stick = {};
    press.reset();
}

void lose_player()
{
    if (is_away()) {
        body_lost();
    }
    sounds_stop();
    down_before = down;
    press.reset();
    stick = {};
    camera_does = Lead::none;
    now.phase = Phase::idle;
    flight.reset();
    air_stands();
    jump = MOVE_NONE;
}

// Where the stick points in the world, by the sum that the game does when he
// next acts.
std::optional<Way> stick_way()
{
    auto &state = character_states[units[0].record];
    const auto &pad = play_pads[state.pad];
    if (pad.stick_length < aim_length) {
        return {};
    }
    const int heading =
        pad.stick_angle +
        matrix_view_heading(&state.heading_space, state.view_mode);
    const Vector front = {0, 0, 1, 0};
    Vector way;
    matrix_push(&state.heading_space);
    matrix_rotate_y(short(heading));
    matrix_current_transform_direction(&way.x, &front.x);
    matrix_pop(1);
    const float length = std::hypot(way.x, way.z);
    if (!(length > 0)) {
        return {};
    }
    return Way{way.x / length, way.z / length};
}

// He goes to the first of these whom he can get to.
void plan(const std::vector<Foe> &foes, Fallback fallback, Search search)
{
    SearchCost cost;
    now.landing =
        landing_find(foes, ahead, fallback, observer ? &cost : nullptr);
    if (observer) {
        observer(search, cost);
    }
    now.foe.reset();
    if (!foes.empty()) {
        now.foe = foes[now.landing ? now.landing->target : 0];
    }
    // A camera that does not go with him could lose him there.
    if (now.landing && !view_follows() &&
        !view_holds({now.landing->at.x, landing_feet(*now.landing),
                     now.landing->at.z})) {
        now.landing = landing_stay(now.foe, ahead);
    }
}

// Put him where the second plan has him.
void put_down()
{
    auto &to = *now.landing;
    body_put(to);
    if (to.grounded && body_is_aloft()) {
        // He has no move to stand in, so he hangs there as high as he was.
        to.grounded = false;
        to.at.y = units[0].positions[0].y;
    }
}

// Whether the camera can go along to where he will be seen.
bool plan_shot()
{
    std::optional<Place> foe;
    // One whom he only looks at need not be in the picture.
    if (now.foe && now.landing->at_foe()) {
        const auto &at = units[now.foe->unit].positions[0];
        foe = Place{at.x, at.y, at.z};
    }
    const auto &from = units[0].positions[0];
    return view_shot_plan({from.x, from.y, from.z}, *now.landing,
                          foe ? &*foe : nullptr,
                          landing_feet(*now.landing) + head_height,
                          now.landing->grounded ? 0 : body_climb());
}

void hold_stick()
{
    const auto &pad = play_pads[character_states[units[0].record].pad];
    const int turned = short(pad.stick_angle - stick.angle);
    stick.held &= pad.stick_length >= PAD_STICK_TILTED &&
                  std::abs(turned) < ANGLE_TURN / 8;
    if (stick.held && now.age >= shown_at) {
        body_let_go_of_stick();
    }
    stick.held &= now.age < held_stick_until;
}

// Whether something else has the player now, so that no press is meant for him.
bool taken_over(Refusal reason)
{
    return reason != Refusal::none && reason != Refusal::held;
}

// He is whole, but the camera and what he can do in his fall still follow his
// last step. What has the player now has these two as well.
void end_follow_through(Refusal reason)
{
    if (taken_over(reason)) {
        camera_does = Lead::none;
        flight.reset();
    }
}

// A press of this step takes the place of one that waits. While it waits the
// aim may still change.
void read_button(bool hears)
{
    const bool pressed = down && !down_before;
    down_before = down;
    if (!hears || character_states[units[0].record].pad >= PAD_PORTS) {
        press.reset();
        return;
    }
    if (body_is_aloft() && air_allows() == Refusal::spent) {
        if (pressed) {
            ++total.refused;
            total.why = Refusal::spent;
        }
        press.reset();
        return;
    }
    if (pressed) {
        press = {body_is_aloft() ? waits_aloft : waits_on_ground, {}};
    }
    if (press) {
        if (const auto aim = stick_way()) {
            press->aim = aim;
        }
    }
}

// Why he cannot leave on this step.
Refusal departure_refusal()
{
    const auto why = body_departure_refusal();
    return why == Refusal::none && body_is_aloft() ? air_allows() : why;
}

void step()
{
    if (!body_is_player()) {
        lose_player();
        return;
    }
    ++shot_age;
    if (now.phase != Phase::idle) {
        ++now.age;
    }
    const auto interruption = body_interruption_reason();
    read_button(!taken_over(interruption));
    if (!is_away()) {
        end_follow_through(interruption);
        // He landed, attacked or was hit. That move owns him now.
        if (flight && units[0].move != flight->rest) {
            flight.reset();
        }
        if (body_stands()) {
            air_stands();
            jump = MOVE_NONE;
        } else if (body_is_aloft() &&
                   units[0].move_subclass == MOVE_SUBCLASS_DEFAULT && !flight) {
            air_jumps();
            jump = units[0].move;
        }
    }
    if (is_away()) {
        const bool waits = now.phase == Phase::gone || body_keeps_move();
        if (interruption != Refusal::none || (waits && !body_is_away())) {
            interrupt(interruption);
            return;
        }
        if (now.age < shown_at) {
            body_keep_hidden(now.age == placed_at);
            hold_stick();
            if (now.age == placed_at) {
                // The world went on without him, so look again. It is this
                // opponent or none.
                if (now.foe && !foe_is_same(*now.foe)) {
                    now.foe.reset();
                }
                plan(now.foe ? std::vector{*now.foe} : std::vector<Foe>{},
                     Fallback::nearby, Search::arrival);
                // His destination may have closed since he left.
                if (!now.landing) {
                    now.landing = landing_stay(now.foe, ahead);
                }
                put_down();
                body_protect();
                if (!body_is_aloft()) {
                    flight.reset();
                }
                if (!body_keeps_move()) {
                    const auto rest = body_rest(fall());
                    if (flight) {
                        flight->rest = rest;
                    }
                }
                now.phase = Phase::placed;
            }
            return;
        }
        body_show();
        ink_return();
        ++total.returned;
        now.phase = Phase::back;
        // The game can also cut by itself. The camera can have gone to where an
        // opponent was, or have lost him before.
        const auto &at = units[0].positions[0];
        if (camera_does != Lead::none && view_follows() && !view_cut() &&
            !view_sees({at.x, landing_feet(*now.landing), at.z})) {
            view_restart();
        }
    }
    if (now.phase == Phase::back) {
        hold_stick();
    }
    if (now.phase == Phase::back && now.age >= leaves_again_at) {
        now.phase = Phase::idle;
    }
    // The steps until this one is over do not count as a wait.
    if (!press || now.phase == Phase::back) {
        return;
    }
    auto why = departure_refusal();
    if (why == Refusal::none) {
        ahead = press->aim.value_or(facing());
        plan(foes_choose(press->aim), Fallback::none, Search::departure);
        if (now.landing && now.landing->in_place()) {
            // Returning to the start is only useful after he has left.
            press.reset();
            ++total.refused;
            total.why = Refusal::no_place;
            return;
        }
        if (!now.landing) {
            why = Refusal::no_place;
        }
    }
    if (why != Refusal::none) {
        if (!press->steps--) {
            press.reset();
            ++total.refused;
            total.why = why;
        }
        return;
    }
    press.reset();
    if (body_is_aloft()) {
        air_left();
        if (!body_move_goes_on()) {
            flight = Flight{MOVE_NONE, jump, body_fall()};
        }
    }
    const auto &pad = play_pads[character_states[units[0].record].pad];
    stick = {pad.stick_length >= PAD_STICK_TILTED, pad.stick_angle};
    camera_does = !view_follows() ? Lead::none
                  : plan_shot()   ? Lead::leads
                                  : Lead::holds;
    sounds_leave(now.landing->at, total.left ? shot_age : cue_recovery);
    shot_age = 0;
    ink_leave();
    body_leave();
    ++total.left;
    now.phase = Phase::gone;
    now.age = 0;
}

// Once a step, before any unit acts.
void turn()
{
    sounds_step();
    step();
    // The map may not run before the next one.
    areas_forget();
}

// An event may just have asked for a scene, another map or a screen. Make him
// whole before the game answers it.
void guard()
{
    areas_close(is_away());
    if (!body_is_player()) {
        if (is_away()) {
            lose_player();
        }
        return;
    }
    const auto interruption = body_interruption_reason();
    if (!is_away()) {
        end_follow_through(interruption);
    } else if (interruption != Refusal::none) {
        interrupt(interruption);
    }
}

// The game's own fall allows no attack in the air. After a step that broke off
// an attack it is the rest of his jump, so what he could do out of that he
// still can. It ends with the fall.
int stands_for(int list)
{
    return flight && current_unit == &units[0] && now.phase != Phase::gone &&
           units[0].move == flight->rest && flight->launch != MOVE_NONE &&
           unit_move_listed(&units[0], flight->launch, list);
}

void lead(Vector *point, int subject)
{
    if (!subject && camera_does == Lead::leads && view_follows()) {
        view_shot_fly(*point, shot_age);
    }
}

// Once a step, after the camera's.
void draw()
{
    if (now.phase != Phase::idle && camera_does != Lead::none && view_cut()) {
        view_drop_trail();
    }
    if (stick.held && now.phase != Phase::idle && camera_does != Lead::none) {
        view_keep_stick(now.age);
    }
    ink_queue(now.phase, now.age);
}

void meter(const QuadVertex *cap)
{
    if (enabled) {
        ink_meter(cap, shot_age, now.phase != Phase::idle);
    }
}

constexpr FlashStepHooks hooks = {turn,         guard,          area_near_point,
                                  area_in_box,  area_in_volume, area_in_room,
                                  area_on_line, stands_for,     lead,
                                  draw,         meter};
} // namespace

void turn_on()
{
    enabled = true;
    if (ngb::flash_step) {
        return;
    }
    std::fputs("Flash Step is on. It is not part of the original game.\n",
               stderr);
    sounds_ready();
    ngb::flash_step = &hooks;
}

void turn_off()
{
    enabled = false;
    press.reset();
    down = down_before = false;
    // let the game show him again and finish any interrupted jump
    if (now.phase != Phase::idle || flight || air_allows() == Refusal::spent) {
        return;
    }
    lose_player();
    areas_forget();
    add_sound(nullptr);
    ngb::flash_step = nullptr;
}

void button(bool is_down)
{
    down = is_down;
}

const Departure &departure()
{
    return now;
}

const Counts &counts()
{
    return total;
}

void observe_searches(SearchObserver watch)
{
    observer = watch;
}
} // namespace ngb::flash
