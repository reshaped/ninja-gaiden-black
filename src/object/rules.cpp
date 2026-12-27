// look up an object rule by key. the last matching rule wins

#include "model/file.h"
#include "object/command.h"
#include "object/object.h"
#include "unit/unit.h"

void object_rules_answer(int key, int *out, ObjectRulesHead *rules, Unit *unit)
{
    ObjectRule *rule;
    char *section = model_file_section_1(unit->file);
    if (section) {
        rule = (ObjectRule *)(section + rules->offset);
    } else {
        rule = rules->address;
    }
    while (rule->kind != COMMANDS_END) {
        int kind = rule->kind;
        switch (rule->kind) {
        case RULE_LOOK_TARGET:
            if (key == RULE_LOOK_TARGET) {
                *out = rule->value;
                break;
            }
        case RULE_TOUCH_PREFERRED:
            if (key == kind) {
                *out = rule->value;
            }
            break;
        case RULE_RECEIVES_NO_SHADOWS:
            if (key == kind) {
                *out = 0;
            }
            break;
        case RULE_NEAREST_AHEAD:
        case RULE_ARROW_ATTACH_OVERRIDE:
            if (key == kind) {
                *out = 1;
            }
            break;
        }
        rule++;
    }
}
