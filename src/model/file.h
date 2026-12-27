// model files store meshes, materials, textures and the part hierarchy in
// separate sections. the info block gives the counts
#ifndef MODEL_FILE_H
#define MODEL_FILE_H

#include <d3d8types.h>

#ifdef NGB_ARM64
#include "model_bindings.h"
#endif
#include "file/pack.h"
#include "file/pointer_word.h"
#include "render/xpr.h"

struct Mesh;
struct ModelShape;

enum ModelSection {
    MODEL_SECTION_MESHES = 0,
    MODEL_SECTION_XPR = 1,
    MODEL_SECTION_PART_TREE = 2,
    MODEL_SECTION_COLLISION = 3, // collision/mesh.h
    MODEL_SECTION_TEXTURE_ANIMATIONS = 4,
    MODEL_SECTION_MORPHS = 5,
    MODEL_SECTION_CLOTHS = 6,
    MODEL_SECTION_EXTRAS = 7,
    MODEL_SECTION_SHAPES = 8,
    MODEL_SECTION_IDS = 9,
    MODEL_SECTIONS = 10
};

// the children of MODEL_SECTION_EXTRAS
enum ModelExtra {
    MODEL_EXTRA_PTWV = 0, // the PTWV file (effect/water.cpp)
    MODEL_EXTRA_STAND_INS = 1, // render/stand_in.cpp's table
    MODEL_EXTRA_RANDOM_TABLES = 2, // read by model_file_random_tables
    MODEL_EXTRA_POINTS = 4, // a ModelPointTable
    MODEL_EXTRA_COLOR_SETS = 5, // model/material_fade.h
    MODEL_EXTRA_SELECTIONS = 6, // unit/routine.cpp's PartSelectionTable
    MODEL_EXTRA_BUBBLES = 9, // the BBL1 file (stage/piece/bubbles.cpp)
    MODEL_EXTRA_FS01 = 10, // the FS01 file (stage/piece/fs01.cpp)
    MODEL_EXTRA_VERTEX_COLORS = 11, // model/stage_mesh.h
    MODEL_EXTRA_STREAKS = 12, // stage/piece/weather.cpp's streaks
    MODEL_EXTRA_OCP2 = 13 // the OCP2 file (stage/piece/ocp2.cpp)
};

// packed sections contain another Pack. the game treats all other section kinds
// alike
enum ModelSectionKind { MODEL_SECTION_ABSENT = 0, MODEL_SECTION_PACKED = 1 };

// its pack's entries are its sections, null for any it lacks. the pack's
// second_table leads to its ModelFileInfo
struct ModelFile {
    Pack pack;
};

// the kinds of model file that are treated apart
enum ModelFileKind {
    MODEL_FILE_NO_NODES = 3, // a unit that uses the file makes no nodes
    // the owning stage's handlers are called as the file is loaded and released
    // (stage/dispatch.h)
    MODEL_FILE_STAGE_HANDLED = 4
};

struct ModelFileInfo {
    char unk_0[2];
    short mesh_count;
    unsigned char section_kinds[MODEL_SECTIONS]; // ModelSectionKind
    char unk_e[8];
    short part_count; // the first meshes are its parts'
    char unk_18[8];
    short extra_mesh_first; // a run of meshes after the parts'
    short extra_mesh_count;
    short tilt_mesh_first; // the meshes unit_node_tilts_each visits
    short tilt_mesh_count;
    char unk_28[8];
    unsigned char light_each_mesh; // while 0, one mesh's light serves all
    unsigned char kind; // a ModelFileKind
};

// the ModelXprHeader.version whose materials model_file_xpr_bind shows
#define MODEL_XPR_SHOWN_VERSION 0x3c
// ModelXprHeader.textures of an XPR without any
#define MODEL_TEXTURES_NONE ((D3DTexture *)0x80000000)

// the first block of MODEL_SECTION_XPR
struct ModelXprHeader {
    char block_head[8]; // the block's mark and size (render/xpr.h)
    unsigned int version;
    unsigned int texture_count;
    char unk_10[8];
    D3DTexture *textures; // the first, once model_file_xpr_bind has run
    // byte offset from the XPR start. zero places data directly after the
    // headers
    unsigned int data_offset;
    unsigned int data_size; // in bytes, where data_offset isn't 0
};

struct ModelXpr {
    XPR_HEADER header;
    ModelXprHeader model_header;
};

#ifdef NGB_ARM64
#define MODEL_XPR_TEXTURES(xpr) (ngb::model_header(&(xpr)->header)->textures)
#else
#define MODEL_XPR_TEXTURES(xpr) ((xpr)->model_header.textures)
#endif

// the focus part is the first child of the entry returned for this selector
#define PART_TREE_FOCUS (-1)
#define PART_TREE_NO_PARENT (-1) // PartTreeEntry.parent of the root

// one of PartTreeEntry's children, read by its low byte
struct PartTreeChild {
    char part;
    char part_high;
};

// a part's entry of MODEL_SECTION_PART_TREE
struct PartTreeEntry {
    char unk_0[2];
    union {
        short parent; // or PART_TREE_NO_PARENT
        char parent_part; // parent's low byte
    };
    union {
        short child_count;
        char child_part_count; // child_count's low byte
    };
    char unk_6[2];
    union {
        short children[1]; // the parts, child_count of them
        PartTreeChild child_parts[1];
        unsigned short first_child;
    };
};

typedef void (*ModelSectionHandler)(ModelFile *file, Pack *section);
typedef void (*PartTreeVisit)(int part, void *context);
// return 0 to pass over a part and those below it
typedef int (*PartTreeFilter)(int part, void *context);

