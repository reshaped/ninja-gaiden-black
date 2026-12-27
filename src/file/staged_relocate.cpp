#include "file/pack.h"
#include "scene/scene.h"

#ifndef NGB_ARM64
void scene_staged_programs_relocate(SceneStagedPrograms *table)
{
    if (table->labels_offset) {
        table->labels =
            (unsigned char ***)((char *)table + table->labels_offset);
    }
    if (table->points_offset) {
        table->points_offset += (int)table;
    }
    unsigned char ***lists = table->labels;
    if (lists) {
        while (*lists) {
            *lists = (unsigned char **)((char *)table + (int)*lists);
            offsets_relocate((int *)*lists, (int)table);
            lists++;
        }
    }
}
#endif
