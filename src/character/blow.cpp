#include <math.h>
#include "character/actions.h"
#include "character/blow.h"
#include "character/current.h"
#include "character/decision_block.h"
#include "character/file.h"
#include "character/hold.h"
#include "character/info.h"
#include "character/input.h"
#include "character/keyed_record.h"
#include "character/links.h"
#include "character/move.h"
#include "character/move_rules.h"
#include "character/query.h"
#include "character/reaction.h"
#include "character/reset.h"
#include "character/rule.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "character/strike.h"
#include "character/strike_effects.h"
#include "character/targets.h"
#include "character/touch.h"
#include "character/transition.h"
#include "character/vitals.h"
#include "contact/strike.h"
#include "effect/kinds.h"
#include "game/pads.h"
#include "game/score.h"
#include "game/world.h"
#include "input/pad_queue.h"
#include "item/file.h"
#include "item/info.h"
#include "item/state.h"
#include "item/table.h"
#include "item/unit.h"
#include "item/use.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/matrix.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "save/saved_game.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/unit.h"

// the player's strike table groups items by class_id, in strike order
struct ItemStrike {
    unsigned short key; // the item's class_id. ITEM_NONE ends the table
    unsigned char kind;
    unsigned char level;
    unsigned short hit_cooldown;
    char pad_6[2];
    float scale;
};

float blow_loss_share(float power, float loss);
int contact_strike_kind(unsigned short attacker, ItemStrike **strike);
int item_unit_strike(ItemStrike **strike, unsigned short index);
void blow_make(Blow *to, unsigned short attacker, int kind, ItemStrike *strike);
unsigned char blow_stance(int owner, int move, int level);

// @hack spelling: duplicate the range checks instead of calling
// character_in_range
// @hack link: use __forceinline instead of inline to keep this helper inside
// current_blow_resolve
static __forceinline Unit *character_in_range_assigned(unsigned short index)
{
    Unit *unit;
    if (index < UNITS) {
        unit = character_at(index);
    } else {
        unit = 0;
    }
    return unit;
}

static inline unsigned short reaction_move(Reaction *reaction)
{
    if (!reaction) {
        return REACTION_NONE;
    }
    return reaction->move;
}

static inline unsigned char unit_carrier(unsigned short index)
{
    if (index >= UNITS) {
        return UNIT_NONE;
    }
    if (units[index].family == UNIT_NO_FAMILY) {
        return UNIT_NONE;
    }
    return units[index].carrier;
}

// maximum angle to a striker in front of the defender
#define STRUCK_AHEAD_SPREAD (ANGLE_TURN * 5 / 24)
#define TALLIED_PARRY_INVULNERABLE_STEPS 13

