#include "contact/contact.h"
#include "item/aim.h"
#include "item/file.h"
#include "item/info.h"
#include "item/rule.h"
#include "item/state.h"
#include "item/table.h"
#include "math/angle.h"
#include "unit/unit.h"

// ends item_pushed_categories
#define CATEGORIES_END 0xff

// whether an item meets one surface
struct SurfaceAnswers {
    unsigned char surface; // its place in the table
    unsigned char first; // by ITEM_MEETS_FIRST
    unsigned char second; // by ITEM_MEETS_SECOND
};

// how a pair rule names its two items: each by its id, or by its category
enum PairRuleKind {
    PAIR_ITEM_ITEM,
    PAIR_ITEM_CATEGORY,
    PAIR_CATEGORY_ITEM,
    PAIR_CATEGORY_CATEGORY,
    PAIR_END // ends item_pair_rules
};

// the words of a pair rule
enum PairRuleWord {
    PAIR_RULE_KIND, // a PairRuleKind
    PAIR_RULE_TURN, // the most turn, in degrees either way
    PAIR_RULE_TILT, // the most tilt, in degrees either way
    PAIR_RULE_FIRST,
    PAIR_RULE_SECOND
};

SurfaceAnswers item_surface_rules[ITEM_SURFACES] = {
#include "item/rule/item_surface_rules.inc"
};

// the categories ITEM_PUSHED_IF_LISTED pushes
unsigned char item_pushed_categories[7] = {
#include "item/rule/item_pushed_categories.inc"
};

unsigned short item_pair_rules[6] = {
#include "item/rule/item_pair_rules.inc"
};

int item_pair_rule_find(unsigned short **out, unsigned short a,
                        unsigned short b);

int item_may_meet_surface(unsigned short item, unsigned char surface)
{
    int meets = 1;
    ItemParameters *parameters = item_file_parameters(item_file(item));
    if (parameters) {
        switch (parameters->surface_rule) {
        // @hack redundant: a case that sets meets to the 1 it holds
        case ITEM_MEETS_ANY:
            meets = 1;
            break;
        case ITEM_MEETS_NONE:
            meets = 0;
            break;
        case ITEM_MEETS_FIRST:
            meets = item_surface_rules[surface].first;
            break;
        case ITEM_MEETS_SECOND:
            meets = item_surface_rules[surface].second;
            break;
        }
    }
    return meets;
}

int item_units_may_pair(unsigned char a, unsigned char b)
{
    unsigned short *rule;
    int meets = 0;
    if (!item_pair_rule_find(&rule, units[b].kind, units[a].kind)) {
        goto done;
    }
    meets = 1;
    if (rule) {
        float angles[2];
        matrix_point_angles(angles, units[b].position_before,
                            units[a].position_before, &units[b].matrices[0]);
        // @hack type: tilt and turn cut degrees to a short through int, instead
        // of staying int
        short tilt = (short)(int)degrees_from_radians(angles[0]);
        short turn = (short)(int)degrees_from_radians(angles[1]);
        if (-rule[PAIR_RULE_TILT] > tilt || tilt > rule[PAIR_RULE_TILT] ||
            -rule[PAIR_RULE_TURN] > turn || turn > rule[PAIR_RULE_TURN]) {
            meets = 0;
        }
    }
done:
    return meets;
}

// return 1 and store the first matching ordered pair in *out. if no pair
// matches, clear *out and return 0 if the first item has any rules, 1 otherwise
int item_pair_rule_find(unsigned short **out, unsigned short a,
                        unsigned short b)
{
    int allowed = 1;
    *out = 0;
    unsigned short category_a = item_category(a);
    unsigned short category_b = item_category(b);
    unsigned short *word = item_pair_rules;
    bool searching = true;
    while (searching) {
        unsigned short *rule = word;
        unsigned short first;
        unsigned short second;
        switch (*word++) {
        case PAIR_ITEM_ITEM:
            word += PAIR_RULE_FIRST - PAIR_RULE_TURN;
            first = *word++;
            second = *word++;
            if (first == a) {
                allowed = 0;
                if (second == b) {
                    allowed = 1;
                    *out = rule;
                    searching = false;
                }
            }
            break;
        case PAIR_ITEM_CATEGORY:
            word += PAIR_RULE_FIRST - PAIR_RULE_TURN;
            first = *word++;
            second = *word++;
            if (first == a) {
                allowed = 0;
                if (second == category_b) {
                    allowed = 1;
                    *out = rule;
                    searching = false;
                }
            }
            break;
        case PAIR_CATEGORY_ITEM:
            word += PAIR_RULE_FIRST - PAIR_RULE_TURN;
            first = *word++;
            second = *word++;
            if (first == category_a) {
                allowed = 0;
                if (second == b) {
                    allowed = 1;
                    *out = rule;
                    searching = false;
                }
            }
            break;
        case PAIR_CATEGORY_CATEGORY:
            word += PAIR_RULE_FIRST - PAIR_RULE_TURN;
            first = *word++;
            second = *word++;
            if (first == category_a) {
                allowed = 0;
                if (second == category_b) {
                    allowed = 1;
                    *out = rule;
                    searching = false;
                }
            }
            break;
        case PAIR_END:
            searching = false;
            break;
        }
    }
    return allowed;
}

int item_unit_pair_partner(unsigned char carrier, unsigned char *out)
{
    *out = UNITS;
    unsigned char pairing = UNITS;
    int i = 0;
    do {
        Unit *unit = &units[i];
        if (unit->family == UNIT_ITEM &&
            item_states[unit->record].category == ITEM_CATEGORY_PAIRING &&
            carrier == unit->carrier) {
            pairing = i;
        }
        i++;
    } while (i < UNITS);
    if (pairing != UNITS) {
        UnitContacts *contacts = &units[pairing].contacts[0];
        for (int j = 0; j < CONTACT_PAIRS; j++) {
            if (contacts->pairs[j].used == 1) {
                int other = contacts->pairs[j].other;
                if (units[other].family == UNIT_ITEM &&
                    item_infos[units[pairing].record].side !=
                        item_infos[units[other].record].side) {
                    if (item_units_may_pair(other, pairing)) {
                        *out = other;
                        return 1;
                    }
                }
            }
        }
        // @hack redundant: a return of 0, which the last return makes
        return 0;
    }
    return 0;
}

int item_unit_is_pushed_out(Unit *unit)
{
    unsigned char category = item_category(unit->kind);
    ItemState *state = &item_states[unit->record];
    int pushed = 0;
    if (state->push_rule == ITEM_PUSHED_IF_LISTED) {
        for (int i = 0; item_pushed_categories[i] != CATEGORIES_END; i++) {
            if (category == item_pushed_categories[i]) {
                pushed = 1;
                break;
            }
        }
    } else if (state->push_rule == ITEM_PUSHED_ALWAYS) {
        pushed = 1;
    }
    return pushed;
}
