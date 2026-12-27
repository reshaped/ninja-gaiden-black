#include "character/actions.h"
#include "character/blow.h"
#include "character/current.h"
#include "character/decision_block.h"
#include "character/file.h"
#include "character/info.h"
#include "character/links.h"
#include "character/move.h"
#include "character/rule.h"
#include "character/sense.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "character/strike.h"
#include "contact/contact.h"
#include "contact/strike.h"
#include "item/rule.h"
#include "item/table.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/part.h"
#include "unit/unit.h"

int unit_hit_by_find(HitBy *out, Unit *unit);

// carrier index or UNIT_NONE for a free slot
static inline unsigned char unit_carrier_at(unsigned short index)
{
    // @hack type: the test casts family to signed char and compares it with -1.
    // it can compare family with UNIT_NO_FAMILY directly
    if ((signed char)units[index].family == -1) {
        return UNIT_NONE;
    }
    return units[index].carrier;
}

// ignore Ryu's item hits on his partner during the airborne move in this slot
#define RYU_SKIP_PARTNER_SLOT 0x4c

void current_hit_by_find(void)
{
    CharacterState *state = current_state;
    state->hit_by.found = 0;
    state->hit_by.part = UNIT_WHOLE;
    state->hit_by.index = UNITS;
    state->hit_by.unit = 0;
    if (character_info_is_invulnerable(current_index)) {
        return;
    }
    HitBy found;
    if (unit_hit_by_find(&found, current_unit)) {
        state->hit_by = found;
        return;
    }
    for (int i = 0; i < state->linked.count; i++) {
        if (unit_hit_by_find(&found, state->linked.units[i])) {
            // @bug arithmetic: the fourth linked unit wraps the two-bit index
            // to zero. the hit then appears to land on the current unit
            found.part |= (i + 1) * LINKED_PART;
            state->hit_by = found;
            return;
        }
    }
}

// find the first hostile body or carried item hit. credit a hanging attacker to
// its host and an item to its carrier. return 0 and clear *out on a miss
int unit_hit_by_find(HitBy *out, Unit *unit)
{
    int i = 0;
    out->found = i;
    out->part = UNIT_WHOLE;
    out->index = UNITS;
    out->unit = 0;
    for (; i < CONTACT_PAIRS; i++) {
        ContactPair *pair = &unit->contacts[0].pairs[i];
        if (!pair->used) {
            continue;
        }
        unsigned char part = pair->own_part;
        unsigned short index = pair->other;
        Unit *hitter;
        if (index < UNITS) {
            if (units[index].family == UNIT_CHARACTER) {
                if (units[index].record < CHARACTERS) {
                    hitter = &units[index];
                } else {
                    hitter = 0;
                }
            } else {
                hitter = 0;
            }
        } else {
            hitter = 0;
        }
        if (hitter) {
            CharacterState *state = &character_states[hitter->record];
            if (state->hang.hung) {
                index = state->hang.index;
                if (index < UNITS && units[index].family == UNIT_CHARACTER &&
                    units[index].record < CHARACTERS) {
                    hitter = &units[index];
                } else {
                    hitter = 0;
                }
            }
        }
        if (hitter) {
            UnitHit *hit = unit_hit(index, STATE_BEFORE);
            int mode;
            if (!hit) {
                mode = HIT_TARGET_ALONE;
            } else {
                mode = hit->target_mode;
                // @bug logic: this excludes HIT_TARGET_BY_ITEM, so the chain
                // test below can only filter HIT_TARGET_EITHER
                if (mode != HIT_TARGET_ALONE && mode != HIT_TARGET_EITHER) {
                    continue;
                }
            }
            CharacterState *hitter_state = &character_states[hitter->record];
            if ((mode == HIT_TARGET_BY_ITEM || mode == HIT_TARGET_EITHER) &&
                !hitter_state->chain.chained) {
                continue;
            }
        } else if (index < UNITS) {
            Unit *carrier = 0;
            unsigned short carrier_index = 0;
            // @hack redundant: this test checks index again and casts the
            // family to a byte. the direct read is units[index].family
            if ((unsigned char)(index < UNITS ? units[index].family
                                              : UNIT_NO_FAMILY) == UNIT_ITEM) {
                // @hack redundant: unit_carrier_at checks whether this item
                // unit is free. units[index].carrier reads its carrier directly
                carrier_index = unit_carrier_at(index);
                carrier = character_in_range(carrier_index);
            }
            if (carrier) {
                UnitHit *hit = unit_hit(carrier_index, STATE_BEFORE);
                if (!hit) {
                    continue;
                }
                int mode = hit->target_mode;
                if (mode != HIT_TARGET_BY_ITEM && mode != HIT_TARGET_EITHER) {
                    continue;
                }
                if (carrier->kind == CHAR_RYU &&
                    unit_move_for_slot(carrier, RYU_SKIP_PARTNER_SLOT) ==
                        carrier->move &&
                    carrier->move_class == MOVE_CLASS_ALOFT &&
                    character_states[carrier->record].partner ==
                        current_index) {
                    continue;
                }
                index = carrier_index;
                hitter = carrier;
            }
        }
        if (!hitter) {
            continue;
        }
        if (unit_hit_kind(index) == STRIKE_KIND_NONE) {
            continue;
        }
        CharacterState *state = &character_states[hitter->record];
        if (state->defeat) {
            continue;
        }
        if (state->action == ACTION_INACTIVE) {
            continue;
        }
        unsigned char side = character_infos[hitter->record].side;
        CharacterInfo *info = &character_infos[unit->record];
        UnitHit *hit = unit_hit(index, STATE_BEFORE);
        int swap_sides = hit ? hit->unscaled : 0;
        if (swap_sides) {
            if (side == SIDE_PLAYER) {
                side = SIDE_FOE;
            } else {
                side = side == SIDE_FOE ? SIDE_PLAYER : SIDE_NEUTRAL;
            }
        }
        if (side == SIDE_NEUTRAL || info->side != side) {
            out->found = 1;
            out->part = part;
            out->index = index;
            out->unit = hitter;
            return 1;
        }
    }
    return 0;
}