int current_blow_resolve(unsigned short *next)
{
    int result = 0;
    int dealt = 0;
    CharacterState *attacker_state = 0;
    ItemStrike *strike = 0;
    if (!current_state->contact.kind ||
        current_unit->move_class_before >= MOVE_CLASS_END ||
        current_state->defeat || current_state->action == ACTION_IGNORE_BLOWS ||
        current_state->blow.hit_cooldown) {
        return 0;
    }
    int attacker = current_attacker_index();
    Unit *attacker_unit = character_in_range_assigned(attacker);
    if (attacker_unit) {
        attacker_state = &character_states[attacker_unit->record];
        if ((attacker_state->dealt & DEALT_TOOK) &&
            attacker_state->dealt_action == ACTION_HOLD_HIT_OWNER) {
            return 0;
        }
    }
    int kind = contact_strike_kind(attacker, &strike);
    if (kind >= STRIKE_KIND_NONE) {
        return 0;
    }
    if (kind == STRIKE_KIND_STRUCK_AHEAD &&
        !unit_has_trait(current_unit, TRAIT_NOT_STRUCK_AHEAD)) {
        // @hack type: narrow attacker to unsigned short before indexing
        Unit *striker = &units[(unsigned short)attacker];
        Vector toward;
        // @hack spelling: copy the point and subtract each coordinate instead
        // of calling floats3_subtract
        vector_copy3(&toward, &striker->points[0]);
        toward.x -= current_unit->position[0];
        toward.y -= current_unit->position[1];
        toward.z -= current_unit->position[2];
        point_transform(&toward.x, &toward.x,
                        &current_state->heading_space_inverse);
        short angle = (short)(atan2(toward.x, toward.z) * RADIANS_TO_ANGLE);
        int off_ahead = ABS(angle);
        if (off_ahead <= STRUCK_AHEAD_SPREAD) {
            current_state->struck_ahead = 1;
            current_state->struck_ahead_steps =
                smoke_bomb_steps(saved_game.difficulty);
            current_state->struck_from.x = striker->position[0];
            current_state->struck_from.y = striker->position[1];
            current_state->struck_from.z = striker->position[2];
            matrix_copy(&current_state->struck_from_matrix,
                        &striker->matrices[0]);
        }
    }
    Blow blow;
    blow_make(&blow, attacker, kind, strike);
    if (current_state->blow.pending &&
        current_state->blow.wait_steps < blow.wait_steps) {
        return 0;
    }
    if (current_state->hold.state &&
        !unit_has_keyed_through_hold(blow.owner, current_unit,
                                     current_unit->move)) {
        return 0;
    }
    if (current_unit->kind == CHAR_RYU &&
        current_state->touch.state == TOUCH_IN_REACH &&
        (blow.stance == BLOW_STANCE_CHAIN_OPEN ||
         blow.stance == BLOW_STANCE_GUARD_FALLBACK) &&
        current_state->chain.started > 0 &&
        unit_hang_root_index(blow.owner) !=
            unit_hang_root_index(current_state->touch.unit)) {
        return 0;
    }
    // apply Ryu's strike override only to the root of his current target. the
    // first reaction and wait time already use the incoming strike kind
    Unit *owner = blow.owner_unit;
    unsigned short blow_attacker = blow.attacker;
    if (owner && owner->kind == CHAR_RYU && blow.owner != blow_attacker &&
        unit_of_kind_move_listed(owner, CHAR_RYU, owner->move,
                                 RYU_DELAYED_DEFEAT_MOVES)) {
        CharacterState *owner_state = &character_states[owner->record];
        if (owner_state->touch.state == TOUCH_IN_REACH &&
            current_index == unit_hang_root_index(owner_state->touch.unit)) {
            blow.kind = STRIKE_KIND_RYU_OVERRIDE;
        }
    }
    unsigned short move = reaction_move(blow.reaction);
    unsigned short initial_move = move;
    if (move == REACTION_NONE) {
        return 0;
    }
    unsigned char action;
    switch (move) {
    case REACTION_PARRY_IN_PLACE:
        move = MOVE_NONE;
        action = ACTION_PARRY;
        break;
    case REACTION_STAY:
        move = MOVE_NONE;
        action = ACTION_NONE;
        break;
    default:
        action = unit_move_action(current_unit, move);
        break;
    }
    if (move_event.effect == EFFECT_HIT) {
        switch (blow.stance) {
        case BLOW_STANCE_TENFOLD:
            move_event.effect = EFFECT_STRONG_HIT;
            break;
        case BLOW_STANCE_FIVEFOLD:
            move_event.effect = EFFECT_HEAVY_HIT;
            break;
        }
        switch (action) {
        case ACTION_SILENT_PARRY:
            move_event.effect = MOVE_EVENT_NONE;
            break;
        case ACTION_PARRY:
            move_event.effect = EFFECT_PARRY;
            break;
        case ACTION_TALLIED_PARRY_BY_MOVE:
        case ACTION_TALLIED_PARRY_BY_COMPONENT:
            move_event.effect = EFFECT_TALLIED_PARRY;
            if (current_index == 0) {
                player_invulnerable_steps_raise(
                    TALLIED_PARRY_INVULNERABLE_STEPS);
                reaction_tally_bonus();
            }
            break;
        case ACTION_FULL_PARRY_TURN:
        case ACTION_FULL_PARRY_NO_TURN:
            move_event.effect = EFFECT_FULL_PARRY;
            break;
        }
    }
    if (STRIKE_STARTS_SHOCK_ARCS(blow.kind)) {
        switch (move_event.effect) {
        case EFFECT_HIT:
        case EFFECT_STRONG_HIT:
        case EFFECT_HEAVY_HIT:
            move_event.effect = EFFECT_SHOCK_ARCS;
            break;
        }
    } else if (STRIKE_STARTS_BODY_PUFFS(blow.kind)) {
        switch (move_event.effect) {
        case EFFECT_HIT:
        case EFFECT_STRONG_HIT:
        case EFFECT_HEAVY_HIT:
            move_event.effect = EFFECT_BODY_PUFFS;
            break;
        }
    } else if (STRIKE_STARTS_HYOGA_PIECES(blow.kind)) {
        switch (move_event.effect) {
        case EFFECT_HIT:
        case EFFECT_STRONG_HIT:
        case EFFECT_HEAVY_HIT:
            move_event.effect = EFFECT_HYOGA_PIECES;
            break;
        }
    } else if (blow.kind == STRIKE_KIND_UFO) {
        switch (move_event.effect) {
        case EFFECT_HIT:
        case EFFECT_STRONG_HIT:
        case EFFECT_HEAVY_HIT:
            move_event.effect = EFFECT_UFO;
            break;
        }
    } else if (STRIKE_STARTS_OFFSET_EFFECT(blow.kind)) {
        switch (move_event.effect) {
        case EFFECT_HIT:
            move_event.effect = EFFECT_OFFSET_PUFF_HIT;
            break;
        case EFFECT_PARRY:
            move_event.effect = EFFECT_OFFSET_PARRY;
            break;
        case EFFECT_TALLIED_PARRY:
            move_event.effect = EFFECT_OFFSET_TALLIED_PARRY;
            break;
        }
    } else if (STRIKE_STARTS_PUFF_HIT(blow.kind)) {
        if (move_event.effect == EFFECT_HIT) {
            move_event.effect = EFFECT_PUFF_HIT;
        }
    }
    if (move_event.effect == EFFECT_PARRY) {
        if (!(action == ACTION_FULL_PARRY_TURN ||
              action == ACTION_FULL_PARRY_NO_TURN ||
              STRIKE_KEEPS_FULL_PARRY(blow.kind))) {
            move_event.effect = EFFECT_SMALL_PARRY;
        }
    } else if (move_event.effect == EFFECT_TALLIED_PARRY) {
        if (!(action == ACTION_FULL_PARRY_TURN ||
              action == ACTION_FULL_PARRY_NO_TURN ||
              STRIKE_KEEPS_FULL_PARRY(blow.kind))) {
            move_event.effect = EFFECT_SMALL_TALLIED_PARRY;
        }
    }
    if (blow.owner_unit && blow.owner_unit->kind == CHAR_ARIO &&
        (blow.kind == STRIKE_KIND_ARIO_NO_EFFECT_DELAYED ||
         blow.kind == STRIKE_KIND_ARIO_NO_EFFECT_FAST)) {
        move_event.effect = MOVE_EVENT_NONE;
    }
    move_event.unit = current_state->contact.index;
    move_event.part = current_state->contact.part;
    move_event_pending = move_event.effect;
    move_event_pending_unit = move_event.unit;
    move_event_pending_part = move_event.part;
    if (blow_attacker == 0) {
        switch (action) {
        case ACTION_SILENT_PARRY:
            move_event.rumble = RUMBLE_NONE;
            break;
        case ACTION_PARRY:
        case ACTION_FULL_PARRY_TURN:
        case ACTION_FULL_PARRY_NO_TURN:
        case ACTION_TALLIED_PARRY_BY_MOVE:
        case ACTION_TALLIED_PARRY_BY_COMPONENT:
            move_event.rumble =
                player_keyed_rumble(PLAYER_RUMBLE_CLASH, blow.move, blow.kind);
            break;
        default:
            move_event.rumble =
                player_keyed_rumble(PLAYER_RUMBLE_HIT, blow.move, blow.kind);
            break;
        }
    }
    move_event_rumble = move_event.rumble;
    if (current_index == 0) {
        switch (action) {
        case ACTION_SILENT_PARRY:
        case ACTION_PARRY:
        case ACTION_FULL_PARRY_TURN:
        case ACTION_FULL_PARRY_NO_TURN:
        case ACTION_TALLIED_PARRY_BY_MOVE:
        case ACTION_TALLIED_PARRY_BY_COMPONENT:
            break;
        default:
            if (move == MOVE_NONE && blow.stance != BLOW_STANCE_NONE) {
                Blow at_zero = blow;
                at_zero.stance = BLOW_STANCE_NONE;
                reaction_rumble = unit_move_rumble(
                    current_unit, reaction_move(unit_reaction_for_blow(
                                      &at_zero, current_unit, &at_zero)));
            } else {
                reaction_rumble = unit_move_rumble(current_unit, move);
            }
            break;
        }
    }
    if (action == ACTION_TAKE_HOLD) {
        hold_take_in_move(move, &current_state->hold, attacker);
        if (attacker_unit && blow.queue_restart) {
            unit_pad_queue_restart(attacker_unit);
        }
        return 0;
    }
    float scale = 1.0F;
    switch (action) {
    case ACTION_PARRY:
    case ACTION_FULL_PARRY_TURN:
    case ACTION_FULL_PARRY_NO_TURN:
    case ACTION_TALLIED_PARRY_BY_MOVE:
    case ACTION_TALLIED_PARRY_BY_COMPONENT:
        if (blow.hit_level) {
            scale = blow.scale;
        } else {
            scale = 0.0F;
        }
        break;
    case ACTION_SILENT_PARRY:
        scale = 0.0F;
        break;
    default:
        switch (blow.reaction->final_test & REACTION_FINAL_TEST_MASK) {
        case REACTION_FINAL_LEVEL_2:
        case REACTION_FINAL_LEVEL_4:
            scale = blow.scale;
            break;
        }
        break;
    }
    switch (blow.stance) {
    case BLOW_STANCE_TENFOLD:
        scale *= 10.0F;
        break;
    case BLOW_STANCE_FIVEFOLD:
        scale *= 5.0F;
        break;
    }
    if (move == MOVE_NONE) {
        float rate;
        if (unit_rule_loss_scale(current_unit, &rate)) {
            scale = rate * scale;
        }
    }
    float loss =
        blow_loss_rate(blow.owner, current_unit, blow.move, blow.item_class) *
        scale;
    if (0.0F != loss) {
        switch (current_state->contact.kind) {
        case CONTACT_STRUCK: {
            if (current_state->contact.unit->family != UNIT_ITEM) {
                break;
            }
            // for hits with a cooldown, Ryu and E_Ryu can use their slot 0
            // weapon's damage for an ITEM_HAND strike
            Unit *source = current_state->contact.unit;
            Unit *wielder = blow.owner_unit;
            if (blow.hit_cooldown && wielder &&
                (wielder->kind == CHAR_RYU || wielder->kind == CHAR_E_RYU) &&
                item_class_id(current_state->contact.unit->kind) == ITEM_HAND) {
                int item = character_infos[wielder->record].slot_items[0];
                for (int i = 0; i < UNITS; i++) {
                    Unit *unit = &units[i];
                    if (unit->family == UNIT_ITEM && item == unit->kind &&
                        blow.owner == item_unit_first_owner(i)) {
                        source = unit;
                        break;
                    }
                }
            }
            ItemInfo *info = &item_infos[source->record];
            float power = info->damage * info->damage_scale;
            if (item_unit_in_listed_move(current_state->contact.unit,
                                         wielder)) {
                loss = player_items_rate(ITEM_USE_SELF_CONTACT_LOSS) * loss;
            }
            // @bug logic: any nonzero remainder deals full item damage even
            // after a transfer. CONTACT_HIT applies only the remaining share
            if (0.0F != blow_loss_share(power, loss) &&
                current_state->contact.word < HEALTH_WORDS) {
                unit_item_hit_and_revive(current_unit, source,
                                         current_state->contact.word, loss);
                dealt = 1;
            }
            break;
        }
        case CONTACT_HIT: {
            float power = unit_hit_scale(attacker);
            float share = blow_loss_share(power, loss);
            if (0.0F != share && current_state->contact.word < HEALTH_WORDS) {
                unit_health_lose_and_revive(current_unit,
                                            current_state->contact.word,
                                            float_to_int(share * loss));
                dealt = 1;
            }
            break;
        }
        }
        // if a same-kind transfer keeps a nonzero share and the specified
        // health word just emptied, clear all health regardless of which part
        // took the hit
        if (dealt) {
            unsigned short taker_kind;
            unsigned char word;
            float kept;
            if (unit_rule_loss(0, current_unit, &taker_kind, &word, &kept, 0) &&
                taker_kind == current_unit->kind && word < HEALTH_WORDS &&
                0.0F != kept && current_info->health_before[word][0] != 0 &&
                current_info->health[word] == 0) {
                unit_health_set_all(current_unit, HEALTH_SET_EMPTY);
            }
        }
    }
    if (current_info->health_total == 0 && blow.stance != BLOW_STANCE_HOLD &&
        blow.stance != BLOW_STANCE_NO_HEALTH) {
        blow.stance = BLOW_STANCE_NO_HEALTH;
    }
    // damage can change the stance and select another move. keep the first
    // reaction if the move stays the same, even if a different record matched
    Blow revised = blow;
    revised.reaction = unit_reaction_for_blow(&revised, current_unit, &revised);
    unsigned short revised_move = reaction_move(revised.reaction);
    if (initial_move != revised_move) {
        blow = revised;
        move = revised_move;
        if (revised_move == REACTION_NONE) {
            return 0;
        }
        switch (move) {
        case REACTION_PARRY_IN_PLACE:
            move = MOVE_NONE;
            action = ACTION_PARRY;
            break;
        case REACTION_STAY:
            move = MOVE_NONE;
            action = ACTION_NONE;
            break;
        default:
            action = unit_move_action(current_unit, move);
            break;
        }
    }
    if (move != MOVE_NONE) {
        switch (action) {
        case ACTION_SILENT_PARRY:
        case ACTION_PARRY:
        case ACTION_FULL_PARRY_TURN:
        case ACTION_FULL_PARRY_NO_TURN:
        case ACTION_HOLD_HIT_OWNER:
        case ACTION_TALLIED_PARRY_BY_MOVE:
        case ACTION_TALLIED_PARRY_BY_COMPONENT:
            blow.wait_steps = 0;
            break;
        }
        switch (action) {
        case ACTION_SILENT_PARRY:
        case ACTION_PARRY:
        case ACTION_FULL_PARRY_TURN:
        case ACTION_FULL_PARRY_NO_TURN:
        case ACTION_TALLIED_PARRY_BY_MOVE:
        case ACTION_TALLIED_PARRY_BY_COMPONENT:
            break;
        default:
            if (blow.stance == BLOW_STANCE_GUARD) {
                blow.stance = BLOW_STANCE_DEFAULT;
            }
            break;
        }
        if (!blow.wait_steps) {
            *next = move;
            blow.pending = 0;
            current_state->blow_steps = 0;
            current_state->loss_carried = 0.0F;
        }
        result = 1;
    } else {
        blow.pending = 0;
    }
    blow.action = action;
    current_state->blow = blow;
    Unit *hitter = &units[blow.hitter];
    int starts_move = move != MOVE_NONE;
    switch (action) {
    case ACTION_SILENT_PARRY:
        break;
    case ACTION_PARRY:
    case ACTION_FULL_PARRY_TURN:
    case ACTION_FULL_PARRY_NO_TURN:
    case ACTION_TALLIED_PARRY_BY_MOVE:
    case ACTION_TALLIED_PARRY_BY_COMPONENT:
        unit_hit_sound_play(current_unit, hitter,
                            character_in_range_assigned(blow.owner),
                            HIT_SOUNDS_PARRIED, starts_move);
        break;
    default:
        unit_hit_sound_play(current_unit, hitter,
                            character_in_range_assigned(blow.owner),
                            HIT_SOUNDS_STRUCK, starts_move);
        break;
    }
    if (attacker_unit && blow.queue_restart) {
        unit_pad_queue_restart(attacker_unit);
    }
    switch (action) {
    case ACTION_SILENT_PARRY:
        break;
    case ACTION_PARRY:
    case ACTION_FULL_PARRY_TURN:
    case ACTION_FULL_PARRY_NO_TURN:
    case ACTION_TALLIED_PARRY_BY_MOVE:
    case ACTION_TALLIED_PARRY_BY_COMPONENT:
        if (attacker_unit) {
            attacker_state->dealt |= DEALT_PARRIED;
        }
        break;
    default:
        if (attacker_unit) {
            attacker_state->dealt |= DEALT_TOOK;
            if (move != MOVE_NONE) {
                attacker_state->dealt |= DEALT_MOVE;
            }
        }
        break;
    }
    if (attacker_unit) {
        if (dealt) {
            unit_blow_streak_add(attacker_unit);
        }
    } else if (dealt) {
        Unit *owner_unit = character_in_range_assigned(blow.owner);
        if (owner_unit) {
            unit_blow_streak_add(owner_unit);
        }
    }
    if (attacker_unit) {
        attacker_state->dealt_action = action;
        attacker_state->dealt_index = current_index;
        attacker_state->dealt_unit = current_unit;
    }
    return result;
}

