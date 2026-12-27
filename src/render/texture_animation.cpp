// texture animation pools, playback and drawing

#include <d3d8types.h>
#include <stdlib.h>
#include <winbase.h>
#include "file/pack.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "render/draw_queue.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "render/texture_animation.h"
#include "system/main.h"

// scrolling stages store two speeds after the texture list
struct TextureAnimationList {
    unsigned char count; // textures in the list
    unsigned char flags;
    unsigned char period;
    unsigned char pad_3;
    unsigned short textures[1]; // indices into the model file's textures
};

struct TextureAnimationRecord {
    unsigned char part; // the part's index in its mesh
    unsigned char unk_1;
    unsigned char list_mask;
    unsigned char scroll_mask;
    // offsets to each stage's TextureAnimationList or directly to its speeds if
    // no list exists
    struct {
        unsigned char offset;
        unsigned char unk_1;
    } stages[TEXTURE_ANIMATION_STAGES];
};

// per-mesh entry in MODEL_SECTION_TEXTURE_ANIMATIONS
struct TextureAnimationData {
    unsigned char count;
    unsigned char unk_1;
    unsigned short relocated; // 1 once records are pointers
#ifdef NGB_ARM64
    unsigned int offsets[1];
#else
    TextureAnimationRecord *records[1]; // offsets from the entry in the file
#endif
};

#ifdef NGB_ARM64
static inline TextureAnimationRecord *
animation_record(TextureAnimationData *data, unsigned int index)
{
    return (TextureAnimationRecord *)((char *)data + data->offsets[index]);
}
#else
#define animation_record(data, index) ((data)->records[index])
#endif

TextureAnimation texture_animation_pool[TEXTURE_ANIMATIONS];

TextureAnimationSet texture_animation_set_pool[TEXTURE_ANIMATION_SETS];

// texture transform restored after drawing a scrolling part
Matrix texture_animation_unscrolled;

TextureAnimationsOwner texture_animation_owner_pool[TEXTURE_ANIMATION_OWNERS];

void texture_animation_states_set(TextureAnimation *animation);
void texture_animation_states_end(TextureAnimation *animation);
TextureAnimationSet *texture_animation_sets_take(unsigned int count);
TextureAnimation *texture_animation_slots_take(unsigned int count);
void texture_animation_slots_release(TextureAnimation *animation,
                                     unsigned int count);

void texture_animations_reset(void)
{
    int i;
    TextureAnimationsOwner *owner = texture_animation_owner_pool;
    for (i = 0; i < TEXTURE_ANIMATION_OWNERS; i++, owner++) {
        owner->free = 1;
    }
    TextureAnimationSet *set = texture_animation_set_pool;
    for (i = 0; i < TEXTURE_ANIMATION_SETS; i++, set++) {
        set->free = 1;
    }
    TextureAnimation *animation = texture_animation_pool;
    for (i = 0; i < TEXTURE_ANIMATIONS; i++, animation++) {
        animation->free = 1;
    }
    matrix_copy_inline(&texture_animation_unscrolled, &matrix_base);
    texture_animation_unscrolled._31 = 0.0F;
    texture_animation_unscrolled._32 = 0.0F;
}

