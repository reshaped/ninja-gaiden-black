#include "character/info.h"
#include "item/info.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "object/info.h"
#include "unit/part.h"
#include "unit/unit.h"

int unit_part_count(Unit *unit)
{
    if (unit->family == UNIT_NO_FAMILY || !unit->shown || !unit->model ||
        !unit->model->nodes.made) {
        return 0;
    }
    switch (unit->family) {
    case UNIT_CHARACTER:
        if (character_infos[unit->record].in_use) {
            return unit->part_count;
        }
        break;
    case UNIT_OBJECT:
        if (object_infos[unit->record].used) {
            return object_infos[unit->record].part_count;
        }
        break;
    case UNIT_ITEM: {
        ItemInfo *info = &item_infos[unit->record];
        if (info->in_use) {
            return info->part_count;
        }
        break;
    }
    }
    return 0;
}

void unit_parts_visit(Unit *unit, NodeVisitor visit, void *context)
{
    Model *model = unit->model;
    int count = unit_part_count(unit);
    if (!count) {
        return;
    }
    for (int i = 0; i < count; i++) {
        if (!unit->part_used[i]) {
            continue;
        }
        if (!visit(unit->part_nodes[i], context)) {
            return;
        }
        PartTreeEntry *entry =
            model_tree_entry_inline(model, unit->part_entries[i]);
        if (!entry) {
            continue;
        }
        for (int j = 0; j < entry->child_count; j++) {
            // the outer loop already visits part meshes
            Mesh *mesh = model_mesh(model, entry->children[j]);
            if (mesh->kind == MESH_KIND_PLACED_PART ||
                mesh->kind == MESH_KIND_PART) {
                continue;
            }
            if (!visit(model_node_first(model, entry->children[j]), context)) {
                return;
            }
        }
    }
}