// apply the RULE_KIND_LOSS_SHARE transfer immediately and return the remaining
// power. look for the specified kind on this unit, its carrier and its
// dependents before searching all active units
float blow_loss_share(float power, float loss)
{
    float result = power;
    Unit *taker = current_unit;
    unsigned char part_key;
    unsigned short taker_kind;
    unsigned char word;
    float kept;
    float taken;
    if (!unit_rule_loss(&part_key, taker, &taker_kind, &word, &kept, &taken)) {
        return power;
    }
    if (current_state->contact.part_key != part_key) {
        return power;
    }
    if (0.0F != taken && word < HEALTH_WORDS) {
        if (taker_kind != taker->kind) {
            Unit *found;
            if (current_hung_from(&found, taker_kind)) {
                taker = found;
            } else if (unit_hung_from_current(&found, taker_kind)) {
                taker = found;
            } else {
                taker = unit_of_kind_number(taker_kind, -1);
            }
        }
        if (taker) {
            unit_health_lose_and_revive(taker, word,
                                        float_to_int(taken * power * loss));
            result = kept * power;
        }
    }
    return result;
}

// return the strike kind or STRIKE_KIND_NONE. only item strikes set *strike
int contact_strike_kind(unsigned short attacker, ItemStrike **strike)
{
    int kind = STRIKE_KIND_NONE;
    if (attacker >= UNITS) {
        return STRIKE_KIND_NONE;
    }
    if (!current_state->contact.kind) {
        return STRIKE_KIND_NONE;
    }
    switch (units[attacker].family) {
    case UNIT_CHARACTER: {
        int found;
        switch (current_state->contact.kind) {
        case CONTACT_STRUCK:
            found = unit_strike_kind(attacker);
            if (found < STRIKE_KIND_NONE) {
                kind = found;
            }
            break;
        case CONTACT_HIT:
            found = unit_hit_kind(attacker);
            if (found < STRIKE_KIND_NONE) {
                kind = found;
            }
            break;
        }
        break;
    }
    case UNIT_ITEM:
        kind = item_unit_strike(strike, attacker);
        break;
    }
    return kind;
}

