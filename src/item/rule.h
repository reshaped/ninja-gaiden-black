// surface contacts, item pairings and pushback
#ifndef ITEM_RULE_H
#define ITEM_RULE_H

struct Unit;

#define ITEM_SURFACES 18 // number of supported surface kinds

// the surface table stores two answers for each kind. ITEM_MEETS_FIRST and
// ITEM_MEETS_SECOND select between them
enum ItemSurfaceRule {
    ITEM_MEETS_ANY,
    ITEM_MEETS_NONE,
    ITEM_MEETS_FIRST,
    ITEM_MEETS_SECOND
};

// other push rules disable separation
enum ItemPushRule {
    // push only categories in item_pushed_categories
    ITEM_PUSHED_IF_LISTED,
    ITEM_PUSHED_ALWAYS
};

// surface is a mesh kind below ITEM_SURFACES. items without parameters meet all
// surfaces
int item_may_meet_surface(unsigned short item, unsigned char surface);
// look up the pair in reverse order. the rule limits how far the first unit can
// lie off the second unit's z axis. without rules for the second item, every
// pairing is allowed
int item_units_may_pair(unsigned char a, unsigned char b);
// find an opposing item that touches the carrier's ITEM_CATEGORY_PAIRING unit
// and can pair with it. store its index in *out and return 1. otherwise store
// UNITS and return 0
int item_unit_pair_partner(unsigned char carrier, unsigned char *out);
int item_unit_is_pushed_out(struct Unit *unit);

#endif