// check this unit first, then its linked units. write the attacker index and
// the struck part encoded with LINKED_PART. return 0 without writing on a miss
int current_struck_by_find(unsigned short *index, unsigned char *part)
{
    int found = 0;
    CharacterInfo *info = current_info;
    // @hack redundant: the upper bound UNITS already excludes UNIT_NONE
    if (info->struck_by[0].unit != UNIT_NONE &&
        info->struck_by[0].unit < UNITS) {
        *index = info->struck_by[0].unit;
        *part = info->struck_by[0].part;
        found = 1;
    } else {
        CharacterState *state = current_state;
        for (int i = 0; i < state->linked.count; i++) {
            CharacterInfo *linked =
                &character_infos[state->linked.units[i]->record];
            if (linked->struck_by[0].unit != UNIT_NONE &&
                linked->struck_by[0].unit < UNITS) {
                *index = linked->struck_by[0].unit;
                // @bug arithmetic: the fourth linked unit wraps the two-bit
                // index to zero. its part then appears to belong to the current
                // unit
                *part = (i + 1) * LINKED_PART + linked->struck_by[0].part;
                found = 1;
                break;
            }
        }
    }
    return found;
}

void current_contact_find(void)
{
    CharacterState *state = current_state;
    Contact *contact = &state->contact;
    contact->kind = CONTACT_NONE;
    contact->part = UNIT_WHOLE;
    contact->part_key = 0;
    contact->word = 0;
    contact->index = UNITS;
    contact->unit = 0;
    // @hack redundant: clear the same kind again through state
    state->contact.kind = CONTACT_NONE;
    if (current_index == current_info->struck_by[0].unit) {
        contact->index = current_index;
        contact->kind = CONTACT_SELF;
        contact->unit = current_unit;
        return;
    }
    unsigned short index;
    unsigned char part;
    unsigned char part_key;
    unsigned char word;
    unsigned char partner;
    if (current_struck_by_find(&index, &part)) {
        contact->part = part;
        contact->kind = CONTACT_STRUCK;
        if (unit_rule_part_health(&part_key, &word, current_unit, part)) {
            contact->part_key = part_key;
            contact->word = word;
        }
        contact->index = index;
        contact->unit = &units[contact->index];
        if (current_unit->kind == CHAR_YOKU) {
            int item = item_class_id(contact->unit->kind);
            if (item == ITEM_KAEN_1 || item == ITEM_HYOGA_1 ||
                item == ITEM_SPARK_1 || item == ITEM_ONIBI) {
                contact->part_key = 0;
                contact->word = 0;
            }
        }
    } else if (item_unit_pair_partner(current_index, &partner)) {
        contact->index = partner;
        contact->kind = CONTACT_STRUCK;
        contact->unit = &units[contact->index];
    } else if (state->hit_by.found) {
        contact->kind = CONTACT_HIT;
        contact->part = state->hit_by.part;
        if (unit_rule_part_health(&part_key, &word, current_unit,
                                  contact->part)) {
            contact->part_key = part_key;
            contact->word = word;
        }
        contact->index = state->hit_by.index;
        contact->unit = state->hit_by.unit;
    }
}

