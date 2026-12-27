// targets remember up to four weapons and their carriers' moves. this keeps a
// swing that leaves a target and meets it again in the same move from counting
// twice. contact_strike_is_new covers unbroken contact

#include "character/info.h"
#include "character/query.h"
#include "character/state.h"
#include "character/vitals.h"
#include "collision/probe.h"
#include "contact/contact.h"
#include "contact/strike.h"
#include "contact/mark.h"
#include "contact/settle.h"
#include "contact/task.h"
#include "item/info.h"
#include "map/map.h"
#include "map/play.h"
#include "math/vector.h"
#include "stage/collision.h"
#include "stage/piece.h"
#include "unit/unit.h"

#define KNOWN_STRIKERS 4

struct KnownStriker {
    Unit *striker; // null for none
    // the item's own move if it has no carrier
    unsigned short carrier_move;
    char pad_6[2];
};

bool strike_is_blocked(Unit *striker, unsigned char struck_index, Unit *struck,
                       unsigned char striker_index);
void invulnerable_steps_count_down(void);
void known_strikers_prune(unsigned char index);
void new_striker_note(unsigned char index, Unit *unit);
bool contact_strike_is_new(int index, Unit *unit);
void contact_strike_add(Unit *striker, unsigned char striker_index,
                        unsigned char striker_part, Unit *struck,
                        unsigned char struck_part, const Vector *point,
                        const Vector *push);

KnownStriker known_strikers[UNITS][KNOWN_STRIKERS];

MarkListAge mark_list_ages[UNITS][CONTACT_LISTS];

unsigned char contact_off[UNITS];

void contact_strike_pass(void)
{
    unsigned char striker_indexes[UNITS];
    unsigned char struck_indexes[UNITS];
    unsigned char striker_count = 0;
    unsigned char struck_count = 0;
    unsigned char striker_part = UNIT_WHOLE;
    unsigned char struck_part = UNIT_WHOLE;
    invulnerable_steps_count_down();
    for (unsigned char i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_NO_FAMILY) {
            continue;
        }
        const unsigned char &record = unit->record;
        int defeated = 0;
        if (unit->family == UNIT_CHARACTER && record < CHARACTERS) {
            defeated = character_states[record].defeat != DEFEAT_NONE;
        }
        if (defeated == 1) {
            continue;
        }
        if (contact_off[i] & CONTACT_OFF_STRIKE) {
            continue;
        }
        if (unit_contact_ops(unit, CONTACT_LIST_STRIKE)) {
            striker_indexes[striker_count++] = i;
        }
        if (unit_contact_ops(unit, CONTACT_LIST_STRUCK)) {
            struck_indexes[struck_count++] = i;
        }
    }
    for (unsigned char n = 0; n < struck_count; n++) {
        unsigned char struck_index = struck_indexes[n];
        Unit *struck = &units[struck_index];
        int *struck_ops = unit_contact_ops(struck, CONTACT_LIST_STRUCK);
        known_strikers_prune(struck_index);
        for (unsigned char k = 0; k < striker_count; k++) {
            unsigned char striker_index = striker_indexes[k];
            Unit *striker = &units[striker_index];
            if (struck_index == striker_index) {
                continue;
            }
            // @hack redundant: neither index can equal UNIT_NONE
            if (struck->carrier != UNIT_NONE &&
                striker_index == struck->carrier) {
                continue;
            }
            if (striker->carrier != UNIT_NONE &&
                struck_index == striker->carrier) {
                continue;
            }
            int *striker_ops = unit_contact_ops(striker, CONTACT_LIST_STRIKE);
            if (striker->family == UNIT_ITEM &&
                struck->family == UNIT_CHARACTER &&
                item_infos[striker->record].side ==
                    character_infos[struck->record].side) {
                continue;
            }
            Vector point;
            Vector push;
            if (contact_marks_meet(CONTACT_LIST_STRIKE, striker_index, striker,
                                   striker_ops, &striker_part,
                                   CONTACT_LIST_STRUCK, struck_index, struck,
                                   struck_ops, &struck_part, &point, &push) &&
                !strike_is_blocked(striker, struck_index, struck,
                                   striker_index)) {
                contact_pairs_add(striker, striker_index, striker_part,
                                  struck_index, struck, struck_part, 0);
                contact_strike_add(striker, striker_index, striker_part, struck,
                                   struck_part, &point, &push);
            }
        }
        new_striker_note(struck_index, struck);
    }
}

#define BLOCK_POINTS 24

