#include "file/pack.h"

#ifndef NGB_ARM64
void pointer_tree_relocate(unsigned int *root, unsigned int base, int depth)
{
    unsigned int *at[POINTER_TREE_LEVELS]; // the walk's place in each level
    if (depth > POINTER_TREE_LEVELS) {
        return;
    }
    at[0] = root;
    int level = 0;
    for (;;) {
        while (*at[level]) {
            if (base > *at[level]) {
                *at[level] += base;
            }
            if (depth - level - 1 > 0) {
                at[level + 1] = (unsigned int *)*at[level];
                level++;
            } else {
                at[level]++;
            }
        }
        if (level <= 0) {
            break;
        }
        level--;
        at[level]++;
    }
}
#endif

int pack_relocate(Pack *pack)
{
    if (pack->relocated) {
        return 1;
    }
#ifndef NGB_ARM64
    int *entry = (int *)((char *)pack + pack->offsets);
    for (unsigned int left = pack->count; left != 0; left--, entry++) {
        if (*entry) {
            *entry += (int)pack;
        }
    }
#endif
    pack->relocated = 1;
    return 0;
}
