#ifdef NGB_ARM64
#include "unit_bindings.h"
#endif
#include "character/file.h"
#include "character/file_check.h"
#include "character/info.h"
#include "file/pack.h"
#include "model/file.h"
#include "unit/unit.h"

#define OVERRIDES_END 0xffff

// override individual sections for every unit of this kind. null entries fall
// back to the data file
struct UnitFileOverride {
    unsigned short kind;
    void **sections;
};

// the game ships only the sentinel
UnitFileOverride unit_file_overrides[1] = {
#include "unit/file/unit_file_overrides.inc"
};

// each of these six blocks sits before a null-terminated list containing the
// block's address. the layout resembles GroupSetup.scripts but the lists have
// no known references
unsigned char unread_group_script_0[368] = {
#include "unit/file/unread_group_script_0.inc"
};

unsigned char *unread_group_scripts_0[2] = {unread_group_script_0, 0};

unsigned char unread_group_script_1[582] = {
#include "unit/file/unread_group_script_1.inc"
};

unsigned char *unread_group_scripts_1[2] = {unread_group_script_1, 0};

unsigned char unread_group_script_2[14] = {
#include "unit/file/unread_group_script_2.inc"
};

unsigned char *unread_group_scripts_2[2] = {unread_group_script_2, 0};

unsigned char unread_group_script_3[145] = {
#include "unit/file/unread_group_script_3.inc"
};

unsigned char *unread_group_scripts_3[2] = {unread_group_script_3, 0};

unsigned char unread_group_script_4[206] = {
#include "unit/file/unread_group_script_4.inc"
};

unsigned char *unread_group_scripts_4[2] = {unread_group_script_4, 0};

unsigned char unread_group_script_5[71] = {
#include "unit/file/unread_group_script_5.inc"
};

unsigned char *unread_group_scripts_5[2] = {unread_group_script_5, 0};

void *unit_section(Unit *unit, unsigned char section)
{
    void *result = 0;
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return 0;
    }
    if (section >= UNIT_SECTIONS) {
        return 0;
    }
    for (UnitFileOverride *entry = unit_file_overrides;
         entry->kind < OVERRIDES_END; entry++) {
        if (unit->kind == entry->kind) {
            result = entry->sections[section];
            break;
        }
    }
    if (!result) {
        ModelFile *own_file = unit->file;
        if (own_file) {
#ifdef NGB_ARM64
            bool first;
            UnitFile *data_file = ngb::unit_data_file(&own_file->pack, &first);
#else
            UnitFile *data_file = (UnitFile *)pack_entry(
                &own_file->pack, UNIT_OWN_FILE_DATA_FILE);
#endif
            if (data_file) {
#ifdef NGB_ARM64
                if (first) {
#else
                // @bug logic: the moves offset normally becomes a pointer at or
                // above the file base. a file with no moves keeps zero there,
                // so every lookup adds the base to the other pointers again
                if ((char *)data_file > (char *)data_file->moves) {
                    unit_file_relocate(data_file);
#endif
                    unit_rule_ranges_fill(data_file);
                    unit_file_check(data_file);
                }
                result = ((void **)data_file)[section];
            }
        }
    }
    return result;
}
