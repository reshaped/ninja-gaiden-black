// substitute meshes for reflected stage pieces and objects

#include "file/pack.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/mirror.h"
#include "stage/piece.h"
#include "stage/stage.h"
#include "unit/part.h"
#include "unit/unit.h"

#define STAND_INS_MAGIC 0x69666572
#define STAND_INS_VERSION 0x32303030

struct StandIn {
    int mesh; // the mesh itself, another, or below 0 for none
    int unk_4;
};

struct StandInTable {
    unsigned int magic;
    unsigned int version;
    StandIn stand_ins[1]; // one for each of the file's meshes
};

void stand_ins_queue(Mirror *mirror);
void stage_stand_ins_queue(Stage *stage);
void unit_stand_ins_queue(Unit *unit, Mirror *mirror);
void unit_part_stand_in_queue(Unit *unit, int index, StandInTable *table,
                              Mirror *mirror);
void node_stand_in_queue(Model *model, ModelNode *node, StandInTable *table);

static inline ModelNode *stand_in_node_take(void)
{
    if (stand_in_node_count >= STAND_IN_NODES) {
        return 0;
    }
    return &stand_in_nodes[stand_in_node_count++];
}

unsigned int stand_in_node_count;

ModelNode stand_in_nodes[STAND_IN_NODES];

// the file's table, or null. the extras must hold MODEL_EXTRA_STAND_INS, which
// isn't tested
StandInTable *model_file_stand_ins(ModelFile *file)
{
    StandInTable *table = 0;
    if (file->pack.count > MODEL_SECTION_EXTRAS) {
        Pack *extras = pack_child_at(&file->pack, MODEL_SECTION_EXTRAS);
        if (extras) {
            table = (StandInTable *)pack_entry(extras, MODEL_EXTRA_STAND_INS);
            if (table && (table->magic != STAND_INS_MAGIC ||
                          table->version != STAND_INS_VERSION)) {
                table = 0;
            }
        }
    }
    return table;
}

void mirror_stand_ins_queue(Mirror *mirror)
{
    stand_ins_queue(mirror);
}

// @hack link: passing the unused mirror argument to unit_part_stand_in_queue
// preserves the argument in unit_stand_ins_queue
void stand_ins_queue(Mirror *mirror)
{
    stand_in_node_count = 0;
    for (unsigned int i = 0; i < STAGES; i++) {
        stage_stand_ins_queue(&stages[i]);
    }
    for (unsigned int i = 0; i < UNITS; i++) {
        unit_stand_ins_queue(&units[i], mirror);
    }
}

void stage_stand_ins_queue(Stage *stage)
{
    if (stage->used != 1) {
        return;
    }
    Model *model = stage->model;
    if (!model || !model->nodes.made) {
        return;
    }
    StandInTable *table = model_file_stand_ins(model->file);
    if (!table) {
        return;
    }
    for (int i = 0; i < STAGE_PIECES; i++) {
        StagePiece *piece = &stage->pieces[i];
        if (piece->used && piece->shown) {
            ModelNode *node = piece->node;
            if (node->shown) {
                node_stand_in_queue(stage->model, node, table);
            }
        }
    }
}

void unit_stand_ins_queue(Unit *unit, Mirror *mirror)
{
    unsigned int count = unit_part_count(unit);
    if (!count || !(unit->alpha > 0.0F)) {
        return;
    }
    StandInTable *table = model_file_stand_ins(unit->model->file);
    if (!table || unit->family == UNIT_CHARACTER ||
        unit->family != UNIT_OBJECT) {
        return;
    }
    for (unsigned int i = 0; i < count; i++) {
        if (unit->part_used[i]) {
            unit_part_stand_in_queue(unit, i, table, mirror);
        }
    }
}

void unit_part_stand_in_queue(Unit *unit, int index, StandInTable *table,
                              Mirror *mirror)
{
    int entry = unit->part_entries[index];
    ModelNode *node = unit->part_nodes[index];
    ModelFile *file = unit->model->file;
    // @hack redundant: look up the part's tree entry and discard the result
    model_tree_entry(unit->model, entry);
    int kind = model_file_mesh(file, entry)->kind;
    if (node->shown &&
        (kind == MESH_KIND_PLACED_PART || kind == MESH_KIND_PART)) {
        node_stand_in_queue(unit->model, node, table);
    }
}

void node_stand_in_queue(Model *model, ModelNode *node, StandInTable *table)
{
    if (!node->shown) {
        return;
    }
    int mesh = table->stand_ins[node->mesh_index].mesh;
    if (mesh == node->mesh_index) {
        node_mesh_queue(model, node, DRAW_GROUP_MIRROR);
        return;
    }
    if (mesh < 0) {
        return;
    }
    ModelNode *copy = stand_in_node_take();
    if (!copy) {
        return;
    }
    *copy = *node;
    copy->mesh_index = mesh;
    copy->mesh = model_mesh(model, mesh);
    node_mesh_queue(model, copy, DRAW_GROUP_MIRROR);
}