TextureAnimationsOwner *texture_animations_make(ModelFile *file, int mesh)
{
    ModelXpr *xpr = (ModelXpr *)pack_entry(&file->pack, MODEL_SECTION_XPR);
    Pack *section =
        pack_child_at(&file->pack, MODEL_SECTION_TEXTURE_ANIMATIONS);
    TextureAnimationData *data =
        (TextureAnimationData *)pack_entry(section, mesh);
    if (!data) {
        return 0;
    }
    TextureAnimationsOwner *owner;
    int i;
    for (i = 0, owner = texture_animation_owner_pool;
         i < TEXTURE_ANIMATION_OWNERS; i++, owner++) {
        if (owner->free) {
            goto found;
        }
    }
    DebugBreak();
    return 0;
found:
    int &free_flag = owner->free;
    free_flag = 0;
    owner->set_count = 1;
    TextureAnimationSet *set = texture_animation_sets_take(owner->set_count);
    owner->set = set;
    if (!set) {
        texture_animations_owner_release(owner);
        DebugBreak();
        return 0;
    }
    data = (TextureAnimationData *)pack_entry(section, mesh);
    set->textures = MODEL_XPR_TEXTURES(xpr);
    set->file = file;
    set->data = data;
    set->count = data->count;
    // @hack type: test only the low byte of relocated
    unsigned char relocated = data->relocated;
    if (relocated) {
        set->relocated = 1;
    } else {
        set->relocated = 0;
    }
    set->mesh = mesh;
    TextureAnimation *animation = texture_animation_slots_take(set->count);
    set->first = animation;
    if (!animation) {
        // @bug memory: this leaks an owner slot until texture_animations_reset
        texture_animation_sets_release(set, owner->set_count);
        DebugBreak();
        return 0;
    }
    for (unsigned int n = 0; n < set->count; n++) {
#ifdef NGB_ARM64
        TextureAnimationRecord *record = animation_record(data, n);
        data->relocated = 1;
#else
        TextureAnimationRecord *stored = data->records[n];
        TextureAnimationRecord *record;
        if (set->relocated != 1) {
            record =
                (TextureAnimationRecord *)((unsigned char *)data + (int)stored);
            data->records[n] = record;
            data->relocated = 1;
        } else {
            record = stored;
        }
#endif
        animation->ticks = 0;
        animation->part = record->part;
        animation->list_mask = record->list_mask;
        animation->scroll_mask = record->scroll_mask;
        for (int stage = 0; stage < TEXTURE_ANIMATION_STAGES; stage++) {
            animation->offsets[stage] = record->stages[stage].offset;
            animation->u[stage] = 0.0F;
            animation->v[stage] = 0.0F;
            unsigned char *stage_data =
                (unsigned char *)record + animation->offsets[stage];
            if (animation->list_mask & (1 << stage)) {
                TextureAnimationList *list = (TextureAnimationList *)stage_data;
                animation->pending[stage] = 1;
                animation->counts[stage] = list->count;
                animation->flags[stage] = list->flags;
                animation->periods[stage] = list->period;
                if (animation->flags[stage] & TEXTURE_ANIMATION_BACKWARD) {
                    // @bug memory: backward playback starts one entry past the
                    // list. the first texture index comes from the next two
                    // bytes in memory
                    animation->list_indices[stage] = animation->counts[stage];
                } else {
                    animation->list_indices[stage] = 0;
                }
                stage_data =
                    (unsigned char *)&list->textures[animation->counts[stage]];
                if (animation->periods[stage] <= 0) {
                    animation->flags[stage] &= ~TEXTURE_ANIMATION_RUNNING;
                    animation->periods[stage] = 1;
                }
            } else {
                animation->pending[stage] = 0;
                animation->counts[stage] = 0;
                animation->periods[stage] = 0;
                animation->list_indices[stage] = 0;
            }
            if (animation->scroll_mask & (1 << stage)) {
                animation->u_speed[stage] = ((float *)stage_data)[0];
                animation->v_speed[stage] = ((float *)stage_data)[1];
            } else {
                animation->u_speed[stage] = 0.0F;
                animation->v_speed[stage] = 0.0F;
            }
        }
        animation->ticked_frame = system_state.frame_count;
        animation->index = n;
        animation->set = set;
        animation = animation->next;
    }
    return owner;
}

void texture_animations_tick(TextureAnimationsOwner *owner)
{
    TextureAnimationSet *set = owner->set;
    if (!set) {
        return;
    }
    TextureAnimation *animation = set->first;
    for (unsigned int i = 0; i < set->count && animation; i++) {
        texture_animation_tick(animation, set, i);
        animation = animation->next;
    }
}

