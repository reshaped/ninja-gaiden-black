#include "disc_picture.h"
#include "disc_input.h"
#include "transition_observer.h"
#include "character/current.h"
#include "character/file.h"
#include "character/info.h"
#include "character/move.h"
#include "character/reaction.h"
#include "character/transition.h"
#include "game/pads.h"
#include "game/play.h"
#include "game/world.h"
#include "map/map.h"
#include "map/play.h"
#include "unit/kinds.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace
{
// Observe the result before transition_choose clears the current program's
// requests. Only the game can consume the queue or dispatch a reaction.
struct Hit {
    unsigned turn{};
    unsigned target = UNITS;
    unsigned record{}, number{}, health{}, idle{}, motion{};
    ContactStrike contact{};
    Matrix pose{};
    unsigned attack{}, follow{}, resolved{};
    bool sensed{};

    void remember_contact()
    {
        for (unsigned i = 1; i < UNITS; ++i) {
            const auto &unit = units[i];
            if (unit.family != UNIT_CHARACTER || unit.kind != CHAR_GENIN) {
                continue;
            }
            for (const auto &strike : unit.contacts[0].strikes) {
                if (!strike.used || strike.carrier != 0) {
                    continue;
                }
                assert(target == UNITS && strike.striker < UNITS);
                assert(units[strike.striker].family == UNIT_ITEM);
                assert(units[strike.striker].carrier == 0);
                assert(unit.record < CHARACTERS);
                target = i;
                record = unit.record;
                number = unit.number;
                contact = strike;
                health = character_infos[record].health_total;
                idle = unit.move;
                motion = unit.motion;
                pose = unit.matrices[UNIT_OWN_MATRICES];
                assert(!character_states[record].blow.pending);
                break;
            }
        }
    }

    void observe(int common, const unsigned char *const *slot,
                 unsigned short move)
    {
        assert(task_current == play_tasks[0].task &&
               tasks[task_current].function == play_task);
        auto &unit = units[current_index];
        assert(current_unit == &unit &&
               current_state == &character_states[unit.record] &&
               current_info == &character_infos[unit.record]);
        if (common) {
            return;
        }
        if (turn == 22 && target < UNITS && !current_index) {
            // By the first actor's first choice, even the later actor has
            // already sensed the contact made by last turn's contact task.
            const auto &s = character_states[record];
            assert(s.contact.kind == CONTACT_STRUCK &&
                   s.contact.index == contact.striker);
            assert(s.contact.unit == &units[contact.striker] &&
                   !s.blow.pending);
            assert(character_infos[record].health_total == health);
            sensed = true;
        }
        if (current_index == 0 && (turn == 13 || turn == 26) &&
            move != MOVE_NONE) {
            assert(current_state->pad == player_pads[0]);
            const auto &q = play_pads[current_state->pad].queue;
            assert(transition_key_taken && q.head != q.tail &&
                   q.events[q.head].key == PAD_KEY_ATTACK);
            if (turn == 13) {
                assert(unit.move == 115 && move == 431);
                ++attack;
            } else {
                assert(unit.move == 431 && move == 432);
                ++follow;
            }
        } else if (current_index == target && turn == 22 &&
                   current_state->blow.pending && !resolved) {
            const auto &blow = current_state->blow;
            assert(sensed && blow.taken && blow.wait_steps == 2 &&
                   move == MOVE_NONE);
            assert(blow.hitter == contact.striker && blow.owner == 0 &&
                   blow.owner_unit == &units[0]);
            assert(current_info->health_total + 80 == health);
            assert(!transition_key_taken && move_event.effect == 34);
            ++resolved;
        } else {
            return;
        }
        auto **lists = static_cast<unsigned char ***>(
            unit_section(&unit, UNIT_TRANSITIONS));
        assert(lists && unit.move_class == 0 && lists[1]);
        unsigned index = 0;
        while (lists[1][index] && lists[1] + index != slot) {
            ++index;
        }
        assert(lists[1][index] && index == (turn == 13   ? 74U
                                            : turn == 26 ? 76U
                                                         : 0U));
        std::printf("Turn %u unit %u list 1 program %u returned %u, effect %d, "
                    "key taken %d, health %u, pending %u\n",
                    turn, current_index, index, move, move_event.effect,
                    transition_key_taken, current_info->health_total,
                    current_state->blow.pending);
    }

    void after_step()
    {
        const auto &unit = units[target];
        assert(unit.family == UNIT_CHARACTER && unit.record == record &&
               unit.number == number);
        const auto &s = character_states[record];
        const auto &info = character_infos[record];
        const auto &player = character_states[units[0].record];
        assert(info.health_total + 80 == health);
        if (turn == 22) {
            assert(resolved == 1 && info.health_total_before[0] == health);
            const auto &prior = unit.contacts[1].strikes;
            bool same = false;
            for (const auto &strike : prior) {
                if (strike.used && strike.striker == contact.striker &&
                    strike.carrier == 0 &&
                    strike.carrier_move == contact.carrier_move &&
                    strike.striker_move == contact.striker_move) {
                    same = true;
                }
            }
            assert(same && player.dealt_index == target &&
                   player.dealt_unit == &unit);
            assert((player.dealt & (DEALT_TOOK | DEALT_MOVE)) ==
                   (DEALT_TOOK | DEALT_MOVE));
        } else {
            assert(info.health_total_before[0] == info.health_total);
        }
        if (turn <= 23) {
            assert(unit.move == idle && s.blow.pending &&
                   s.blow.wait_steps == 23 - turn);
        } else {
            assert(!s.blow.pending && s.blow.reaction &&
                   unit.move == s.blow.reaction->move);
            assert(unit.move != idle && unit.motion != motion);
            if (turn == 25) {
                assert(std::memcmp(&pose, &unit.matrices[UNIT_OWN_MATRICES],
                                   sizeof(pose)));
                for (auto x : unit.matrices[UNIT_OWN_MATRICES].m) {
                    assert(std::isfinite(x));
                }
                std::printf("Unit %u took %u damage, reacted with move %u and "
                            "motion %u\n",
                            target, health - info.health_total, unit.move,
                            unit.motion);
            }
        }
    }
};
thread_local Hit *watch;
} // namespace

