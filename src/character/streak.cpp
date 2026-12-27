#include "character/blow.h"
#include "character/current.h"
#include "character/keyed_record.h"
#include "character/query.h"
#include "character/state.h"
#include "game/score.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// one charge bonus per streak_bonus flag. moves in both lists pay 5,000 points.
// those in BONUS_MOVES alone pay 2,000
#define BONUS_MOVES 0x45
#define GREATER_BONUS_MOVES 0x80

void unit_blow_streak_add(Unit *unit)
{
    CharacterState *dealer = &character_states[unit->record];
    if (!dealer->streak_on) {
        dealer->streak_on = 1;
        dealer->streak = 0;
    }
    if (dealer->streak < STREAK_MOST) {
        dealer->streak++;
    }
    CharacterState *struck = current_state;
    dealer->streak_steps = STREAK_STEPS;
    dealer->streak_index = current_index;
    dealer->streak_unit = current_unit;
    struck->decision.struck_streak = dealer->streak;
    struck->decision.struck_owner = struck->blow.owner;
    struck->decision.struck_move = struck->blow.move;
    struck->decision.struck_item_class = struck->blow.item_class;
    if (current_info->health_total == 0) {
        float rate = unit_keyed_struck_rate(struck->decision.struck_owner,
                                            struck->decision.struck_move);
        if (rate > struck->decision.struck_rate) {
            struck->decision.struck_rate = rate;
        }
    }
    if (dealer->decision.streak_bonus &&
        unit_of_kind_move_listed(unit, CHAR_RYU, struck->decision.struck_move,
                                 BONUS_MOVES)) {
        if (unit_of_kind_move_listed(unit, CHAR_RYU,
                                     struck->decision.struck_move,
                                     GREATER_BONUS_MOVES)) {
            blow_tally_bonus_5000();
        } else {
            blow_tally_bonus_2000();
        }
        dealer->decision.streak_bonus = 0;
    }
}
