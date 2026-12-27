#include <d3d8types.h>
#include <string.h>
#include "lighting/node_light.h"
#include "model/alpha_fade.h"
#include "model/cloth.h"
#include "model/file.h"
#include "model/morph.h"
#include "model/node.h"
#include "render/pass_states.h"
#include "render/texture_animation.h"
#include "render/vertex_buffer_pool.h"

// take the last free node, or null
static inline ModelNode *node_take(unsigned int mesh_index)
{
    ModelNode *node = &nodes[NODES];
    while (node > nodes) {
        node--;
        if (!node->used) {
            node->used = 1;
            node->shown = 1;
            node->mesh_index = mesh_index;
            node->next_of_mesh = 0;
            node->first_of_next_mesh = 0;
            return node;
        }
    }
    return 0;
}

NodeMadeHook node_made_hook = 0;

NodeFreedHook node_freed_hook = 0;

ModelNode nodes[NODES];

// @hack link: clears the nodes in reverse order with one memset each although a
// single memset can clear the whole table. the loop keeps nodes_clear out of
// line in draw_task
void nodes_clear(void)
{
    ModelNode *node = &nodes[NODES];
    while (node > nodes) {
        node--;
        memset(node, 0, sizeof(*node));
    }
}

void node_init(ModelNode *node, ModelFile *file, ModelNodeList *list)
{
    node->list = list;
    node->mesh = model_file_mesh(file, node->mesh_index);
    node->states = 0;
    node->matrix = 0;
    node->inverse = 0;
    node->alpha = 1.0F;
    node->scale = 1.0F;
    node->lighting.count = 0;
    node->lighting.lights = 0;
    node->lighting.unk_8 = 0;
    if (model_file_info(file)
            ->section_kinds[MODEL_SECTION_TEXTURE_ANIMATIONS]) {
        node->animations = texture_animations_make(file, node->mesh_index);
    } else {
        node->animations = 0;
    }
    node->vertex_copies = mesh_vertex_copies_make(file, node->mesh_index);
    node->morphs = morphs_make(file, node->mesh_index);
    if (model_file_info(file)->section_kinds[MODEL_SECTION_CLOTHS]) {
        node->cloths = node_cloths_new(file, node->mesh_index);
    } else {
        node->cloths = 0;
    }
    if (node_made_hook) {
        node->hook_result = node_made_hook(node, file);
    }
    node->alpha_fades = 0;
    node->fade_level = 1.0F;
}

// the node keeps its links, which its list's walk still follows
void node_free(ModelNode *node)
{
    node->lighting.count = 0;
    node->lighting.lights = 0;
    node->lighting.unk_8 = 0;
    TextureAnimationsOwner *animations = node->animations;
    if (animations) {
        if (animations->set) {
            texture_animation_sets_release(animations->set, 1);
        }
        texture_animations_owner_release(animations);
    }
    if (node->vertex_copies) {
        vertex_copies_release(node->vertex_copies, vertex_buffer_pool);
        node->vertex_copies = 0;
    }
    if (node->morphs) {
        morphs_clear(node->morphs);
        node->morphs = 0;
    }
    if (node->cloths) {
        node_cloths_free(node->cloths);
    }
    if (node_freed_hook) {
        node_freed_hook(node);
    }
    alpha_fades_release(&node->alpha_fades, &node->fade_level);
    node->used = 0;
    node->states = 0;
}

void nodes_free(ModelNode *first)
{
    for (ModelNode *mesh_first = first; mesh_first;
         mesh_first = mesh_first->first_of_next_mesh) {
        for (ModelNode *node = mesh_first; node; node = node->next_of_mesh) {
            node_free(node);
        }
    }
}

int node_list_make(ModelFile *file, ModelNodeList *list, int make)
{
    ModelNode **link = &list->first;
    if (make) {
        for (int i = 0; i < model_file_mesh_count(file); i++) {
            ModelNode *node = node_take(i);
            *link = node;
            if (!node) {
                return 0;
            }
            node_init(node, file, list);
            link = &node->first_of_next_mesh;
        }
    }
    list->made = 1;
    list->unk_4 = 0;
    return 1;
}

