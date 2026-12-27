#include "model/file.h"
#include "model/material.h"
#include "model/material_fade.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_pass.h"
#include "render/pass_states.h"
#include "render/state_cache.h"

void model_mesh_visit_parts(Model *model, int mesh_index,
                            MeshPartVisitor visitor, void *context);
Model models[MODELS];

int model_part_count(Model *model)
{
    return model_file_info(model->file)->part_count;
}

int mesh_part_emissive_set(MeshPartVisit *visit, void *color)
{
    MeshLighting *lighting = material_lighting(visit->part->material);
    if (lighting) {
        const float *from = (const float *)color;
        lighting->material.Emissive.r = from[0];
        lighting->material.Emissive.g = from[1];
        lighting->material.Emissive.b = from[2];
    }
    return 1;
}

Model *model_acquire(ModelFile *file, int make)
{
    Model *model = models;
    while (model->use == MODEL_IN_USE) {
        model++;
    }
    if (model->use > 0) {
        return 0;
    }
    model->use += MODEL_IN_USE;
    model->file = file;
    // @bug memory: failure returns null without freeing this model or its
    // nodes. only models_release_all recovers them
    if (model_file_load(file) < 0) {
        return 0;
    }
    if (!node_list_make(model->file, &model->nodes, make)) {
        return 0;
    }
    return model;
}

void model_release(Model *model)
{
    if (model->use > 0) {
        model->use -= MODEL_IN_USE;
        material_fades_end(model);
        nodes_free(model->nodes.first);
        model->nodes.first = 0;
        model->nodes.made = 0;
    }
}

void models_release_all(void)
{
    Model *model = models;
    do {
        model_release(model);
    } while (!(model++->use & MODEL_LAST));
}

void mesh_draw(Mesh *mesh, const Matrix *world, PassStates *states, float alpha)
{
    StateCommand *mesh_last = 0; // the last of the mesh's draw commands
    PassStates *part_states = states; // next part with states
    if (steps_left().count) {
        return;
    }
    world_set_cached(world);
    if (states && states->key == PASS_STATES_MESH) {
        state_commands_apply(states->before);
        if (states->draw) {
            mesh_last = states->draw;
            while (mesh_last->next) {
                mesh_last = mesh_last->next;
            }
        }
        part_states = states->next;
    }
    MeshPart *part = mesh->parts;
    for (unsigned int i = 0; i < mesh->part_count; part++, i++) {
        PassDrawStates commands;
        commands.before = 0;
        commands.draw = 0;
        commands.after = 0;
        if (part_states && part_states->key == (int)i) {
            commands.before = part_states->before;
            if (mesh_last) {
                // @bug logic: the link outlasts the part. the parts up to the
                // next one with states run this part's draw commands too
                mesh_last->next = part_states->draw;
                commands.draw = states->draw;
            } else {
                commands.draw = part_states->draw;
            }
            commands.after = part_states->after;
            part_states = part_states->next;
        } else if (mesh_last) {
            commands.draw = states->draw;
        }
        material_draw(part->material, &commands, alpha);
    }
    if (states && states->key == PASS_STATES_MESH) {
        state_commands_apply(states->after);
        if (mesh_last) {
            mesh_last->next = 0;
        }
    }
}

void mesh_draw_pass(const Matrix *world, Mesh *mesh, PassStates *states,
                    unsigned char pass, float alpha)
{
    StateCommand *mesh_last = 0;
    PassStates *part_states = states;
    if (steps_left().count) {
        return;
    }
    world_set_cached(world);
    if (states && states->key == PASS_STATES_MESH) {
        state_commands_apply(states->before);
        if (states->draw) {
            mesh_last = states->draw;
            while (mesh_last->next) {
                mesh_last = mesh_last->next;
            }
        }
        part_states = states->next;
    }
    MeshPart *part = mesh->parts;
    for (unsigned int i = 0; i < mesh->part_count; part++, i++) {
        PassDrawStates commands;
        commands.before = 0;
        commands.draw = 0;
        commands.after = 0;
        if (part->pass != pass) {
            if (part_states && part_states->key == (int)i) {
                part_states = part_states->next;
            }
            continue;
        }
        if (part_states && part_states->key == (int)i) {
            commands.before = part_states->before;
            if (mesh_last) {
                // @bug logic: the link outlasts the part, as in mesh_draw
                mesh_last->next = part_states->draw;
                commands.draw = states->draw;
            } else {
                commands.draw = part_states->draw;
            }
            commands.after = part_states->after;
            part_states = part_states->next;
        } else if (mesh_last) {
            commands.draw = states->draw;
        }
        material_draw(part->material, &commands, alpha);
    }
    if (states && states->key == PASS_STATES_MESH) {
        state_commands_apply(states->after);
        if (mesh_last) {
            mesh_last->next = 0;
        }
    }
}

void mesh_part_draw(Mesh *mesh, const Matrix *world, PassStates *states,
                    int part, float alpha)
{
    MeshPart *mesh_part = &mesh->parts[part];
    StateCommand *mesh_last = 0;
    PassStates *part_states = states;
    PassDrawStates commands;
    commands.before = 0;
    commands.draw = 0;
    commands.after = 0;
    if (steps_left().count) {
        return;
    }
    if (states && states->key == PASS_STATES_MESH) {
        state_commands_apply(states->before);
        if (states->draw) {
            mesh_last = states->draw;
            while (mesh_last->next) {
                mesh_last = mesh_last->next;
            }
        }
        part_states = states->next;
    }
    world_set_cached(world);
    while (part_states && part_states->key < part) {
        part_states = part_states->next;
    }
    if (part_states && part_states->key == part) {
        commands.before = part_states->before;
        if (mesh_last) {
            mesh_last->next = part_states->draw;
            commands.draw = states->draw;
        } else {
            commands.draw = part_states->draw;
        }
        commands.after = part_states->after;
    } else if (mesh_last) {
        commands.draw = states->draw;
    }
    material_draw(mesh_part->material, &commands, alpha);
    if (states && states->key == PASS_STATES_MESH) {
        state_commands_apply(states->after);
        if (mesh_last) {
            mesh_last->next = 0;
        }
    }
}

void model_visit_parts(Model *model, MeshPartVisitor visitor, void *context)
{
    int count = model_mesh_count(model);
    for (int i = 0; i < count; i++) {
        model_mesh_visit_parts(model, i, visitor, context);
    }
}

void model_mesh_visit_parts(Model *model, int mesh_index,
                            MeshPartVisitor visitor, void *context)
{
    MeshPartVisit visit;
    visit.model = model;
    visit.mesh = model_mesh(model, mesh_index);
    visit.mesh_index = mesh_index;
    visit.part = visit.mesh->parts;
    for (visit.part_index = 0; visit.part_index < visit.mesh->part_count_signed;
         visit.part++, visit.part_index++) {
        if (!visitor(&visit, context)) {
            break;
        }
    }
}