void texture_animation_tick(TextureAnimation *animation,
                            TextureAnimationSet *set, int index)
{
    Mesh *mesh = model_file_mesh(set->file, set->mesh);
    MeshPart *part = &mesh->parts[animation->part];
    TextureAnimationRecord *record = animation_record(set->data, index);
    for (int i = 0; i < TEXTURE_ANIMATION_STAGES; i++) {
        if (animation->list_mask & (1 << i)) {
            TextureAnimationList *list =
                (TextureAnimationList *)((unsigned char *)record +
                                         animation->offsets[i]);
            unsigned short *textures = list->textures;
            if ((animation->flags[i] & TEXTURE_ANIMATION_RUNNING) &&
                (animation->flags[i] & TEXTURE_ANIMATION_END) !=
                    TEXTURE_ANIMATION_END) {
                if (system_state.frame_count != animation->ticked_frame) {
                    animation->pending[i] = 1;
                }
                if (!animation->pending[i]) {
                    return;
                }
                animation->ticks++;
                animation->pending[i] = 0;
                // @bug logic: all stages share ticked_frame. after the first
                // tick the first running stage sets it before the others can
                // become due. later stages stop advancing and scrolling
                animation->ticked_frame = system_state.frame_count;
                if (animation->ticks % animation->periods[i] == 0) {
                    animation->ticks = 0;
                    if (animation->flags[i] & TEXTURE_ANIMATION_BACKWARD) {
                        animation->list_indices[i]--;
                        if (animation->list_indices[i] < 0) {
                            switch (animation->flags[i] &
                                    TEXTURE_ANIMATION_END) {
                            case TEXTURE_ANIMATION_END_STOP:
                                animation->flags[i] &=
                                    ~TEXTURE_ANIMATION_RUNNING;
                                break;
                            case TEXTURE_ANIMATION_END_LOOP:
                                animation->list_indices[i] =
                                    animation->counts[i] - 1;
                                break;
                            case TEXTURE_ANIMATION_END_BOUNCE:
                                animation->flags[i] &=
                                    ~TEXTURE_ANIMATION_BACKWARD;
                                animation->list_indices[i] = 1;
                                break;
                            }
                        }
                    } else {
                        animation->list_indices[i]++;
                        if (animation->list_indices[i] >=
                            animation->counts[i]) {
                            switch (animation->flags[i] &
                                    TEXTURE_ANIMATION_END) {
                            case TEXTURE_ANIMATION_END_STOP:
                                animation->flags[i] &=
                                    ~TEXTURE_ANIMATION_RUNNING;
                                break;
                            case TEXTURE_ANIMATION_END_LOOP:
                                animation->list_indices[i] = 0;
                                break;
                            case TEXTURE_ANIMATION_END_BOUNCE:
                                animation->flags[i] |=
                                    TEXTURE_ANIMATION_BACKWARD;
                                animation->list_indices[i] =
                                    animation->counts[i] - 1;
                                break;
                            }
                        }
                    }
                    // @bug memory: stopped playback leaves the index one entry
                    // outside the list. the mesh keeps using the two bytes
                    // there as a texture index
                    unsigned short texture_index =
                        textures[animation->list_indices[i]];
                    material_stage_inline(part->material, i)->texture =
                        &set->textures[texture_index];
                }
            }
        }
        if (animation->scroll_mask & (1 << i)) {
            animation->u[i] += animation->u_speed[i];
            animation->v[i] += animation->v_speed[i];
        }
    }
}

void texture_animations_scroll_reset(TextureAnimationsOwner *owner)
{
    TextureAnimationSet *set = owner->set;
    if (!set) {
        return;
    }
    TextureAnimation *animation = set->first;
    for (unsigned int i = 0; i < set->count; i++) {
        if (!animation) {
            break;
        }
        for (unsigned int stage = 0; stage < TEXTURE_ANIMATION_STAGES;
             stage++) {
            if (animation->scroll_mask & (1 << stage)) {
                animation->u[stage] = 0.0F;
                animation->v[stage] = 0.0F;
            }
        }
        animation = animation->next;
    }
}

