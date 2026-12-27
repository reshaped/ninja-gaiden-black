// CharacterInfo stores health and points. saved_game stores money and pieces
#ifndef CHARACTER_VITALS_H
#define CHARACTER_VITALS_H

struct Unit;

#define DAMAGE_GUARD_NONE 0
#define DAMAGE_GUARD_ALL 1
#define DAMAGE_GUARD_RYU 2 // player-side CHAR_RYU only
#define MONEY_MOST 99999
#define PIECES_MOST 90
#define PIECES_SET 9 // pieces per set

// modes for unit_health_set_all
#define HEALTH_SET_EMPTY 0
#define HEALTH_SET_ONE 1
#define HEALTH_SET_FULL 2 // the word's health_max

enum VitalsLimit {
    LIMIT_HEALTH_MAX, // cap for the player's health_max[0]
    LIMIT_HEALTH_STEP, // menu upgrade to health_max[0]
    LIMIT_POINTS_MAX, // cap for points_max
    LIMIT_POINTS_STEP // points per upgrade
};

#define ITEM_HIT_STEPS 300

extern unsigned char damage_guard; // DAMAGE_GUARD_ set by scenes
// an item hit on a non-player character sets this for ITEM_HIT_STEPS. only
// map_task reads it, to count down item_hit_steps
extern unsigned char item_hit_set;
extern int item_hit_steps;

// these totals require a character. skip unused health words
void unit_health_total_update(Unit *unit);
void unit_health_max_total_update(Unit *unit);

// both functions below require a character and bypass invulnerability,
// damage_guard and revival. they leave health_total unchanged if the record or
// health word 0 is unused

// apply a HEALTH_SET_ mode to each active health word
void unit_health_set_all(Unit *unit, int mode);
// add amount to an active health word and clamp to [0, health_max]
void unit_health_add_unguarded(Unit *unit, int word, int amount);

// guarded health updates require an active character. invulnerability blocks
// damage. use a word index below HEALTH_WORDS

// clamp the selected health word to [0, health_max]. return 1 if a damage
// request leaves that word empty, 0 otherwise. unused words never change
int unit_health_add(Unit *unit, unsigned char word, int amount);
// divide amount evenly among active health words. redistribute any excess as
// each reaches zero or its maximum. return 1 if damage empties all health, 0
// otherwise. lethal damage bypasses damage_guard
int unit_health_share(Unit *unit, int amount);

// the _and_revive functions return true if the unit goes down. the player can
// spend ITEM_RE_MAX to revive instead (unit_down_unless_revived)

// pass amount to unit_health_add for _add_and_revive and -amount for
// _lose_and_revive
int unit_health_add_and_revive(Unit *unit, unsigned char word, int amount);
int unit_health_lose_and_revive(Unit *unit, unsigned char word,
                                unsigned short amount);
// apply damage from item unit other to an active health word. damage_scale,
// scale and player items modify the hit. before damage_guard, the minimum loss
// is 1 unless damage, damage_scale or scale is zero
bool unit_item_hit_and_revive(Unit *unit, Unit *other, unsigned char word,
                              float scale);

// restore all active health words and points to their maxima
void unit_vitals_refill(Unit *unit);
// check both the point cost and the limit on active copies of item
bool unit_can_spend_item(Unit *unit, int item);
// deduct only the point cost. return false without spending if the character is
// inactive or short of points
bool unit_item_spend(unsigned short item, Unit *unit);
// clamp points to [0, points_max] after adding amount
void unit_points_add(Unit *unit, int amount);
// true for an active character with invulnerable or invulnerable_steps set. the
// player is also invulnerable without player_control
bool unit_is_invulnerable(int index);

// clamp money to [0, MONEY_MOST] after adding amount
void money_add(int amount);
// cap the total at PIECES_MOST. if already at the cap, return false. otherwise
// add amount and return true if the new total is a multiple of PIECES_SET
bool pieces_add(unsigned char amount);
// raise health_max[0] by amount. both upgrades stop at their cap and return 0
// if already capped, 1 otherwise
int player_health_max_raise(unsigned short amount);
// raise points_max by vitals_limit(LIMIT_POINTS_STEP)
int player_points_max_raise(void);
// return the requested VitalsLimit. MAP_LIVE_STORY_00 through MAP_LIVE_STORY_03
// override both health values
short vitals_limit(unsigned char kind);

#endif
