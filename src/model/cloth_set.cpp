// prepare cloth meshes at load time and create per-node cloth instances

#include "file/pack.h"
#include "math/vector.h"
#include "model/cloth.h"
#include "model/file.h"
#include "model/mesh.h"
#include "system/heap.h"

void cloth_points_start(ClothPoint *points, const ClothAnchor *anchors,
                        int count);

#ifndef NGB_ARM64
// entry `index` of the table `offset` bytes into block
static inline void *block_entry(void *block, int offset, int index)
{
    return ((void **)((char *)block + offset))[index];
}

#endif

// return the mesh's pack of ClothMeshes, or null
//
// @hack type: a signed comparison with section->count, not a call to pack_child
static inline Pack *mesh_cloth_meshes(ModelFile *file, int mesh)
{
    Pack *section = pack_child_at(&file->pack, MODEL_SECTION_CLOTHS);
    if (section && mesh < (int)section->count) {
        return pack_children(section)[mesh];
    }
    return 0;
}

// return the mesh's ClothMesh at index, or null
//
// @hack type: a signed comparison with cloth_meshes->count, not a call to
// pack_child
static inline ClothMesh *mesh_cloth_mesh(ModelFile *file, int mesh, int index)
{
    Pack *section = pack_child_at(&file->pack, MODEL_SECTION_CLOTHS);
    if (section) {
        Pack *cloth_meshes = pack_children(section)[mesh];
        if (cloth_meshes && index < (int)cloth_meshes->count) {
#ifdef NGB_ARM64
            return ngb::model_cloth(file, pack_children(cloth_meshes)[index]);
#else
            return (ClothMesh *)pack_children(cloth_meshes)[index];
#endif
        }
    }
    return 0;
}

Heap *cloth_heap = 0;

// @hack spelling: block_entry, not pack_entry and model_file_mesh
void model_file_cloths_load(ModelFile *file, Pack *cloths)
{
    for (unsigned int i = 0; i < cloths->count; i++) {
#ifdef NGB_ARM64
        Pack *cloth_meshes = pack_child_at(cloths, i);
        Mesh *mesh = model_file_mesh(file, i);
#else
        Pack *cloth_meshes = (Pack *)block_entry(cloths, cloths->offsets, i);
        Pack *section =
            (Pack *)block_entry(file, file->pack.offsets, MODEL_SECTION_MESHES);
        Mesh *mesh = (Mesh *)block_entry(section, section->offsets, i);
#endif
        if (!cloth_meshes) {
            continue;
        }
        mesh->keeps_inverse = 1;
        pack_relocate(cloth_meshes);
        float largest = 1.0F;
        for (unsigned int j = 0; j < cloth_meshes->count; j++) {
#ifdef NGB_ARM64
            ClothMesh *cloth_mesh =
                ngb::model_cloth(file, pack_child_at(cloth_meshes, j));
#else
            ClothMesh *cloth_mesh = (ClothMesh *)block_entry(
                cloth_meshes, cloth_meshes->offsets, j);
            cloth_mesh->anchors_offset += (int)cloth_mesh;
            cloth_mesh->vertices_offset += (int)cloth_mesh;
            cloth_mesh->start_normals_offset += (int)cloth_mesh;
            cloth_mesh->triangles_offset += (int)cloth_mesh;
#endif
            largest = largest > cloth_mesh->sphere_scale
                          ? largest
                          : cloth_mesh->sphere_scale;
        }
        model_file_mesh_sphere_scale(file, i, largest);
    }
}

ClothSet *node_cloths_new(ModelFile *file, int mesh)
{
    int count = 0;
    Pack *cloth_meshes = mesh_cloth_meshes(file, mesh);
    if (cloth_meshes) {
        count = cloth_meshes->count;
    }
    if (!count) {
        return 0;
    }
    ClothSet *set = (ClothSet *)heap_alloc(cloth_heap, sizeof(ClothSet), 0);
    if (!set) {
        return 0;
    }
    set->count = 0;
    set->hold = 0;
    set->weight = 0.0F;
    set->cloths = (Cloth *)heap_alloc(cloth_heap, count * sizeof(Cloth), 0);
    if (!set->cloths) {
        heap_free(cloth_heap, set);
        return 0;
    }
    Cloth *cloth = set->cloths;
    for (int i = 0; i < count; i++) {
        // @hack redundant: mesh_cloth_mesh looks up the pack again.
        // cloth_meshes already points to it
        ClothMesh *cloth_mesh = mesh_cloth_mesh(file, mesh, i);
        cloth->points = (ClothPoint *)heap_alloc(
            cloth_heap, cloth_mesh->anchor_count * sizeof(ClothPoint),
            __alignof(ClothPoint));
        if (!cloth->points) {
            break;
        }
        cloth_points_start(cloth->points, cloth_mesh->anchors,
                           cloth_mesh->anchor_count);
        cloth->count = cloth_mesh->anchor_count;
        cloth->settling_steps = CLOTH_UNPLACED;
        cloth->keep_normals = 0;
        cloth->keep_above = 0;
        cloth->stiffness = 0.0F;
        cloth->mesh = cloth_mesh;
        cloth++;
        set->count++;
    }
    return set;
}

// put the points at their anchors, still, though not yet in the world
void cloth_points_start(ClothPoint *points, const ClothAnchor *anchors,
                        int count)
{
    for (; count > 0; count--, points++, anchors++) {
        points->position.x = anchors->position[0];
        points->position.y = anchors->position[1];
        points->position.z = anchors->position[2];
        points->position.w = 1.0F;
        vector_copy(&points->previous, &points->position);
        vector_set(&points->velocity, 0.0F, 0.0F, 0.0F, 1.0F);
    }
}

void node_cloths_free(ClothSet *set)
{
    if (!set) {
        return;
    }
    Cloth *cloth = set->cloths;
    for (char i = 0; i < set->count; i++, cloth++) {
        heap_free(cloth_heap, cloth->points);
    }
    heap_free(cloth_heap, set->cloths);
    heap_free(cloth_heap, set);
}