#define ITEM_STRIKES_TABLE 2

// return the item's strike kind and optionally its record. cap
// item_unit_strike_index at the last strike of its class. return
// STRIKE_KIND_NONE without writing if no record exists
int item_unit_strike(ItemStrike **strike, unsigned short index)
{
    Unit *unit = &units[index];
    int kind = STRIKE_KIND_NONE;
    if (unit->family != UNIT_ITEM) {
        return kind;
    }
    ItemStrike *strikes = 0;
    void **tables = (void **)unit_section(&units[0], UNIT_TABLES);
    if (tables) {
        strikes = (ItemStrike *)tables[ITEM_STRIKES_TABLE];
    }
    ItemStrike *at = strikes;
    if (!strikes) {
        return STRIKE_KIND_NONE;
    }
    int key = item_class_id(unit->kind);
    for (; at->key != ITEM_NONE; at++) {
        if (key == at->key) {
            int later = item_unit_strike_index(index);
            // @hack redundant: the loop already checks the count
            if (later >= 1) {
                while (at[1].key != ITEM_NONE && later >= 1 &&
                       key == at[1].key) {
                    at++;
                    later--;
                }
            }
            kind = at->kind;
            if (strike) {
                *strike = at;
            }
            break;
        }
    }
    return kind;
}