// test for walls and intervening objects using the wielder in place of a
// carried weapon. each unit supplies the settle point nearest the other's
// origin. allow the strike if either unit has no points
bool strike_is_blocked(Unit *striker, unsigned char struck_index, Unit *struck,
                       unsigned char striker_index)
{
    bool blocked = false;
    unsigned char from_index = striker_index;
    Unit *from_unit = striker;
    if (striker->carrier != UNIT_NONE) {
        from_index = striker->carrier;
        from_unit = &units[striker->carrier];
    }
    Vector points[BLOCK_POINTS];
    Vector from;
    Vector to;
    int count = unit_mark_points(CONTACT_LIST_SETTLE, from_unit, BLOCK_POINTS,
                                 points, 0);
    if (count <= 0) {
        return false;
    }
    float shortest = vector_distance(&points[0], &struck->positions[0]);
    vector_copy(&from, &points[0]);
    // @hack redundant: the probe ignores both w components
    from.w = 1.0F;
    for (int i = 1; i < count; i++) {
        float distance = vector_distance(&points[i], &struck->positions[0]);
        if (shortest > distance) {
            shortest = distance;
            vector_copy(&from, &points[i]);
            from.w = 1.0F;
        }
    }
    count =
        unit_mark_points(CONTACT_LIST_SETTLE, struck, BLOCK_POINTS, points, 0);
    if (count > 0) {
        shortest = vector_distance(&points[0], &from_unit->positions[0]);
        vector_copy(&to, &points[0]);
        // @hack redundant: this sets from.w again instead of to.w
        from.w = 1.0F;
        for (int i = 1; i < count; i++) {
            float distance =
                vector_distance(&points[i], &from_unit->positions[0]);
            if (shortest > distance) {
                shortest = distance;
                vector_copy(&to, &points[i]);
                to.w = 1.0F;
            }
        }
        unsigned char hit =
            probe_segment_both_sides(striker, &from.x, &to.x, 0, 0, 0, 0);
        if (hit) {
            blocked = true;
            if (hit != PROBE_STAGE) {
                if (from_index == PROBE_OBJECT_INDEX(hit)) {
                    blocked = false;
                } else if (struck_index == PROBE_OBJECT_INDEX(hit)) {
                    blocked = false;
                }
            }
        }
        return blocked;
    }
    return false;
}

void invulnerable_steps_count_down(void)
{
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_CHARACTER) {
            CharacterInfo *info = &character_infos[unit->record];
            if (info->in_use && info->invulnerable_steps) {
                info->invulnerable_steps--;
            }
        }
    }
}

// forget a strike when the move changes, a motion starts or the item stops
// striking
void known_strikers_prune(unsigned char index)
{
    for (int i = 0; i < KNOWN_STRIKERS; i++) {
        KnownStriker *known = &known_strikers[index][i];
        Unit *striker = known->striker;
        if (!striker) {
            continue;
        }
        Unit *carrier =
            striker->carrier != UNIT_NONE ? &units[striker->carrier] : striker;
        // crossing a motion mark carries the strike into the new move
        if (carrier->family == UNIT_CHARACTER &&
            carrier->motion_mark == MOTION_MARK_REACHED) {
            known->carrier_move = carrier->move;
        }
        if (carrier->family == UNIT_NO_FAMILY || carrier->fresh == 1 ||
            carrier->family == UNIT_OBJECT) {
            known->striker = 0;
        } else if (known->carrier_move != carrier->move) {
            known->striker = 0;
        } else if (striker->move_subclass == ITEM_SUBCLASS_NO_STRIKE) {
            known->striker = 0;
        } else if (carrier->family == UNIT_CHARACTER &&
                   carrier->motion_mark == MOTION_MARK_STARTED) {
            known->striker = 0;
        }
    }
}

// only the first new hit goes into struck_by[0]. subclass 2 can hit again
// during the same move
void new_striker_note(unsigned char index, Unit *unit)
{
    if (unit->family != UNIT_CHARACTER) {
        return;
    }
    CharacterInfo *info = &character_infos[unit->record];
    if (!info->in_use || unit_is_invulnerable(index) == true ||
        map_state != MAP_STATE_RUNNING) {
        return;
    }
    if (index == 0 && (!unit_enabled_at(0) || !player_control)) {
        return;
    }
    for (int i = 0; i < CONTACT_STRIKES; i++) {
        int remembered = 0;
        if (!contact_strike_is_new(i, unit)) {
            continue;
        }
        ContactStrike *slot = &unit->contacts[0].strikes[i];
        for (int j = 0; j < KNOWN_STRIKERS; j++) {
            // @hack redundant: the slot always names a unit
            if (known_strikers[index][j].striker &&
                known_strikers[index][j].striker == &units[slot->striker] &&
                known_strikers[index][j].carrier_move == slot->carrier_move) {
                remembered = 1;
            }
        }
        if (units[slot->striker].move_subclass != ITEM_SUBCLASS_STRIKES_AGAIN &&
            remembered == 1) {
            continue;
        }
        // prefer the weapon's own slot, then a free one, then the slot of a
        // weapon missing from this step's hits
        int n;
        for (n = 0; n < KNOWN_STRIKERS; n++) {
            KnownStriker *known = &known_strikers[index][n];
            if (known->striker == &units[slot->striker]) {
                // @hack redundant: only carrier_move can change
                known->striker = &units[slot->striker];
                known->carrier_move = slot->carrier_move;
                break;
            }
        }
        if (n >= KNOWN_STRIKERS) {
            for (n = 0; n < KNOWN_STRIKERS; n++) {
                KnownStriker *known = &known_strikers[index][n];
                if (!known->striker) {
                    known->striker = &units[slot->striker];
                    known->carrier_move = slot->carrier_move;
                    break;
                }
            }
        }
        if (n >= KNOWN_STRIKERS) {
            for (n = 0; n < KNOWN_STRIKERS; n++) {
                KnownStriker *known = &known_strikers[index][n];
                int m;
                for (m = 0; m < CONTACT_STRIKES; m++) {
                    if (unit->contacts[0].strikes[m].used &&
                        known->striker ==
                            &units[unit->contacts[0].strikes[m].striker]) {
                        break;
                    }
                }
                if (m >= CONTACT_STRIKES) {
                    known->striker = &units[slot->striker];
                    known->carrier_move = slot->carrier_move;
                    break;
                }
            }
        }
        // @hack redundant: a new striker leaves at most three of the four
        // remembered strikers active, so there's always a slot
        if (n < KNOWN_STRIKERS) {
            info->struck_by[0].unit = slot->striker;
            info->struck_by[0].part = slot->part;
            return;
        }
    }
}

