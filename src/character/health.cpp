#include <string.h>
#include "character/info.h"
#include "character/vitals.h"
#include "game/requests.h"
#include "game/world.h"
#include "save/watched_totals.h"
#include "system/compiler.h"
#include "unit/kinds.h"
#include "unit/unit.h"

void unit_health_max_total_update(Unit *unit)
{
    CharacterInfo *info = &character_infos[unit->record];
    unsigned short total = 0;
    for (int i = 0; i < HEALTH_WORDS; i++) {
        if (info->health_max[i] != HEALTH_UNUSED) {
            total += info->health_max[i];
        }
    }
    info->health_max_total = total;
    // @hack spelling: test the index against zero throughout instead of
    // comparing info directly with character_infos
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_HEALTH_MAX_TOTAL] = 1;
    }
}

int unit_health_add_and_revive(Unit *unit, unsigned char word, int amount)
{
    int result = unit_health_add(unit, word, amount);
    if (result) {
        result = unit_down_unless_revived(unit);
    }
    return result;
}

int unit_health_add(Unit *unit, unsigned char word, int amount)
{
    int emptied = 0;
    if (word >= HEALTH_WORDS) {
        return 0;
    }
    if (unit->family != UNIT_CHARACTER) {
        return 0;
    }
    CharacterInfo *info = &character_infos[unit->record];
    if (!info->in_use) {
        return 0;
    }
    if (info->health[word] == HEALTH_UNUSED) {
        return 0;
    }
    if (amount > 0) {
        int health = info->health[word] + amount;
        if (health > info->health_max[word]) {
            info->health[word] = info->health_max[word];
        } else {
            info->health[word] = health;
        }
    } else if (amount < 0) {
        if (!unit_is_invulnerable(
                unit_find(UNIT_CHARACTER, unit->kind, unit->number))) {
            if (damage_guard == DAMAGE_GUARD_ALL) {
                amount = 0;
            } else if (damage_guard == DAMAGE_GUARD_RYU &&
                       unit->kind == CHAR_RYU && info->side == SIDE_PLAYER) {
                amount = 0;
            }
            int health = info->health[word] + amount;
            if (health <= 0) {
                info->health[word] = 0;
                emptied = 1;
            } else {
                info->health[word] = health;
            }
        }
    }
    unit_health_total_update(unit);
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_HEALTH] = 1;
    }
    return emptied;
}

