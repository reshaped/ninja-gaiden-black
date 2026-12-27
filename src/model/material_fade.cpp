#include <d3d8types.h>
#include <math.h>
#include <string.h>
#include "file/pack.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/material_fade.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "render/mesh_pass.h"
#include "render/pass_states.h"
#include "render/state_cache.h"

void material_fade_blend(MaterialFade *fade);
void material_fade_queue(MaterialFade *fade);
void material_colors_set_faded(D3DMATERIAL8 *material);

MaterialFade *material_fades = 0;

int material_fade_capacity = 0;

int material_fade_count = 0;

Pack *model_file_color_sets(ModelFile *file)
{
    Pack *extras = pack_child(&file->pack, MODEL_SECTION_EXTRAS);
    if (!extras) {
        return 0;
    }
    return pack_child(extras, MODEL_EXTRA_COLOR_SETS);
}

ColorSetUsers *color_set_users(Pack *sets, int set)
{
    ColorSetSize *sizes = color_set_sizes(sets);
    ColorSetUsers *users = (ColorSetUsers *)pack_child_at(sets, set);
    return &users[sizes[set].coloring_count];
}

void material_fades_step(void)
{
    int remaining = material_fade_count;
    for (int i = 0; remaining; i++) {
        MaterialFade *fade = &material_fades[i];
        if (fade->curve == MATERIAL_FADE_FREE) {
            continue;
        }
        remaining--;
        if (fade->flags & MATERIAL_FADE_WAITING) {
            continue;
        }
        if (fade->flags & MATERIAL_FADE_STARTING) {
            fade->flags &= ~(MATERIAL_FADE_WAITING | MATERIAL_FADE_STARTING);
            continue;
        }
        if (fade->left) {
            fade->left--;
        }
        material_fade_blend(fade);
        material_fade_queue(fade);
        // @hack redundant: a second test for MATERIAL_FADE_FREE
        if (fade->curve == MATERIAL_FADE_FREE || fade->left) {
            continue;
        }
        if (fade->flags & MATERIAL_FADE_CHAINED) {
            MaterialFade *next = &material_fades[fade->next];
            // a fade later in the pool is still to come in this walk.
            // MATERIAL_FADE_STARTING has the walk pass over it
            if (next > fade) {
                next->flags = (next->flags & ~MATERIAL_FADE_WAITING) |
                              MATERIAL_FADE_STARTING;
            } else {
                next->flags &=
                    ~(MATERIAL_FADE_WAITING | MATERIAL_FADE_STARTING);
            }
            next->from = fade->colors;
            fade->curve = MATERIAL_FADE_FREE;
            material_fade_count--;
        } else if (fade->curve > 0) {
            if (fade->coloring == 0) {
                fade->flags = 0;
                fade->curve = MATERIAL_FADE_FREE;
                material_fade_count--;
            } else {
                fade->curve = MATERIAL_FADE_HELD;
            }
        }
    }
}

short material_fade_start(Model *model, unsigned short set,
                          unsigned short coloring, unsigned short curve,
                          unsigned short frames)
{
    MaterialFade *running = 0;
    int remaining = material_fade_count;
    MaterialFade *fades = material_fades;
    MaterialFade *fade = fades;
    int after = curve & MATERIAL_FADE_AFTER;
    if (material_fade_count) {
        do {
            if (fade->curve != MATERIAL_FADE_FREE) {
                if (fade->model == model && fade->set == set &&
                    !(fade->flags & MATERIAL_FADE_WAITING)) {
                    running = fade;
                    break;
                }
                remaining--;
            }
            fade++;
        } while (remaining);
    }
    // @hack redundant: the same test is made three times, not saved in one flag
    if (!running || after) {
        if (material_fade_count == material_fade_capacity) {
            return -1;
        }
        fade = fades;
        while (fade->curve != MATERIAL_FADE_FREE) {
            fade++;
        }
    }
    ModelFile *file = model->file;
    Pack *sets = model_file_color_sets_inline(file);
    MeshLighting *from = 0;
    if (!running) {
        MeshPartRef *user = color_set_users(sets, set)->parts;
        Mesh *mesh = model_file_mesh(file, user->mesh_index);
        from = material_lighting(mesh->parts[user->part].material);
    } else if (!after) {
        from = &fade->colors;
    }
    fade->curve = curve;
    if (!running || after) {
        fade->flags = 0;
        fade->next = 0;
    }
    fade->set = set;
    fade->model = model;
    fade->coloring = coloring;
    fade->left = frames;
    fade->total = frames;
    // @bug uninitialized: an unlit first part leaves the slot's starting
    // colours as they were: the previous fade's, or in an unused slot whatever
    // the memory held, which is zeros on arm64
    if (from) {
        fade->from = *from;
    }
    if (running) {
        if (after) {
            fade->flags = MATERIAL_FADE_WAITING;
            while (running->flags & MATERIAL_FADE_CHAINED) {
                running = &fades[running->next];
            }
            running->flags |= MATERIAL_FADE_CHAINED;
            running->next = fade - fades;
        } else if (running->flags & MATERIAL_FADE_CHAINED) {
            MaterialFade *next = &fades[running->next];
            while (next) {
                MaterialFade *chained = next;
                if (chained->flags & MATERIAL_FADE_CHAINED) {
                    next = &fades[chained->next];
                } else {
                    next = 0;
                }
                chained->curve = MATERIAL_FADE_FREE;
                chained->flags = 0;
                material_fade_count--;
            }
            running->flags = 0;
        }
    }
    if (!fade->total) {
        struct Lookup {
            Pack *sets;
            MaterialFade *fade;
        };
        Lookup lookup = {model_file_color_sets_inline(fade->model->file), fade};
        Lookup copy = lookup;
        fade = copy.fade;
        from = (MeshLighting *)pack_child_at(copy.sets, fade->set) +
               fade->coloring;
        memcpy(&fade->colors, from, sizeof(MeshLighting));
        fade->curve = MATERIAL_FADE_HELD;
        material_fade_queue(fade);
    }
    if (!running || after) {
        material_fade_count++;
    }
    return fade - material_fades;
}

