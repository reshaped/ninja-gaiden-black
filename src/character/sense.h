// unit_sense runs these in order at the start of each step
#ifndef CHARACTER_SENSE_H
#define CHARACTER_SENSE_H

// collect up to LINKED_UNITS characters hanging from the current unit
void current_linked_collect(void);
// find the first opposing or neutral character hitting this unit or a linked
// unit. unscaled swaps player and foe. target_mode selects body or item hits.
// find nothing if this unit is invulnerable. linked units aren't tested for it
void current_hit_by_find(void);
// choose one contact in priority order. prefer a self-hit, then a strike
// against this unit or a linked unit, a paired item, and finally hit_by.
// RULE_KIND_PART_HEALTH supplies the reaction key and health word
void current_contact_find(void);
// update chain counters and strike_continued
void current_chain_counts_update(void);

#endif
