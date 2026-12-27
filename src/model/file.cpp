#include <algorithm>
#include "file/pack.h"
#include "math/vector.h"
#include "model/cloth.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/shape.h"

// MODEL_EXTRA_RANDOM_TABLES's magic, "RAND" then "0001"
#define RANDOM_TABLES_TAG 0x444e4152
#define RANDOM_TABLES_VERSION 0x31303030

void xpr_section_load(ModelFile *file, Pack *xpr);
void cloths_section_load(ModelFile *file, Pack *cloths);
void extras_section_load(ModelFile *file, Pack *extras);
void shapes_section_load(ModelFile *file, Pack *shapes);
void model_file_shapes_mark(ModelFile *file, Pack *shapes);
static inline ModelPointTable *model_file_points(ModelFile *file)
{
    Pack *extras = pack_child(&file->pack, MODEL_SECTION_EXTRAS);
    if (!extras) {
        return 0;
    }
    return (ModelPointTable *)pack_child(extras, MODEL_EXTRA_POINTS);
}
static inline Pack *pack_child_if_any(Pack *pack, unsigned int index)
{
    if (!pack) {
        return 0;
    }
    return pack_child(pack, index);
}
static inline void pack_relocate_if_any(Pack *pack)
{
    if (pack) {
        pack_relocate(pack);
    }
}
static inline void extra_relocate(ModelFile *file, unsigned int index)
{
    pack_relocate_if_any(pack_child_if_any(
        pack_child_if_any(&file->pack, MODEL_SECTION_EXTRAS), index));
}
static inline Pack *model_file_random(ModelFile *file)
{
    Pack *extras = pack_child(&file->pack, MODEL_SECTION_EXTRAS);
    if (!extras) {
        return 0;
    }
    Pack *random = pack_children(extras)[MODEL_EXTRA_RANDOM_TABLES];
    if (!random) {
        return 0;
    }
    if (random->magic_words[0] != RANDOM_TABLES_TAG ||
        random->magic_words[1] != RANDOM_TABLES_VERSION) {
        return 0;
    }
    return random;
}
// the second table stores a mask per child. without it, second_table points to
// offsets
static inline int *random_masks(Pack *random)
{
    if (random->offsets == random->second_table) {
        return 0;
    }
    return (int *)((char *)random + random->second_table);
}
// the ids of the section's children, in rising order
static inline unsigned short *section_ids(Pack *section)
{
    if (section->offsets == section->second_table) {
        return 0;
    }
    return (unsigned short *)((char *)section + section->second_table);
}

// by ModelSection, null for a section that needs no more than relocating
ModelSectionHandler model_section_loaders[MODEL_SECTIONS] = {
    0,
    xpr_section_load,
    0,
    0,
    0,
    0,
    cloths_section_load,
    extras_section_load,
    shapes_section_load,
    0,
};

unsigned char model_file_section_kind(ModelFile *file, int section)
{
    return model_file_info(file)->section_kinds[section];
}

int model_file_point_count(ModelFile *file)
{
    if (!file) {
        return 0;
    }
    ModelPointTable *points = model_file_points(file);
    if (!points) {
        return 0;
    }
    return points->count;
}

int model_file_point(float *position, ModelFile *file, int index)
{
    if (!file) {
        return -1;
    }
    ModelPointTable *points = model_file_points(file);
    if (!points) {
        return -1;
    }
    ModelPoint *point = &points->points[index];
    position[0] = point->position[0];
    position[1] = point->position[1];
    position[2] = point->position[2];
    return point->part;
}

Pack *model_file_find_id(ModelFile *file, unsigned short id)
{
    // @hack spelling: a section count test and pack_child_at, not one call to
    // pack_child
    if (file->pack.count <= MODEL_SECTION_IDS) {
        return 0;
    }
    Pack *ids = pack_child_at(&file->pack, MODEL_SECTION_IDS);
    if (!ids) {
        return 0;
    }
    unsigned int count = ids->count;
    unsigned short *first = section_ids(ids);
    unsigned short *last = first + count;
    unsigned short *found = std::lower_bound(first, last, id);
    if (found != last && *found == id) {
        return pack_child_at(ids, found - first);
    }
    return 0;
}

int model_file_load(ModelFile *file)
{
    if (pack_relocate(&file->pack)) {
        return model_file_info(file)->mesh_count;
    }
    ModelFileInfo *info = model_file_info(file);
    for (unsigned int i = 0; i < file->pack.count; i++) {
        Pack *section = pack_child_at(&file->pack, i);
        if (info->section_kinds[i] == MODEL_SECTION_PACKED) {
            pack_relocate(section);
        }
        if (info->section_kinds[i] != MODEL_SECTION_ABSENT &&
            model_section_loaders[i]) {
            model_section_loaders[i](file, section);
        }
    }
    return info->mesh_count;
}