short material_fades_start(Model *model, unsigned short coloring,
                           unsigned short curve, unsigned short frames)
{
    Pack *sets = model_file_color_sets(model->file);
    unsigned int count = sets->count;
    ColorSetSize *sizes = color_set_sizes(sets);
    short started = 0;
    for (unsigned int i = 0; i < count; i++, sizes++) {
        if (coloring < sizes->coloring_count &&
            material_fade_start(model, i, coloring, curve, frames) >= 0) {
            started++;
        }
    }
    return started;
}

void material_fades_end(Model *model)
{
    int remaining = material_fade_count;
    MaterialFade *fade = material_fades;
    // @hack redundant: the loop already tests the count
    if (!material_fade_count) {
        return;
    }
    while (remaining) {
        if (fade->curve != MATERIAL_FADE_FREE) {
            remaining--;
            if (fade->model == model) {
                fade->curve = MATERIAL_FADE_FREE;
                material_fade_count--;
            }
        }
        fade++;
    }
}

unsigned short material_fade_frames_left(Model *model)
{
    int remaining = material_fade_count;
    MaterialFade *fade = material_fades;
    if (material_fade_count) {
        do {
            if (fade->curve != MATERIAL_FADE_FREE) {
                remaining--;
                if (fade->model == model) {
                    return fade->left;
                }
            }
            fade++;
        } while (remaining);
    }
    return 0;
}

void material_fade_blend(MaterialFade *fade)
{
    Pack *sets = model_file_color_sets_inline(fade->model->file);
    D3DMATERIAL8 *to = &fade->colors.material;
    if (fade->curve == MATERIAL_FADE_HELD) {
        return;
    }
    D3DMATERIAL8 *from = &fade->from.material;
    D3DMATERIAL8 *target =
        &((MeshLighting *)pack_child_at(sets, fade->set))[fade->coloring]
             .material;
    float t = 0.0F; // the share of the starting colors
    switch (fade->curve) {
    case MATERIAL_FADE_LINEAR:
        t = (float)fade->left / (float)fade->total;
        break;
    case MATERIAL_FADE_SQRT:
        t = sqrtf((float)fade->left) / sqrtf((float)fade->total);
        break;
    case MATERIAL_FADE_SQUARE: {
        float total = fade->total;
        float left = fade->left;
        t = left * left / (total * total);
        break;
    }
    }
    // vector_blend makes each alpha 0, and only the diffuse's is needed
    vector_blend((Vector *)to->colors[0], (Vector *)from->colors[0],
                 (Vector *)target->colors[0], t);
    to->colors[0][3] =
        target->colors[0][3] * (1.0F - t) + from->colors[0][3] * t;
    vector_blend((Vector *)to->colors[1], (Vector *)from->colors[1],
                 (Vector *)target->colors[1], t);
    vector_blend((Vector *)to->colors[2], (Vector *)from->colors[2],
                 (Vector *)target->colors[2], t);
    vector_blend((Vector *)to->colors[3], (Vector *)from->colors[3],
                 (Vector *)target->colors[3], t);
    to->Power = target->Power * (1.0F - t) + from->Power * t;
}

// queue the fade colours for each part until the state or command pool fills
void material_fade_queue(MaterialFade *fade)
{
    Pack *sets = model_file_color_sets_inline(fade->model->file);
    struct View {
        Pack *sets;
        int second_table;
        int offsets;
    };
    View view = {sets, sets->second_table, sets->offsets};
    ColorSetSize *sizes =
        view.offsets == view.second_table
            ? 0
            : (ColorSetSize *)((char *)view.sets + view.second_table);
    View copy = view;
    int set = fade->set;
    unsigned short count = sizes[set].user_count;
    ColorSetSize *copy_sizes =
        copy.offsets == copy.second_table
            ? 0
            : (ColorSetSize *)((char *)copy.sets + copy.second_table);
    int coloring_count = copy_sizes[set].coloring_count;
    MeshPartRef *user =
        ((ColorSetUsers *)pack_child_at(sets, set))[coloring_count].parts;
    for (; count; count--, user++) {
        ModelNode *node = model_node_first(fade->model, user->mesh_index);
        PassStates *states = pass_states_find_or_add(&node->states, user->part);
        if (!states) {
            return;
        }
        // @bug memory: the second command is never used, and stays taken for
        // the rest of the frame
        StateCommand *command = state_commands_take(2);
        if (!command) {
            return;
        }
        command->kind = STATE_CALL_WITH_MATERIAL;
        command->stage = STATE_STAGE_MATERIAL;
        command->first =
            (StateWord)STATE_MATERIAL_CALLBACK(material_colors_set_faded);
        command->second = (StateWord)&fade->colors.material;
        command->next = states->draw;
        states->draw = command;
    }
}

// a StateCommandMaterialCall: set the material, faded by material_alpha
void material_colors_set_faded(D3DMATERIAL8 *material)
{
    if (material_alpha < 1.0F) {
        float alpha = material->colors[0][3];
        material->colors[0][3] = material_alpha * alpha;
        material_set_cached(material);
        material->colors[0][3] = alpha;
    } else {
        material_set_cached(material);
    }
}
