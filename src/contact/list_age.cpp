// a mark's radius depends on how many steps its run has been active

#include "contact/mark.h"
#include "unit/unit.h"

void mark_lists_age(void)
{
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        MarkListAge *ages = mark_list_ages[i];
        if (unit->family_before != unit->family ||
            unit->kind_before != unit->kind ||
            unit->number_before != unit->number) {
            for (int list = 0; list < CONTACT_LISTS; list++) {
                MarkListAge *age = &ages[list];
                age->run = 0;
                age->steps = 0;
            }
        }
        if (unit->family == UNIT_NO_FAMILY) {
            continue;
        }
        for (int list = 0; list < CONTACT_LISTS; list++) {
            int *ops = unit_contact_ops(unit, list);
            if (!ops) {
                continue;
            }
            unsigned char count;
            int *run = unit_contact_marks(unit, ops, &count);
            if (run != ages[list].run) {
                ages[list].steps = 0;
            } else {
                ages[list].steps++;
            }
            ages[list].run = run;
        }
    }
}

float mark_radius(unsigned char index, unsigned char list, float radius_from,
                  float radius_to, unsigned short ramp_steps)
{
    MarkListAge *age = &mark_list_ages[index][list];
    float radius;
    if (age->steps >= ramp_steps) {
        radius = radius_to;
    } else {
        radius =
            (radius_to - radius_from) / ramp_steps * age->steps + radius_from;
    }
    if (radius < 0.0F) {
        radius = 0.0F;
    }
    return radius;
}