struct ModelPoint {
    int part;
    char unk_4[0xc];
    float position[3]; // in the part's space
    int unk_1c;
};
struct ModelPointTable {
    int count;
    char unk_4[0xc];
    ModelPoint points[1]; // count of them
};

// two tables of random numbers. each has its mask + 1 entries
struct RandomTables {
    int *ints; // or null
    float *floats; // or null
    int ints_mask;
    int floats_mask;
};

// stage pieces only use tables with exactly 0x400 entries
#define RANDOM_TABLE_MASK 0x3ff

// return the file's info, or null for a file without one
inline ModelFileInfo *model_file_info(ModelFile *file)
{
    if (file->pack.offsets == file->pack.second_table) {
        return 0;
    }
    return (ModelFileInfo *)((char *)file + file->pack.second_table);
}

// return mesh_count from the info block. the file must have one
//
// @hack link: inline, not a plain function, though the call stays out of line.
// this keeps actor_unit_point's register choice for the unit's model
inline int model_file_mesh_count(ModelFile *file)
{
    return model_file_info(file)->mesh_count;
}

// index must be below the file's mesh count
inline Mesh *model_file_mesh(ModelFile *file, int index)
{
#ifdef NGB_ARM64
    return ngb::model_mesh(file, index);
#else
    return (Mesh *)pack_entry(pack_child_at(&file->pack, MODEL_SECTION_MESHES),
                              index);
#endif
}
// null if the mesh has no shape
inline ModelShape *model_file_shape(ModelFile *file, int index)
{
    Pack *shapes = pack_child_at(&file->pack, MODEL_SECTION_SHAPES);
    if (!shapes) {
        return 0;
    }
    return (ModelShape *)pack_entry(shapes, index);
}

// return section 1 of Unit.file, or null if absent. this section holds object
// data or a model's XPR
//
// @hack link: __forceinline in place of inline keeps this call inside
// object_drive_run and preserves its caller objects_step
__forceinline char *model_file_section_1(ModelFile *file)
{
    char *section;
    if (file->pack.count < 2) {
        section = 0;
    } else {
        section = (char *)pack_entry(&file->pack, 1);
    }
    return section;
}

// return a section, or null for a null file or one without it
inline void *model_file_section(ModelFile *file, unsigned int section)
{
    void *entry = 0;
    if (file && file->pack.count > section) {
        entry = pack_entry(&file->pack, section);
    }
    return entry;
}
// return the address `offset` bytes into section 1. for a file without it,
// the offset itself comes back
inline char *model_file_section_1_at(ModelFile *file, int offset)
{
    char *section = model_file_section_1(file);
    if (section) {
        return section + offset;
    }
    return WORD_AS_POINTER(char *, offset);
}

// accept a part index below the tree count or PART_TREE_FOCUS. a missing tree
// or entry returns null
inline PartTreeEntry *model_file_tree_entry(ModelFile *file, int part)
{
    Pack *section = pack_child_at(&file->pack, MODEL_SECTION_PART_TREE);
    if (!section) {
        return 0;
    }
    PartTreeEntry *entry;
    if (part < 0) {
        entry =
            section->offsets == section->second_table
                ? 0
                : (PartTreeEntry *)((char *)section + section->second_table);
    } else {
        entry = (PartTreeEntry *)pack_entry(section, part);
    }
    return entry;
}

// null if the XPR has no textures
D3DTexture *model_file_texture(ModelFile *file, int index);
inline D3DTexture *model_file_texture_inline(ModelFile *file,
                                             unsigned short index)
{
    D3DTexture *textures = MODEL_XPR_TEXTURES(
        (ModelXpr *)pack_entry(&file->pack, MODEL_SECTION_XPR));
    if (textures == MODEL_TEXTURES_NONE) {
        return 0;
    }
    return &textures[index];
}

// requires the info section
unsigned char model_file_section_kind(ModelFile *file, int section);

// prepare the file once and return its mesh count. requires the info section
int model_file_load(ModelFile *file);
// return the child of MODEL_SECTION_IDS with this id, or null
Pack *model_file_find_id(ModelFile *file, unsigned short id);
// return how many points the file has, 0 for a null file
int model_file_point_count(ModelFile *file);
// copy a point's place, three floats, to `position`, and return its part. it
// returns -1 for a null file or one without points. index must be below the
// point count
int model_file_point(float *position, ModelFile *file, int index);
// visit the part, and each part below it that filter passes, depth first
void model_file_tree_walk(ModelFile *file, int part, PartTreeVisit visit,
                          PartTreeFilter filter, void *context);
// scale the mesh and part bounding spheres. zero makes the radii negative,
// keeping the mesh visible even after later positive scales
//
// @bug logic: storing the ratio to the old scale instead of the new scale
// distorts subsequent resizes unless the old scale was 1
void model_file_mesh_sphere_scale(ModelFile *file, int mesh_index, float scale);
// take the tables of MODEL_EXTRA_RANDOM_TABLES. it returns 0, and leaves them
// null, for a file that lacks either
int model_file_random_tables(RandomTables *to, ModelFile *file);

// the two functions below need an XPR with one of render/xpr.h's magics. they
// read any other through an unset pointer

// bind runs, materials and textures once per file. XPR indices become pointers
// in place. enable write combining on push buffers or on all data if
// data_offset is nonzero
void model_file_xpr_bind(ModelFile *file, XPR_HEADER *xpr);
// make the XPR's data cached again, before its memory is freed
void xpr_data_cache(XPR_HEADER *xpr);

#endif