#define DEFAULT_HIT_COOLDOWN 15 // steps for a CONTACT_HIT without a duration
#define THROW_SLOWED_STEPS 3
#define WALL_PROBE_LOW (-0.5F)
#define WALL_PROBE_HIGH 5.0F
#define WALL_NEAR_DISTANCE 1.5F
#define NEAR_DISTANCE 1.5F

// build the hit from current contact. attacker must be a character or item.
// strike is the item's record or null
void blow_make(Blow *to, unsigned short attacker, int kind, ItemStrike *strike)
{
    Unit *attacker_unit = 0;
    int owner = UNITS;
    int move = MOVE_NONE;
    int item_class = ITEM_NONE;
    int level = 0;
    int chains_ended = 0;
    float scale = 1.0F;
    // @hack redundant: attacker < UNITS already excludes UNIT_NONE
    if (attacker != UNIT_NONE && attacker < UNITS) {
        owner = attacker;
        attacker_unit = &units[attacker];
        if (attacker_unit->family == UNIT_ITEM) {
            owner = item_unit_first_owner(attacker);
            move = item_states[attacker_unit->record].character_move;
            item_class = item_class_id(attacker_unit->kind);
        } else {
            move = attacker_unit->move_before;
            chains_ended = character_states[attacker_unit->record].chain.ended;
            item_class = item_class_id(
                character_infos[attacker_unit->record].slot_items[0]);
        }
    }
    int keyed_level;
    float keyed_scale;
    if (unit_keyed_loss(&keyed_level, owner, &keyed_scale, move,
                        chains_ended)) {
        level = keyed_level;
        scale = keyed_scale;
    }
    if (!level && strike) {
        level = strike->level;
        scale = strike->scale;
    }
    int hit_cooldown = unit_keyed_hit_cooldown(owner, move);
    if (!hit_cooldown && strike) {
        hit_cooldown = strike->hit_cooldown;
    }
    // this test ignores family, so ITEM_BEAM_01 also counts as CHAR_GAMOF.
    // CONTACT_HIT can still supply the default cooldown below
    if (attacker_unit->kind == CHAR_GAMOF && current_unit->kind == CHAR_DINO) {
        hit_cooldown = 0;
    }
    if (!hit_cooldown && current_state->contact.kind == CONTACT_HIT) {
        hit_cooldown = DEFAULT_HIT_COOLDOWN;
    }
    Blow blow;
    blow_reset(&blow);
    blow.kind = kind;
    blow.pending = 1;
    blow.taken = 1;
    blow.part = current_state->contact.part;
    blow.part_key = current_state->contact.part_key;
    blow.stance = blow_stance(owner, move, level);
    blow.unit_class = current_blow_class();
    blow.hit_level = level;
    blow.attacker_family = units[attacker].family;
    blow.hit_cooldown = hit_cooldown;
    blow.wait_steps = 2;
    blow.slowed_steps = THROW_SLOWED_STEPS;
    blow.hitter = current_state->contact.index;
    blow.attacker = attacker;
    blow.owner = owner;
    blow.move = move;
    blow.item_class = item_class;
    blow.scale = scale;
    blow.attacker_unit = attacker_unit;
    if (owner >= 0 && owner < UNITS && units[owner].family == UNIT_CHARACTER &&
        units[owner].record < CHARACTERS) {
        blow.owner_unit = &units[owner];
    } else {
        blow.owner_unit = 0;
    }
    blow_direction(&blow.direction, &blow);
    // the angle points back at the attacker. ahead and behind name where the
    // hit comes from, but the x sides name where it travels
    Vector way;
    point_transform_inline(&way.x, &blow.direction.x,
                           &current_state->body_space_inverse);
    float from_x = -way.x;
    int angle = (short)(atan2(from_x, -way.z) * RADIANS_TO_ANGLE);
    int off_ahead = ABS(angle);
    if (off_ahead >= ANGLE_TURN * 3 / 8) {
        blow.side = BLOW_SIDE_BEHIND;
    } else if (off_ahead >= ANGLE_TURN / 8) {
        if (from_x >= 0.0F) {
            blow.side = BLOW_SIDE_MINUS_X;
        } else {
            blow.side = BLOW_SIDE_PLUS_X;
        }
    } else {
        blow.side = BLOW_SIDE_AHEAD;
    }
    if (from_x >= 0.0F) {
        blow.face = BLOW_SIDE_MINUS_X;
    } else {
        blow.face = BLOW_SIDE_PLUS_X;
    }
    if (STRIKE_REACTS_IMMEDIATELY(blow.kind)) {
        blow.wait_steps = 0;
    } else if (STRIKE_WAITS_ONE_STEP(blow.kind)) {
        blow.wait_steps = 1;
    }
    if (unit_has_trait(current_unit, TRAIT_BLOW_WALL)) {
        Vector point;
        float distance;
        unit_class_point(&point.x, current_unit, 0, MOVE_CLASS_ALOFT);
        if (wall_probe(&point, &blow.direction, &distance, WALL_PROBE_LOW,
                       WALL_PROBE_HIGH, ANGLE_TURN / 6)) {
            blow.wall = BLOW_WALL_NEAR;
            if (!(WALL_NEAR_DISTANCE > distance)) {
                blow.wall = BLOW_WALL_FAR;
            }
        }
    }
    int carrier = unit_carrier(current_state->contact.index);
    if (carrier != UNIT_NONE) {
        vector_subtract(&way, &current_state->decision.snapshot.unit_point,
                        &units[carrier].positions[1]);
    } else {
        vector_subtract(&way, &current_state->decision.snapshot.unit_point,
                        &current_state->contact.unit->positions[1]);
    }
    if (vector_length(&way) < NEAR_DISTANCE) {
        blow.near = 1;
    }
    // @bug logic: a character hit uses its record as an item index.
    // an unrelated item can make the hit count as self-inflicted
    // @hack type: truncate the contact index to one byte
    if (current_index ==
        item_states[units[(unsigned char)current_state->contact.index].record]
            .owner) {
        blow.own = 1;
    }
    if (blow.attacker_unit->family == UNIT_CHARACTER) {
        if (unit_pressed(blow.attacker_unit, PAD_KEY_JUMP)) {
            blow.jump_recent = 1;
        }
        if (unit_pressed(blow.attacker_unit, PAD_KEY_SPECIAL_ATTACK)) {
            blow.special_attack_recent = 1;
        }
        if (unit_slot_pressed(blow.attacker_unit, 0)) {
            blow.slot_0_recent = 1;
        }
    }
    blow.reaction = unit_reaction_for_blow(&blow, current_unit, &blow);
    blow.items = move_items;
    *to = blow;
}