// a fresh item counts even if the previous item at its index hit last step
bool contact_strike_is_new(int index, Unit *unit)
{
    ContactStrike *slot = &unit->contacts[0].strikes[index];
    if (!slot->used) {
        return false;
    }
    if (units[slot->striker].fresh == 1) {
        return true;
    }
    int i;
    for (i = 0; i < CONTACT_STRIKES; i++) {
        ContactStrike *before = &unit->contacts[1].strikes[i];
        if (before->used && slot->striker == before->striker) {
            break;
        }
    }
    if (i < CONTACT_STRIKES) {
        return false;
    }
    return true;
}

// store one hit per item. the target records the reverse of the push
void contact_strike_add(Unit *striker, unsigned char striker_index,
                        unsigned char striker_part, Unit *struck,
                        unsigned char struck_part, const Vector *point,
                        const Vector *push)
{
    Vector direction;
    Vector reverse;
    if (push) {
        if (0.0F == push->x && 0.0F == push->y && 0.0F == push->z) {
            // @hack redundant: only reverse is read
            vector_set(&direction, 0.0F, 0.0F, 0.0F, 1.0F);
            vector_set(&reverse, 0.0F, 0.0F, 0.0F, 1.0F);
        } else {
            vector_copy(&direction, push);
            vector_normalize(&direction, &direction);
            vector_scale(&reverse, &direction, -1.0F);
        }
    }
    // @bug memory: only four strikes fit. extra hits overwrite pairs[0..5] and
    // can corrupt unit indices. strikes[4] and strikes[6] store their used
    // flags in pair padding, so both can stay occupied after a clear
    for (int i = 0; i < CONTACT_STRIKES_SEARCHED; i++) {
        if (struck->contacts[0].strikes[i].used == 1 &&
            striker_index == struck->contacts[0].strikes[i].striker) {
            return;
        }
        if (!struck->contacts[0].strikes[i].used) {
            struck->contacts[0].strikes[i].used = 1;
            struck->contacts[0].strikes[i].striker = striker_index;
            struck->contacts[0].strikes[i].striker_move = striker->move;
            struck->contacts[0].strikes[i].striker_part = striker_part;
            struck->contacts[0].strikes[i].part = struck_part;
            if (striker->carrier != UNIT_NONE) {
                struck->contacts[0].strikes[i].carrier = striker->carrier;
                struck->contacts[0].strikes[i].carrier_move =
                    units[striker->carrier].move;
            } else {
                struck->contacts[0].strikes[i].carrier = striker_index;
                struck->contacts[0].strikes[i].carrier_move = striker->move;
            }
            if (push) {
                vector_copy(&struck->contacts[0].strikes[i].push, &reverse);
            }
            if (point) {
                vector_copy(&struck->contacts[0].strikes[i].point, point);
            }
            return;
        }
    }
}

void contact_task_reset(void)
{
    for (int i = 0; i < STAGES; i++) {
        stage_collision_reset(i);
    }
    // @bug logic: the STAGES bound clears only five trails. units 5 and up can
    // sweep from positions saved before the reset
    for (int i = 0; i < STAGES; i++) {
        mark_trail_clear(i);
    }
    for (int i = 0; i < UNITS; i++) {
        for (int j = 0; j < KNOWN_STRIKERS; j++) {
            known_strikers[i][j].striker = 0;
        }
    }
    for (int i = 0; i < UNITS; i++) {
        contact_off[i] = 0;
        MarkListAge *ages = mark_list_ages[i];
        for (int j = 0; j < CONTACT_LISTS; j++) {
            MarkListAge *age = &ages[j];
            age->run = 0;
            age->steps = 0;
        }
    }
    probe_unit = 0;
}