void texture_animations_queue(PassStates **list, TextureAnimationsOwner *owner)
{
    if (!owner) {
        return;
    }
    TextureAnimationSet *set = owner->set;
    if (!set) {
        return;
    }
    TextureAnimation *animation = set->first;
    for (unsigned int i = 0; i < set->count; i++) {
        if (!animation) {
            return;
        }
        PassStates *states = pass_states_find_or_add(list, animation->part);
        if (!states) {
            return;
        }
        StateCommand *command = state_commands_take(2);
        if (!command) {
            return;
        }
        command->kind = STATE_CALL;
        command->stage = STATE_STAGE_NONE;
        command->first =
            (StateWord)STATE_CALLBACK(texture_animation_states_set);
        command->second = (StateWord)animation;
        command->next = states->draw;
        states->draw = command;
        command++;
        command->kind = STATE_CALL;
        command->stage = STATE_STAGE_NONE;
        command->first =
            (StateWord)STATE_CALLBACK(texture_animation_states_end);
        command->second = (StateWord)animation;
        command->next = states->after;
        states->after = command;
        animation = animation->next;
    }
}

// a StateCommandCall, as the part draws
void texture_animation_states_set(TextureAnimation *animation)
{
    TextureAnimationSet *set = animation->set;
    if (!set || animation->index >= set->count) {
        return;
    }
    TextureAnimationRecord *record =
        animation_record(set->data, animation->index);
    for (int i = 0; i < TEXTURE_ANIMATION_STAGES; i++) {
        if (animation->list_mask & (1 << i)) {
            TextureAnimationList *list =
                (TextureAnimationList *)((unsigned char *)record +
                                         animation->offsets[i]);
            texture_set_cached(
                i, &set->textures[list->textures[animation->list_indices[i]]]);
        }
        if (animation->scroll_mask & (1 << i)) {
            __declspec(align(16)) Matrix scroll;
            matrix_copy_inline(&scroll, &matrix_base);
            scroll._31 = animation->u[i];
            scroll._32 = animation->v[i];
            // @hack link: disable inlining around matrix_pool_add to preserve
            // the call
#pragma inline_depth(0)
            Matrix *matrix = matrix_pool_add(&scroll);
#pragma inline_depth()
            animation->scrolls[i] = matrix;
            if (!matrix) {
                return;
            }
            texture_stage_state_set_cached_inline(
                i, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
            transform_set_cached(D3DTS_TEXTURE0 + i, animation->scrolls[i]);
        }
    }
}

// a StateCommandCall, once the part has drawn
void texture_animation_states_end(TextureAnimation *animation)
{
    for (int stage = 0; stage < TEXTURE_ANIMATION_STAGES; stage++) {
        if (animation->scroll_mask & (1 << stage)) {
            texture_stage_state_set_cached_inline(
                stage, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
            transform_set_cached(D3DTS_TEXTURE0 + stage,
                                 &texture_animation_unscrolled);
        }
    }
}

void texture_animations_owner_release(TextureAnimationsOwner *owner)
{
    TextureAnimationsOwner *slot = texture_animation_owner_pool;
    for (int i = 0; i < TEXTURE_ANIMATION_OWNERS; i++, slot++) {
        if (slot == owner) {
            slot->free = 1;
            slot->set_count = 0;
            slot->set = 0;
        }
    }
}

// return null unless count sets are free. a single set keeps its old next
// pointer
TextureAnimationSet *texture_animation_sets_take(unsigned int count)
{
    unsigned int taken = 0;
    TextureAnimationSet *first;
    int i;
    for (i = 0, first = texture_animation_set_pool; i < TEXTURE_ANIMATION_SETS;
         i++, first++) {
        if (first->free) {
            taken++;
            first->free = 0;
            first->pool_index = i;
            if (count <= taken) {
                return first;
            }
            break;
        }
    }
    TextureAnimationSet *last = first;
    TextureAnimationSet *set;
    for (i = 0, set = texture_animation_set_pool; i < TEXTURE_ANIMATION_SETS;
         i++, set++) {
        if (set->free) {
            taken++;
            set->free = 0;
            set->pool_index = i;
            set->next = 0;
            last->next = set;
            last = set;
            if (taken >= count) {
                return first;
            }
        }
    }
    texture_animation_sets_release(first, taken);
    return 0;
}

void texture_animation_sets_release(TextureAnimationSet *set,
                                    unsigned int count)
{
    for (unsigned int i = 0; i < count; i++) {
        if (!set) {
            return;
        }
        if (set->first) {
            texture_animation_slots_release(set->first, set->count);
        }
        // @hack redundant: look up set again by pool index and retest it for
        // null
        TextureAnimationSet *slot =
            &texture_animation_set_pool[set->pool_index];
        if (slot) {
            slot->free = 1;
            slot->pool_index = 0;
        }
        set = slot->next;
    }
}

// return null unless count slots are free. a single slot keeps its old next
// pointer
TextureAnimation *texture_animation_slots_take(unsigned int count)
{
    unsigned int taken = 0;
    TextureAnimation *first;
    int i;
    for (i = 0, first = texture_animation_pool; i < TEXTURE_ANIMATIONS;
         i++, first++) {
        if (first->free) {
            taken++;
            first->free = 0;
            first->pool_index = i;
            if (count <= taken) {
                return first;
            }
            break;
        }
    }
    TextureAnimation *last = first;
    TextureAnimation *animation;
    for (i = 0, animation = texture_animation_pool; i < TEXTURE_ANIMATIONS;
         i++, animation++) {
        if (animation->free) {
            taken++;
            animation->free = 0;
            animation->pool_index = i;
            animation->next = 0;
            last->next = animation;
            last = animation;
            if (taken >= count) {
                return first;
            }
        }
    }
    texture_animation_slots_release(first, taken);
    return 0;
}

// free the first count animations of a chain, which must hold as many
void texture_animation_slots_release(TextureAnimation *animation,
                                     unsigned int count)
{
    for (unsigned int i = 0; i < count; i++) {
        // @hack redundant: repeat the pool lookup and null check for animation
        TextureAnimation *slot = &texture_animation_pool[animation->pool_index];
        if (slot) {
            slot->free = 1;
            slot->pool_index = 0;
        }
        animation = slot->next;
    }
}

void texture_animations_randomize(TextureAnimationsOwner *owner)
{
    TextureAnimationSet *set = owner->set;
    if (!set) {
        return;
    }
    TextureAnimation *animation = set->first;
    for (unsigned int i = 0; i < set->count; i++) {
        if (!animation) {
            return;
        }
        for (unsigned int stage = 0; stage < TEXTURE_ANIMATION_STAGES;
             stage++) {
            if (animation->list_mask & (1 << stage)) {
                animation->list_indices[stage] =
                    rand() % animation->counts[stage];
            }
        }
        animation = animation->next;
    }
}

void texture_animations_scroll_speed_set(TextureAnimationsOwner *owner,
                                         float u_speed, float v_speed)
{
    TextureAnimationSet *set = owner->set;
    if (!set) {
        return;
    }
    TextureAnimation *animation = set->first;
    for (unsigned int i = 0; i < set->count; i++) {
        if (!animation) {
            return;
        }
        for (unsigned int stage = 0; stage < TEXTURE_ANIMATION_STAGES;
             stage++) {
            if (animation->scroll_mask & (1 << stage)) {
                animation->u_speed[stage] = u_speed;
                animation->v_speed[stage] = v_speed;
            }
        }
        animation = animation->next;
    }
}