#define STRIKE_NOT_BETWEEN_CHAINS(state)                                       \
    (!(state)->chain.started ||                                                \
     (state)->chain.started > (state)->chain.ended ||                          \
     ((state)->chain.started == (state)->chain.ended &&                        \
      unit_strike_goes_on(current_index)))

// guard window after the chain ends
#define CHAIN_CLOSED_STEPS 6
#define CHAIN_CLOSED_STEPS_LONG 13
#define BRIEF_HOLD_STEPS 14 // threshold for a brief guard press, in steps

// defender's stance against this owner and move
unsigned char blow_stance(int owner, int move, int level)
{
    unsigned char stance = BLOW_STANCE_DEFAULT;
    if (current_state->hold.state) {
        stance = BLOW_STANCE_HOLD;
    } else if (!current_info->health_total) {
        stance = BLOW_STANCE_NO_HEALTH;
    } else {
        // @hack spelling: keep the cases out of numeric order
        switch (current_state->blow_stance_rule) {
        case STANCE_RULE_TENFOLD:
            stance = BLOW_STANCE_TENFOLD;
            break;
        case STANCE_RULE_BEFORE_CHAIN:
            if (!current_state->chain.started) {
                stance = BLOW_STANCE_BEFORE_CHAIN;
            }
            break;
        case STANCE_RULE_USE_11:
            stance = BLOW_STANCE_11;
            break;
        case STANCE_RULE_OUTSIDE_CHAIN_GAP:
            if (STRIKE_NOT_BETWEEN_CHAINS(current_state)) {
                stance = BLOW_STANCE_CHAIN_OPEN;
            }
            break;
        case STANCE_RULE_CHAIN_OPEN:
            stance = BLOW_STANCE_CHAIN_OPEN;
            break;
        case STANCE_RULE_FIRST_THEN_CHAIN:
            if (!current_state->chain.started) {
                stance = BLOW_STANCE_CHAIN_OPEN;
            } else if (STRIKE_NOT_BETWEEN_CHAINS(current_state)) {
                stance = BLOW_STANCE_CHAIN_CONTINUE;
            }
            break;
        case STANCE_RULE_CHAIN_CONTINUE:
        case STANCE_RULE_FORCE_CHAIN_CONTINUE:
            stance = BLOW_STANCE_CHAIN_CONTINUE;
            break;
        case STANCE_RULE_USE_GUARD_FALLBACK:
            stance = BLOW_STANCE_GUARD_FALLBACK;
            break;
        case STANCE_RULE_POST_CHAIN_GUARD:
            if (!current_state->chain.started ||
                current_state->chain.started > current_state->chain.ended) {
                stance = BLOW_STANCE_GUARD_FALLBACK;
                break;
            }
            if (current_state->chain.started == current_state->chain.ended &&
                unit_strike_goes_on(current_index)) {
                stance = BLOW_STANCE_GUARD_FALLBACK;
                break;
            }
            if (current_state->chain.started == current_state->chain.ended) {
                int component = item_component(current_info->slot_items[0]);
                if (((component == ITEM_COMPONENT_CHECK_BOKUX ||
                      component == ITEM_COMPONENT_CHECK_SLOT) &&
                     current_state->chain_closed_steps <
                         CHAIN_CLOSED_STEPS_LONG) ||
                    current_state->chain_closed_steps < CHAIN_CLOSED_STEPS) {
                    if (transition_guard_held) {
                        stance = BLOW_STANCE_GUARD;
                    } else {
                        stance = BLOW_STANCE_GUARD_FALLBACK;
                    }
                }
            }
            break;
        case STANCE_RULE_GUARD:
        case STANCE_RULE_FORCE_GUARD:
            stance = BLOW_STANCE_GUARD;
            break;
        case STANCE_RULE_GUARD_IF_HELD:
            if (!current_state->blow.pending &&
                current_held(PAD_KEY_GUARD, 1)) {
                stance = BLOW_STANCE_GUARD;
            }
            break;
        case STANCE_RULE_GUARD_OR_FALLBACK:
            if (!current_state->blow.pending &&
                current_held(PAD_KEY_GUARD, 1)) {
                stance = BLOW_STANCE_GUARD;
            } else {
                stance = BLOW_STANCE_GUARD_FALLBACK;
            }
            break;
        case STANCE_RULE_BY_COMPONENT:
            stance = BLOW_STANCE_BY_COMPONENT;
            break;
        }
        if (stance == BLOW_STANCE_DEFAULT) {
            if ((!current_state->blow.pending && !current_state->hold.state &&
                 transition_guard_held) ||
                (unit_has_keyed_stance(owner, move) &&
                 !unit_touch_reaches_current(owner))) {
                stance = BLOW_STANCE_GUARD;
            }
        }
        if (stance == BLOW_STANCE_GUARD || stance == BLOW_STANCE_BEFORE_CHAIN) {
            if ((level & HIT_LEVEL_BREAKS_GUARD) &&
                current_state->blow_stance_rule != STANCE_RULE_FORCE_GUARD) {
                stance = BLOW_STANCE_DEFAULT;
            }
        } else if (stance == BLOW_STANCE_CHAIN_CONTINUE) {
            if ((level & HIT_LEVEL_BREAKS_CHAIN_CONTINUE) &&
                current_state->blow_stance_rule !=
                    STANCE_RULE_FORCE_CHAIN_CONTINUE) {
                stance = BLOW_STANCE_DEFAULT;
            }
        }
    }
    if (current_unit->kind == CHAR_RYU) {
        // @bug logic: a brief press just sets guard again
        if (stance == BLOW_STANCE_GUARD &&
            unit_key_item_allows(current_unit, ITEM_USE_BRIEF_GUARD) &&
            current_held(PAD_KEY_GUARD, 1) &&
            !current_held(PAD_KEY_GUARD, BRIEF_HOLD_STEPS)) {
            stance = BLOW_STANCE_GUARD;
        }
        // @bug logic: the second hold test returns ITEM_M_BLT_10 or ITEM_NONE.
        // both are nonzero, so this shortcut never runs
        // @hack redundant: CHAR_RYU tested again inside the CHAR_RYU branch
        if (current_unit->kind == CHAR_RYU && !current_state->blow.pending &&
            !current_state->hold.state &&
            current_slot_held(SLOT_MATCH_ITEM, 1, ITEM_M_BLT_10) &&
            !current_slot_held(SLOT_MATCH_ITEM, BRIEF_HOLD_STEPS,
                               ITEM_M_BLT_10)) {
            return BLOW_STANCE_BY_COMPONENT;
        }
    }
    return stance;
}
