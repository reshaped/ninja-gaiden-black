// resolve offsets and build the rule ranges on first use

#include "character/file.h"
#include "character/rule.h"
#include "file/pack.h"

#ifndef NGB_ARM64
void unit_file_relocate(UnitFile *file)
{
    int base = (int)file;
    // @hack spelling: advance a pointer alongside the counter instead of
    // indexing in all three loops
    int *section = (int *)file;
    for (int i = 0; i < UNIT_SECTIONS; i++, section++) {
        if (*section) {
            *section += base;
        }
    }
    int **transitions = file->transition_offsets;
    if (transitions) {
        for (int i = 0; i < UNIT_TRANSITION_LISTS; i++, transitions++) {
            if (*transitions) {
                *transitions = (int *)((char *)*transitions + base);
                offsets_relocate(*transitions, base);
            }
        }
    }
    offsets_relocate(file->move_list_offsets, base);
    offsets_relocate(file->action_list_offsets, base);
    if (file->group_reactions) {
        for (GroupReactions *group = file->group_reactions->groups;
             group->reactions_offset; group++) {
            group->reactions_offset += base;
        }
    }
    int *table = file->table_offsets;
    if (table) {
        for (int i = 0; i < UNIT_FILE_TABLES; i++, table++) {
            if (*table) {
                *table += base;
            }
        }
    }
    offsets_relocate(file->decisions, base);
}
#endif

void unit_rule_ranges_fill(UnitFile *file)
{
    UnitRuleRange *ranges = file->rule_ranges;
    if (!ranges) {
        return;
    }
    if (file->rules) {
        for (int kind = 0; kind < UNIT_RULE_KINDS; kind++) {
            UnitRule *first = 0;
            UnitRule *last = 0;
            for (UnitRule *rule = file->rules; rule->kind; rule++) {
                if (kind == rule->kind) {
                    if (!first) {
                        first = rule;
                    }
                    last = rule;
                }
            }
            ranges[kind].first = first;
            ranges[kind].last = last;
        }
    } else {
        for (int kind = 0; kind < UNIT_RULE_KINDS; kind++) {
            ranges[kind].first = 0;
            ranges[kind].last = 0;
        }
    }
}
