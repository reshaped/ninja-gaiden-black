// relocation converts file offsets to pointers. only pack_relocate and
// pointer_tree_relocate can safely run twice
#ifndef FILE_PACK_H
#define FILE_PACK_H

struct SceneStagedPrograms;

// a block with a table of its parts. a table's entry is the offset of its part
// from the pack's start, or 0 for none. on the xbox pack_relocate makes them
// pointers
struct Pack {
    union {
        char magic[8];
        int magic_words[2]; // magic as two words, a tag and a version
    };
    int relocated; // nonzero after pack_relocate
    char unk_c[4];
    union {
        unsigned int count; // the table's entries
        int count_signed; // the same word, for a signed compare
    };
    char unk_14[4];
    int offsets; // the table's offset
    // the offset of a second table, whose layout depends on the kind of pack. a
    // pack without a second table has the value of offsets here
    int second_table;
};

// the parts of a relocated pack. pack_child gives null for an index past the
// last, and the others don't check
#ifdef NGB_ARM64
// native pointers do not fit the file's table. leave each offset in the
// owning pack and form its pointer on access, including for nested packs
struct PackEntries {
    Pack *pack;

    Pack *operator[](unsigned int index) const
    {
        char *base = (char *)pack;
        unsigned int offset = ((unsigned int *)(base + pack->offsets))[index];
        return offset ? (Pack *)(base + offset) : 0;
    }
};

inline PackEntries pack_children(Pack *pack)
{
    PackEntries entries = {pack};
    return entries;
}
#else
inline Pack **pack_children(Pack *pack)
{
    return (Pack **)((char *)pack + pack->offsets);
}
#endif
inline Pack *pack_child(Pack *pack, unsigned int index)
{
    if (index < pack->count) {
        return pack_children(pack)[index];
    }
    return 0;
}
inline Pack *pack_child_at(Pack *pack, int index)
{
    return pack_children(pack)[index];
}
inline void *pack_entry(Pack *pack, int index)
{
    // @hack link: read entries through a local rather than
    // pack_children(pack)[index]. the local holds the code of trail_start
    // (effect/trail.cpp) and node_joint_place (model/joint.cpp) in place
#ifdef NGB_ARM64
    PackEntries entries = pack_children(pack);
#else
    void **entries = (void **)((char *)pack + pack->offsets);
#endif
    return entries[index];
}

// mark pack relocated, and on the xbox make pointers of its entries. it returns
// 1 if pack already was, else 0
int pack_relocate(Pack *pack);
// the id that ends a pack's list of its parts' ids
#define PACK_IDS_END 0xffff
// the part of pack with the given id, or null. pack must not be relocated, and
// its first part must be the list of its parts' ids
void *pack_find(Pack *pack, unsigned short id);

// a FogFile (lighting/fog.h) before its relocation
struct FogFileOffsets {
    int fogs;
    int fogs_second_half;
};

// relocate a scene's file (scene/scene.h): its lighting, its fog and its staged
// programs. the pack's own entries stay offsets, as pack_find needs them
#ifdef NGB_ARM64
void scene_file_relocate(Pack *pack, int bytes);
bool map_file_relocate(Pack *pack, int bytes);
#else
void scene_file_relocate(Pack *pack);
// relocate a map's file (map/file.h): the pack, and its lighting, its fog and
// its mark boxes. it always returns true
bool map_file_relocate(Pack *pack);
#endif
// relocate a scene's staged programs: its points, label lists and labels
void scene_staged_programs_relocate(struct SceneStagedPrograms *table);
// add base to each word of list, up to the 0 that ends it. list may be null
inline void offsets_relocate(int *list, int base)
{
    if (!list) {
        return;
    }
    for (; *list; list++) {
        *list += base;
    }
}
// relocate the ModelCameraSection (camera/settings.h) at block, or with back
// set make its pointers offsets again. it returns 0 for a null block, and
// else 1
int model_camera_section_relocate(int *block, bool back);
// model_camera_section_relocate for a map's camera script file. its first word
// is the offset of a CameraScriptProgram (camera/script.h). its second is the
// offset of a list that -1 ends, the camera paths that
// scene_command_camera_path picks from
int camera_script_file_relocate(int *block, bool back);
#define POINTER_TREE_LEVELS 3 // pointer_tree_relocate's deepest tree
// relocate a tree of zero-terminated lists. the final level points to data and
// earlier levels point to child lists. add base only to offsets below base.
// skip trees deeper than POINTER_TREE_LEVELS
void pointer_tree_relocate(unsigned int *root, unsigned int base, int depth);

#endif