int unit_health_share(Unit *unit, int amount)
{
    // @hack spelling: group swapped, emptied and order in a struct instead of
    // declaring separate locals
    struct {
        int swapped;
        int emptied;
        // order in which health words receive their shares
        int order[HEALTH_WORDS];
    } work;
    work.emptied = 0;
    if (unit->family != UNIT_CHARACTER) {
        return 0;
    }
    CharacterInfo *info = &character_infos[unit->record];
    if (!info->in_use) {
        return 0;
    }
    int count = 0;
    for (int i = 0; i < HEALTH_WORDS; i++) {
        // @hack redundant: three loops branch to copy an index they could use
        // directly
        int at;
        if (i) {
            at = i;
        } else {
            at = 0;
        }
        if (info->health[at] != HEALTH_UNUSED) {
            count++;
        }
        work.order[i] = i;
    }
    if (count == 0) {
        return 0;
    }
    int left = amount;
    if (amount > 0) {
        // @hack spelling: use memcpy and byte offsets for the second word and
        // each share instead of indexing health and health_max
        const unsigned char *maxima = (const unsigned char *)&info->health_max;
        unsigned char *healths = (unsigned char *)&info->health;
        // fill the words closest to full first so the others absorb any excess.
        // unused words sort last. the gap wraps at 16 bits if health exceeds
        // its maximum
        for (int n = HEALTH_WORDS; n > 1; n--) {
            work.swapped = 0;
            for (int m = 1; m < n; m++) {
                int at;
                if (m) {
                    at = m;
                } else {
                    at = 0;
                }
                int *pair = &work.order[m - 1];
                int first = pair[0];
                unsigned short health = info->health[first];
                // @hack redundant: the last test alone finds HEALTH_UNUSED
                if (!((health > HEALTH_UNUSED - 1 && health == HEALTH_UNUSED) ||
                      health == HEALTH_UNUSED)) {
                    int offset = pair[1] * sizeof(unsigned short);
                    unsigned short second_health;
                    memcpy(&second_health, healths + offset,
                           sizeof(second_health));
                    if (second_health == HEALTH_UNUSED) {
                        continue;
                    }
                    unsigned short second_max;
                    memcpy(&second_max, maxima + offset, sizeof(second_max));
                    if ((unsigned short)(info->health_max[first] - health) <=
                        (unsigned short)(second_max - second_health)) {
                        continue;
                    }
                }
                int second = work.order[m];
                work.order[at] = first;
                work.order[at - 1] = second;
                work.swapped = 1;
            }
            // @hack spelling: set n to zero instead of breaking out of each
            // sort
            if (!work.swapped) {
                n = 0;
            }
        }
        // @hack spelling: decrement count instead of using used - k
        int used = count;
        for (int k = 0; k < used; k++, count--) {
            int share = left / count;
            int word = work.order[k];
            // @hack spelling: recompute word + word and reload the maximum
            // instead of reusing offset and most
            int offset = word + word;
            unsigned short health;
            memcpy(&health, healths + offset, sizeof(health));
            int raised = health + share;
            unsigned short most;
            memcpy(&most, maxima + (word + word), sizeof(most));
            if (raised > most) {
                unsigned short kept;
                memcpy(&kept, maxima + offset, sizeof(kept));
                share = kept - health;
                memcpy(healths + offset, &kept, sizeof(kept));
            } else {
                unsigned short fitted = raised;
                memcpy(healths + (word + word), &fitted, sizeof(fitted));
            }
            left -= share;
        }
    } else if (amount < 0) {
        if (!unit_is_invulnerable(
                unit_find(UNIT_CHARACTER, unit->kind, unit->number))) {
            if (damage_guard == DAMAGE_GUARD_ALL) {
                left = 0;
            } else if (damage_guard == DAMAGE_GUARD_RYU &&
                       unit->kind == CHAR_RYU && info->side == SIDE_PLAYER) {
                left = 0;
            }
            // @bug logic: damage_guard clears left, but this test still uses
            // the original amount. lethal damage gets through
            if (info->health_total + amount <= 0) {
                for (int k = 0; k < HEALTH_WORDS; k++) {
                    int at;
                    if (k) {
                        at = k;
                    } else {
                        at = 0;
                    }
                    if (info->health[at] != HEALTH_UNUSED) {
                        info->health[at] = 0;
                    }
                }
                work.emptied = 1;
            } else {
                // drain the weakest words first. unused words sort last
                for (int n = HEALTH_WORDS; n > 1; n--) {
                    int swapped = 0;
                    for (int m = 1; m < n; m++) {
                        int first = work.order[m - 1];
                        unsigned short health = info->health[first];
                        if (health != HEALTH_UNUSED) {
                            unsigned short second_health =
                                info->health[work.order[m]];
                            if (second_health == HEALTH_UNUSED ||
                                health <= second_health) {
                                continue;
                            }
                        }
                        int second = work.order[m];
                        work.order[m] = first;
                        work.order[m - 1] = second;
                        swapped = 1;
                    }
                    if (!swapped) {
                        n = 0;
                    }
                }
                for (int k = 0; k < HEALTH_WORDS; k++, count--) {
                    unsigned short *health = &info->health[work.order[k]];
                    if (*health != HEALTH_UNUSED) {
                        int share = left / count;
                        int lowered = *health + share;
                        if (lowered < 0) {
                            // @hack redundant: the barrier forces another read
                            // of *health
                            _ReadWriteBarrier();
                            share = -*health;
                            *health = 0;
                        } else {
                            *health = lowered;
                        }
                        left -= share;
                    }
                }
            }
        }
    }
    unit_health_total_update(unit);
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_HEALTH] = 1;
    }
    return work.emptied;
}
