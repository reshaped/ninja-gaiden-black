// relocate a map file. each offset in its sections counts from the start of the
// section words

#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "file/pack.h"
#include "lighting/lighting.h"
#include "map/file.h"

#ifdef NGB_ARM64
bool map_file_relocate(Pack *pack, int bytes)
{
    ngb::bind_map(pack, bytes);
    pack_relocate(pack);
    return true;
}
#else
// MapMarkBoxList before its relocation
struct MarkBoxListOffsets {
    int boxes; // 0 ends the lists
    unsigned short count;
    char pad_6[2];
};

bool map_file_relocate(Pack *pack)
{
    pack_relocate(pack);
    int *sections = (int *)pack_entry(pack, 0);
    if (sections[MAP_SECTION_LIGHTING]) {
        sections[MAP_SECTION_LIGHTING] += (int)sections;
        lighting_file_relocate((LightingFile *)sections[MAP_SECTION_LIGHTING],
                               (int)sections);
    }
    // @hack redundant: the fog and the mark boxes tested for null again once
    // they are pointers
    if (sections[MAP_SECTION_FOG]) {
        sections[MAP_SECTION_FOG] += (int)sections;
        FogFileOffsets *fog = (FogFileOffsets *)sections[MAP_SECTION_FOG];
        if (fog) {
            if (fog->fogs) {
                fog->fogs += (int)sections;
            }
            if (fog->fogs_second_half) {
                fog->fogs_second_half += (int)sections;
            }
        }
    }
    if (sections[MAP_SECTION_MARK_BOXES]) {
        sections[MAP_SECTION_MARK_BOXES] += (int)sections;
        if (sections[MAP_SECTION_MARK_BOXES]) {
            for (MarkBoxListOffsets *list =
                     (MarkBoxListOffsets *)sections[MAP_SECTION_MARK_BOXES];
                 list->boxes; list++) {
                list->boxes += (int)sections;
            }
        }
    }
    return true;
}
#endif
