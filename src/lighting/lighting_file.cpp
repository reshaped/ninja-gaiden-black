#include "lighting/light_group.h"
#include "lighting/lighting.h"

void group_light_relocate(GroupLight *light, int base);

void lighting_file_relocate(LightingFile *file, int base)
{
    if (file->sets) {
        file->sets = (LightingSet *)((char *)file->sets + base);
    }
    if (file->sets_second_half) {
        file->sets_second_half =
            (LightingSet *)((char *)file->sets_second_half + base);
    }
    if (file->unit_sets) {
        file->unit_sets = (LightingSet *)((char *)file->unit_sets + base);
    }
    if (file->unit_sets_second_half) {
        file->unit_sets_second_half =
            (LightingSet *)((char *)file->unit_sets_second_half + base);
    }
    if (file->groups) {
        file->groups = (LightGroup *)((char *)file->groups + base);
    }
    if (file->unit_groups) {
        file->unit_groups = (LightGroup *)((char *)file->unit_groups + base);
    }
    // @hack redundant: both loops repeat their termination test inside the body
    if (file->groups) {
        for (LightGroup *group = file->groups; group->lights; group++) {
            if (group->lights) {
                group->lights = (GroupLight *)((char *)group->lights + base);
            }
            if (group->linked) {
                group->linked = (signed char *)((char *)group->linked + base);
            }
            if (group->rooms) {
                group->rooms = (signed char *)((char *)group->rooms + base);
            }
            for (GroupLight *light = group->lights; light->kind != LIGHT_END;
                 light++) {
                group_light_relocate(light, base);
            }
        }
    }
    if (file->unit_groups) {
        for (LightGroup *group = file->unit_groups; group->lights; group++) {
            if (group->lights) {
                group->lights = (GroupLight *)((char *)group->lights + base);
            }
            if (group->linked) {
                group->linked = (signed char *)((char *)group->linked + base);
            }
            if (group->rooms) {
                group->rooms = (signed char *)((char *)group->rooms + base);
            }
            for (GroupLight *light = group->lights; light->kind != LIGHT_END;
                 light++) {
                group_light_relocate(light, base);
            }
        }
    }
}

void group_light_relocate(GroupLight *light, int base)
{
    if (light->values) {
        light->values = (float *)((char *)light->values + base);
    }
    if (!light->relocated) {
        GroupLight *&children = light->children;
        if (children) {
            children = (GroupLight *)((char *)children + base);
            for (GroupLight *child = light->children; child->kind != LIGHT_END;
                 child++) {
                group_light_relocate(child, base);
            }
        }
        light->relocated = true;
    }
}