void current_chain_counts_update(void)
{
    Unit *unit = current_unit;
    CharacterState *state = current_state;
    if (unit->motion_state == UNIT_MOTION_HELD &&
        state->decision.snapshot.unit_motion_state != UNIT_MOTION_HELD) {
        state->chain.turns++;
    }
    state->decision.snapshot.unit_motion_state = unit->motion_state;
    state->strike_continued = 0;
    unsigned char chained = 0;
    for (int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_ITEM &&
            current_index == unit_hang_root_index(units[i].carrier)) {
            chained |= units[i].move_subclass != ITEM_SUBCLASS_NO_STRIKE;
        }
    }
    if (state->decision.snapshot.chain_chained != chained) {
        if (chained) {
            state->chain.started++;
        } else {
            state->chain.ended++;
            state->chain.last_attacker = UNITS;
            int goes_on;
            if (unit_strike(current_index, &goes_on, 0, STATE_NOW) && goes_on) {
                state->strike_continued = 1;
            }
        }
        state->chain_open_steps = 0;
        state->chain_closed_steps = 0;
        state->chain_open_steps_kept = 0;
        state->chain_idle_steps = 0;
    }
    current_state->chain.chained = chained;
    unsigned char started = state->chain.started;
    unsigned char ended = state->chain.ended;
    if (started > ended) {
        count_step(&state->chain_open_steps);
        count_step(&state->chain_open_steps_kept);
    }
    if (ended > 0 && started == ended) {
        count_step(&state->chain_closed_steps);
    }
    if (started == ended) {
        count_step(&state->chain_idle_steps);
    }
    switch (state->contact.kind) {
    case CONTACT_SELF:
        state->chain.contacts++;
        break;
    case CONTACT_STRUCK:
        current_state->chain.last_attacker = state->contact.index;
        if (state->contact.unit->family == UNIT_ITEM &&
            state->contact.unit->carrier != UNIT_NONE) {
            state->chain.last_attacker = state->contact.unit->carrier;
        }
        break;
    }
}

void current_linked_collect(void)
{
    CharacterState *state = current_state;
    state->linked.count = 0;
    Unit **linked = state->linked.units;
    for (int i = 0; i < LINKED_UNITS; i++) {
        state->linked.indices[i] = UNITS;
        *linked++ = 0;
    }
    for (int i = 0; i < UNITS; i++) {
        if (current_index == i) {
            continue;
        }
        Unit *unit = character_in_range_signed(i);
        if (!unit) {
            continue;
        }
        CharacterState *other = &character_states[unit->record];
        if (other->hang.hung && current_index == other->hang.index) {
            state->linked.indices[state->linked.count] = i;
            state->linked.units[state->linked.count] = unit;
            if (++state->linked.count >= LINKED_UNITS) {
                return;
            }
        }
    }
}
