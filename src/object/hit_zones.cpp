// the set of spent hit zones determines the next move

#include "character/query.h"
#include "contact/contact.h"
#include "item/table.h"
#include "item/unit.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "object/hit_zones.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "object/hit_zones/values.inc"

#define HIT_ZONES_RESET_MOVE 1
#define HIT_ZONE_SETS (1 << HIT_ZONES) // number of possible spent-zone masks

struct HitZone {
    unsigned short bit; // the zone's bit in a set of spent zones
    // nothing reads these two
    unsigned short unk_2;
    unsigned short unk_4;
    unsigned char part; // the object's part that is the zone
    signed char hits; // the hits left
    unsigned short countdown; // nothing sets it above 0
};

// the move a set of spent zones gives
struct HitZoneOutcome {
    unsigned short bits; // HitZone.bit of each spent zone
    unsigned char move;
};

inline unsigned short hit_zone_bit(int zone)
{
    return (unsigned short)(1 << (zone * 4));
}

extern const HitZoneOutcome hit_zone_outcomes[HIT_ZONE_SETS] = {
#include "object/hit_zones/hit_zone_outcomes.inc"
};

extern const float unread_3ec3f8[2] = {
#include "object/hit_zones/unread_3ec3f8.inc"
};

// hits per zone after HIT_ZONES_RESET_MOVE
signed char hit_zone_hits = HIT_ZONE_HITS_INITIAL;
// hits deducted from a zone by a normal or light strike
signed char hit_zone_strike = HIT_ZONE_STRIKE_INITIAL;
signed char hit_zone_strike_light = HIT_ZONE_STRIKE_LIGHT_INITIAL;

// the box the player must stand in to strike, in the object's space
Vector player_box_corner = {
#include "object/hit_zones/player_box_corner.inc"
};
Vector player_box_size = {
#include "object/hit_zones/player_box_size.inc"
};

// each zone starts the game spent, with no hits
HitZone hit_zones[HIT_ZONES] = {
    {hit_zone_bit(0), 0x8100, 0x1000, 0, 0, 0},
    {hit_zone_bit(1), 0x8101, 0x1001, 1, 0, 0},
    {hit_zone_bit(2), 0x8102, 0x1002, 2, 0, 0},
};

unsigned char hit_zones_step(int index)
{
    Unit *unit = &units[index];
    if (unit->move == HIT_ZONES_RESET_MOVE) {
        for (unsigned int i = 0; i < HIT_ZONES; i++) {
            hit_zones[i].hits = hit_zone_hits;
            hit_zones[i].countdown = 0;
        }
    }
    for (int i = 0; i < HIT_ZONES; i++) {
        if (hit_zones[i].countdown > 0) {
            hit_zones[i].countdown--;
        }
    }
    if (!player_in_object_box(unit)) {
        return unit->move;
    }
    ContactStrike *strike = object_new_strike(unit);
    if (!strike) {
        return unit->move;
    }
    for (unsigned int i = 0; i < HIT_ZONES; i++) {
        if (hit_zones[i].part == strike->part) {
            // @bug arithmetic: hits has no floor, so strikes on a spent zone
            // take it past -128, where it wraps to a positive count. the zone
            // then counts as unspent
            if (item_category(units[strike->striker].kind) ==
                ITEM_CATEGORY_LIGHT_ZONE_HIT) {
                hit_zones[i].hits -= hit_zone_strike_light;
            } else {
                hit_zones[i].hits -= hit_zone_strike;
            }
            break;
        }
    }
    unsigned short spent = 0;
    for (int i = 0; i < HIT_ZONES; i++) {
        if (hit_zones[i].hits <= 0) {
            spent |= hit_zones[i].bit;
        }
    }
    // every set has its row, so the search always sets move
    unsigned char move;
    for (unsigned int i = 0; i < HIT_ZONE_SETS; i++) {
        if (hit_zone_outcomes[i].bits == spent) {
            move = hit_zone_outcomes[i].move;
            break;
        }
    }
    return move;
}

ContactStrike *object_new_strike(Unit *unit)
{
    UnitContacts *now = &unit->contacts[0];
    UnitContacts *before_last = &unit->contacts[2];
    ContactStrike *found = 0;
    for (int i = 0; i < CONTACT_STRIKES; i++) {
        unsigned char striker = now->strikes[i].striker;
        if (now->strikes[i].used &&
            (now->strikes[i].striker != before_last->strikes[i].striker ||
             !before_last->strikes[i].used) &&
            units[striker].family == UNIT_ITEM) {
            unsigned char carrier = units[striker].carrier;
            if (carrier == UNIT_NONE || carrier == 0) {
                unsigned short kind = units[striker].kind;
                unsigned char category = item_category(kind);
                if (category == ITEM_CATEGORY_DOWNWARD_02 ||
                    category == ITEM_CATEGORY_LIGHT_ZONE_HIT ||
                    category == ITEM_CATEGORY_ARW ||
                    category == ITEM_CATEGORY_SINGLE_ATTACH ||
                    category == ITEM_CATEGORY_DOWNWARD_15 ||
                    category == ITEM_CATEGORY_ROD_GROUP_EXTRA ||
                    category == ITEM_CATEGORY_NO_PAUSE_17 ||
                    (category == ITEM_CATEGORY_NO_PAUSE_18 &&
                     units[striker].move == OBJECT_CATEGORY_18_HIT_MOVE) ||
                    (category == ITEM_CATEGORY_PLAYER_STRIKE &&
                     item_unit_first_owner(striker) == 0)) {
                    found = &now->strikes[i];
                    break;
                }
                if (kind == ITEM_EX_SYURI &&
                    units[striker].move == OBJECT_EX_SYURI_HIT_MOVE) {
                    found = &now->strikes[i];
                    break;
                }
                if (unit_carrier_strike_before_listed(striker)) {
                    found = &now->strikes[i];
                    break;
                }
            }
        }
    }
    return found;
}

int player_in_object_box(Unit *unit)
{
    Vector local;
    matrix_stack_push();
    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_invert_rigid();
    matrix_current_transform_point(&local.x, units[0].position);
    matrix_pop(1);
    float x = local.x - player_box_corner.x;
    float y = local.y - player_box_corner.y;
    float z = local.z - player_box_corner.z;
    int inside = 1;
    if (x < 0.0F || x > player_box_size.x || y < 0.0F ||
        y > player_box_size.y || z < 0.0F || z > player_box_size.z) {
        inside = 0;
    }
    return inside;
}