void xpr_section_load(ModelFile *file, Pack *xpr)
{
    model_file_xpr_bind(file, (XPR_HEADER *)xpr);
}

void cloths_section_load(ModelFile *file, Pack *cloths)
{
    model_file_cloths_load(file, cloths);
}

// nothing reads extras 3 and 8
//
// @hack redundant: the extras section is looked up again for the test and each
// child, though extras already points to it
void extras_section_load(ModelFile *file, Pack *extras)
{
    if (!pack_entry(&file->pack, MODEL_SECTION_EXTRAS)) {
        return;
    }
    extra_relocate(file, MODEL_EXTRA_PTWV);
    extra_relocate(file, MODEL_EXTRA_RANDOM_TABLES);
    extra_relocate(file, 3);
    extra_relocate(file, MODEL_EXTRA_COLOR_SETS);
    extra_relocate(file, 8);
    extra_relocate(file, MODEL_EXTRA_BUBBLES);
    extra_relocate(file, MODEL_EXTRA_FS01);
    extra_relocate(file, MODEL_EXTRA_VERTEX_COLORS);
    extra_relocate(file, MODEL_EXTRA_STREAKS);
    extra_relocate(file, MODEL_EXTRA_OCP2);
}

void shapes_section_load(ModelFile *file, Pack *shapes)
{
    model_file_shapes_mark(file, shapes);
}

void model_file_tree_walk(ModelFile *file, int part, PartTreeVisit visit,
                          PartTreeFilter filter, void *context)
{
    PartTreeEntry *entry = model_file_tree_entry(file, part);
    visit(part, context);
    if (entry) {
        for (int i = 0; i < entry->child_count; i++) {
            int child = entry->children[i];
            if (filter(child, context)) {
                model_file_tree_walk(file, child, visit, filter, context);
            }
        }
    }
}

void model_file_mesh_sphere_scale(ModelFile *file, int mesh_index, float scale)
{
    Mesh *mesh = model_file_mesh(file, mesh_index);
    Vector *sphere = &mesh->sphere;
    if (!mesh->keeps_zero_scale && mesh->scale == 0.0F) {
        mesh->scale = 1.0F;
    }
    if (scale == 0.0F && sphere->w < 0.0F) {
        return;
    }
    if (scale <= 0.0F) {
        sphere->w *= -1.0F;
        int count = mesh->part_count;
        for (int i = 0; i != count; i++) {
            mesh->parts[i].sphere.w *= -1.0F;
        }
    } else {
        scale /= mesh->scale;
        // @bug logic: storing the ratio rather than the new scale gives the
        // next call the wrong divisor unless the old scale was 1
        mesh->scale = scale;
        vector_scale_all(sphere, sphere, scale);
        int count = mesh->part_count;
        for (int i = 0; i != count; i++) {
            sphere = &mesh->parts[i].sphere;
            vector_scale_all(sphere, sphere, scale);
        }
    }
}

int model_file_random_tables(RandomTables *to, ModelFile *file)
{
    to->ints = 0;
    to->floats = 0;
    to->ints_mask = 0;
    to->floats_mask = 0;
    Pack *random = model_file_random(file);
    if (!random) {
        return 0;
    }
    int *masks = random_masks(random);
    if (!masks) {
        return 0;
    }
#ifdef NGB_ARM64
    PackEntries tables = pack_children(random);
    int *ints = (int *)tables[0];
#else
    int **tables = (int **)pack_children(random);
    int *ints = tables[0];
#endif
    if (!ints) {
        return 0;
    }
    float *floats = (float *)tables[1];
    if (!floats) {
        return 0;
    }
    to->ints = ints;
    to->floats = floats;
    to->ints_mask = masks[0];
    to->floats_mask = masks[1];
    return 1;
}

// if a shape blocks cloth, its mesh node stores the inverse matrix that
// transforms the cloth into the shape's space
//
// @hack redundant: each shape repeats the section lookup and test even though
// shapes already holds the result
void model_file_shapes_mark(ModelFile *file, Pack *shapes)
{
    for (unsigned int i = 0; i < shapes->count; i++) {
        ModelShape *shape = model_file_shape(file, i);
        if (shape && (shape->flags & MODEL_SHAPE_BLOCKS_CLOTH)) {
            model_file_mesh(file, i)->keeps_inverse = 1;
        }
    }
}

int model_shape_class(int kind)
{
    ModelShapeClass classes[] = {
        MODEL_SHAPE_CLASS_BOX,     MODEL_SHAPE_CLASS_BOX,
        MODEL_SHAPE_CLASS_BOX,     MODEL_SHAPE_CLASS_CAPSULE,
        MODEL_SHAPE_CLASS_CAPSULE, MODEL_SHAPE_CLASS_SPHERE,
        MODEL_SHAPE_CLASS_SPHERE};
    return classes[kind];
}