void check_encounter(bool combo)
{
    Hit hit;
    assert(!watch && !ngb::observe_transition);
    watch = &hit;
    ngb::observe_transition = [](int common, const unsigned char *const *slot,
                                 unsigned short move) {
        watch->observe(common, slot, move);
    };
    const auto &player = units[0];
    const auto &pad = play_pads[player_pads[0]];
    for (hit.turn = 1; hit.turn <= 36; ++hit.turn) {
        XINPUT_GAMEPAD sample{};
        const auto turn = hit.turn;
        if (turn == 1 || (combo && (turn == 13 || turn == 25))) {
            sample.bAnalogButtons[2] = 255; // X
        }
        if (pictures_enabled() && (turn == 1 || turn == 21 || turn == 26)) {
            picture_begin(turn);
        }
        device_step(sample);
        assert(play_step_ran && player_control);
        if (turn == 12) {
            assert(player.move == 115);
        }
        if (turn == 13) {
            assert(hit.attack == unsigned(combo) &&
                   player.move == (combo ? 431 : 115));
            assert(pad.queue.head == pad.queue.tail);
        }
        if (turn == 21) {
            hit.remember_contact();
            assert((hit.target != UNITS) == combo);
        }
        if (combo && turn >= 22 && turn <= 26) {
            hit.after_step();
        }
        if (combo && turn == 25) {
            assert(pad.pressed & PAD_X);
            assert(pad.queue.head != pad.queue.tail &&
                   pad.queue.events[pad.queue.head].key == PAD_KEY_ATTACK);
            assert(!hit.follow);
        }
        if (combo && turn == 26) {
            assert(!(pad.pressed & PAD_X) && pad.queue.head == pad.queue.tail);
            assert(hit.follow == 1 && player.move == 432);
        }
        if (!combo && turn == 26) {
            assert(player.move == 0 && !hit.resolved && !hit.follow);
        }
    }
    ngb::observe_transition = nullptr;
    watch = nullptr;
    if (pictures_enabled()) {
        check_pictures();
    }
    std::printf(
        "Controller %s, combo starts %u, delayed blows %u, follow-ups %u\n",
        combo ? "X X X" : "X", hit.attack, hit.resolved, hit.follow);
}
