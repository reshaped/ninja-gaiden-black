#include "file/pack.h"

#ifndef NGB_ARM64
// each CameraScriptProgram has one label list and four track program lists
struct CameraProgramList {
    int count;
    int *offsets;
};

// relocate the CameraScriptProgram whose offset is at slot, and slot too. with
// back set, undo it
void camera_program_relocate(int base, int *slot, bool back)
{
    if (!*slot) {
        return;
    }
    if (!back) {
        *slot += base;
        CameraProgramList *lists = (CameraProgramList *)*slot;
        lists[0].offsets = (int *)((char *)lists[0].offsets + base);
        lists[1].offsets = (int *)((char *)lists[1].offsets + base);
        lists[2].offsets = (int *)((char *)lists[2].offsets + base);
        lists[3].offsets = (int *)((char *)lists[3].offsets + base);
        lists[4].offsets = (int *)((char *)lists[4].offsets + base);
        for (int i = 0; lists[0].count > i; i++) {
            lists[0].offsets[i] += base;
        }
        for (int i = 0; lists[1].count > i; i++) {
            lists[1].offsets[i] += base;
        }
        for (int i = 0; lists[2].count > i; i++) {
            lists[2].offsets[i] += base;
        }
        for (int i = 0; lists[3].count > i; i++) {
            lists[3].offsets[i] += base;
        }
        for (int i = 0; lists[4].count > i; i++) {
            lists[4].offsets[i] += base;
        }
    } else {
        CameraProgramList *lists = (CameraProgramList *)*slot;
        for (int i = 0; lists[0].count > i; i++) {
            lists[0].offsets[i] -= base;
        }
        for (int i = 0; lists[1].count > i; i++) {
            lists[1].offsets[i] -= base;
        }
        for (int i = 0; lists[2].count > i; i++) {
            lists[2].offsets[i] -= base;
        }
        for (int i = 0; lists[3].count > i; i++) {
            lists[3].offsets[i] -= base;
        }
        for (int i = 0; lists[4].count > i; i++) {
            lists[4].offsets[i] -= base;
        }
        lists[0].offsets = (int *)((char *)lists[0].offsets - base);
        lists[1].offsets = (int *)((char *)lists[1].offsets - base);
        lists[2].offsets = (int *)((char *)lists[2].offsets - base);
        lists[3].offsets = (int *)((char *)lists[3].offsets - base);
        lists[4].offsets = (int *)((char *)lists[4].offsets - base);
        *slot -= base;
    }
}

// relocate the list whose offset is at slot, and slot too. with back set, undo
// it. -1 ends the list
void offset_list_relocate_minus_1_ended(int base, bool back, int **slot)
{
    int *list = *slot;

    if (!list) {
        return;
    }
    if (!back) {
        list = (int *)((char *)list + base);
        *slot = list;
        for (int i = 0; list[i] != -1; i++) {
            list[i] += base;
        }
    } else {
        for (int i = 0; list[i] != -1; i++) {
            list[i] -= base;
        }
        *slot = (int *)((char *)*slot - base);
    }
}

// offset_list_relocate_minus_1_ended for a list that 0 ends
void offset_list_relocate(int base, bool back, int **slot)
{
    int *list = *slot;

    if (!list) {
        return;
    }
    if (!back) {
        list = (int *)((char *)list + base);
        *slot = list;
        for (int i = 0; list[i]; i++) {
            list[i] += base;
        }
    } else {
        for (int i = 0; list[i]; i++) {
            list[i] -= base;
        }
        *slot = (int *)((char *)*slot - base);
    }
}

int camera_script_file_relocate(int *block, bool back)
{
    if (!block) {
        return 0;
    }
    camera_program_relocate((int)block, block, back);
    offset_list_relocate_minus_1_ended((int)block, back, (int **)&block[1]);
    return 1;
}

int model_camera_section_relocate(int *block, bool back)
{
    if (!block) {
        return 0;
    }
    camera_program_relocate((int)block, block, back);
    offset_list_relocate((int)block, back, (int **)&block[1]);
    offset_list_relocate((int)block, back, (int **)&block[2]);
    return 1;
}
#endif