ModelNode *node_add(ModelFile *file, ModelNodeList *list,
                    unsigned int mesh_index)
{
    if (mesh_index >= model_file_mesh_count(file)) {
        return 0;
    }
    // @hack spelling: two gotos handle what one test after the loop can handle
    ModelNode **link = &list->first;
    // the new node's first_of_next_mesh. only the first node of a mesh has one
    ModelNode *next;
    ModelNode *at;
    for (at = *link; at; at = *link) {
        if (at->mesh_index >= mesh_index) {
            goto found;
        }
        link = &at->first_of_next_mesh;
    }
    next = 0;
    goto take;
found:
    // @hack redundant: at already holds *link
    at = *link;
    // @hack redundant: the loop jumps to found only for a non-null node
    if (!at) {
        next = 0;
    } else if (at->mesh_index == mesh_index) {
        next = 0;
        do {
            link = &(*link)->next_of_mesh;
        } while (*link);
    } else {
        next = at;
    }
take:
    ModelNode *node = node_take(mesh_index);
    if (!node) {
        return 0;
    }
    *link = node;
    node->next_of_mesh = 0;
    node->first_of_next_mesh = next;
    node_init(node, file, list);
    return node;
}

void node_remove(ModelNodeList *list, ModelNode *node)
{
    unsigned int mesh_index = node->mesh_index;
    ModelNode **link = &list->first;
    ModelNode *at = *link;
    while (at->mesh_index < mesh_index) {
        link = &at->first_of_next_mesh;
        at = *link;
    }
    if ((*link)->mesh_index != mesh_index) {
        return;
    }
    if (!(*link)->next_of_mesh) {
        if (*link == node) {
            node_free(*link);
            *link = (*link)->first_of_next_mesh;
        }
        return;
    }
    ModelNode **first_link = link;
    for (; *link; link = &(*link)->next_of_mesh) {
        if (*link == node) {
            break;
        }
    }
    if (*link) {
        node_free(*link);
        if (first_link != link) {
            *link = (*link)->next_of_mesh;
        } else {
            // the mesh's next node, now its first, takes first_of_next_mesh
            (*link)->next_of_mesh->first_of_next_mesh =
                (*link)->first_of_next_mesh;
            *link = (*link)->next_of_mesh;
        }
    }
}

ModelNode *node_find(ModelNodeList *list, unsigned int mesh_index)
{
    ModelNode *node = list->first;
    while (node && node->mesh_index < mesh_index) {
        node = node->first_of_next_mesh;
    }
    if (node && node->mesh_index == mesh_index) {
        return node;
    }
    return 0;
}

void node_lighting_apply(const NodeLighting *lighting)
{
    int i;
    for (i = 0; i < lighting->count; i++) {
        game_light_set(i, &lighting->lights[i]);
    }
    for (; i < GAME_LIGHTS; i++) {
        game_lights[i].on = 0;
    }
    game_lights_apply();
}

int node_queue_normalize_normals(ModelNode *node)
{
    PassStates *states =
        pass_states_find_or_add(&node->states, PASS_STATES_MESH);
    // @bug memory: a null states pointer strands both commands until the frame
    // ends
    StateCommand *command = state_commands_take(2);
    if (!states || !command) {
        return 0;
    }
    command->kind = STATE_RENDER_STATE;
    command->stage = STATE_STAGE_NONE;
    command->first = D3DRS_NORMALIZENORMALS;
    command->second = 1;
    command->next = states->before;
    states->before = command;
    command++;
    command->kind = STATE_RENDER_STATE;
    command->stage = STATE_STAGE_NONE;
    command->first = D3DRS_NORMALIZENORMALS;
    command->second = 0;
    command->next = states->after;
    states->after = command;
    return 1;
}
