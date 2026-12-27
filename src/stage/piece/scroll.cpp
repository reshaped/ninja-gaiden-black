// preserve texture scroll across piece changes

#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/node.h"
#include "render/texture_animation.h"
#include "stage/piece.h"
#include "stage/piece/scroll.h"
#include "stage/stage.h"
#include "stage/piece/scroll/values.inc"

// a scroll piece's data: the slots its start takes up
struct ScrollSources {
    int count;
    struct {
        unsigned short stage_id;
        unsigned short mesh;
    } slots[1];
};

unsigned char pyramid_move_not_6_8 = PYRAMID_MOVE_NOT_6_8_INITIAL;

ScrollSlot scroll_slots[SCROLL_SLOTS] = {0};

// return the index of a free slot, or -1 for none
int scroll_slot_find_free(void)
{
    int found = -1;
    for (unsigned int i = 0; i < SCROLL_SLOTS; i++) {
        if (!scroll_slots[i].used) {
            found = i;
            break;
        }
    }
    return found;
}

// scroll slot for the stage mesh, or -1 if absent
int scroll_slot_find(unsigned short stage_id, unsigned short mesh)
{
    int found = -1;
    for (unsigned int i = 0; i < SCROLL_SLOTS; i++) {
        if (scroll_slots[i].used && stage_id == scroll_slots[i].stage_id &&
            mesh == scroll_slots[i].mesh) {
            found = i;
            break;
        }
    }
    return found;
}

// scroll the node's animations on from the slot, if there is a node, and
// free the slot
//
// @hack link: __forceinline rather than inline
__forceinline void scroll_slot_take_up(ScrollSlot *slot, ModelNode *node)
{
    if (node) {
        TextureAnimationsOwner *owner = node->animations;
        unsigned int count = 0;
        if (owner) {
            TextureAnimationSet *set = owner->set;
            if (set) {
                TextureAnimation *animation = set->first;
                for (int i = 0; i < set->count; i++) {
                    for (int j = 0; j < TEXTURE_ANIMATION_STAGES; j++) {
                        // @bug memory: the end check guards each stage's u but
                        // not its v, so the v read may go past the end
                        if (count >= SCROLL_POSITIONS) {
                            break;
                        }
                        if (0.0F != animation->u_speed[j]) {
                            animation->u[j] = slot->positions[count++];
                        }
                        if (0.0F != animation->v_speed[j]) {
                            animation->v[j] = slot->positions[count++];
                        }
                    }
                    animation = animation->next;
                }
            }
        }
    }
    slot->used = 0;
}

// keep the positions that the node's animations will reach in one step
//
// @hack link: __forceinline rather than inline
__forceinline void scroll_slot_keep(ScrollSlot *slot, ModelNode *node)
{
    TextureAnimationsOwner *owner = node->animations;
    if (!owner) {
        return;
    }
    TextureAnimationSet *set = owner->set;
    if (!set) {
        return;
    }
    unsigned int count = 0;
    TextureAnimation *animation = set->first;
    for (int i = 0; i < set->count; i++) {
        for (int j = 0; j < TEXTURE_ANIMATION_STAGES; j++) {
            // @bug memory: the end is tested before a stage's u, but not before
            // its v. past the end is the next slot's head, or after the last,
            // player_outside_frame
            if (count >= SCROLL_POSITIONS) {
                break;
            }
            if (0.0F != animation->u_speed[j]) {
                slot->positions[count++] =
                    animation->u[j] + animation->u_speed[j];
            }
            if (0.0F != animation->v_speed[j]) {
                slot->positions[count++] =
                    animation->v[j] + animation->v_speed[j];
            }
        }
        animation = animation->next;
    }
}

void piece_scroll_start(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    ScrollSources *sources = piece->scroll_sources;
    if (!sources) {
        return;
    }
    for (int i = 0; sources->count > i; i++) {
        int found = scroll_slot_find(sources->slots[i].stage_id,
                                     sources->slots[i].mesh);
        if (found < 0) {
            continue;
        }
        ScrollSlot *slot = &scroll_slots[found];
        scroll_slot_take_up(slot, piece->node);
    }
    piece_scroll_step(stage, stage_index, index);
    piece->kind = PIECE_SCROLL;
}

void piece_scroll_step(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    matrix_push(0);
    matrix_load_at(&piece->matrix, &piece->position.x);
    matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
    matrix_pop(1);
    piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    if (!piece->data || !piece->node) {
        return;
    }
    int found = scroll_slot_find(stage->id, piece->mesh);
    if (found < 0) {
        found = scroll_slot_find_free();
        if (found < 0) {
            return;
        }
        ScrollSlot *taken = &scroll_slots[found];
        taken->used = 1;
        taken->stage_id = stage->id;
        taken->mesh = piece->mesh;
    }
    ScrollSlot *slot = &scroll_slots[found];
    // @hack redundant: this repeats the node test above
    if (!piece->node) {
        return;
    }
    scroll_slot_keep(slot, piece->node);
}

void piece_scroll_by_pyramid_start(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    ScrollSources *sources = piece->scroll_sources;
    if (!sources) {
        return;
    }
    for (int i = 0; sources->count > i; i++) {
        int found = scroll_slot_find(sources->slots[i].stage_id,
                                     sources->slots[i].mesh);
        if (found < 0) {
            continue;
        }
        ScrollSlot *slot = &scroll_slots[found];
        scroll_slot_take_up(slot, piece->node);
    }
    piece_scroll_by_pyramid_step(stage, stage_index, index);
    piece->kind = PIECE_SCROLL_BY_PYRAMID;
}

void piece_scroll_by_pyramid_step(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    ModelNode *node = piece->node;
    if (!node) {
        return;
    }
    if (node->shown) {
        if (!pyramid_move_not_6_8) {
            node->shown = 0;
            return;
        }
    } else {
        if (pyramid_move_not_6_8 == 1) {
            node->shown = 1;
        }
        return;
    }
    matrix_push(0);
    matrix_load_at(&piece->matrix, &piece->position.x);
    matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
    matrix_pop(1);
    piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    // @hack redundant: the test of node above already covers both piece->node
    // tests, here and below
    if (!piece->data || !piece->node) {
        return;
    }
    int found = scroll_slot_find(stage->id, piece->mesh);
    if (found < 0) {
        found = scroll_slot_find_free();
        if (found < 0) {
            return;
        }
        ScrollSlot *taken = &scroll_slots[found];
        taken->used = 1;
        taken->stage_id = stage->id;
        taken->mesh = piece->mesh;
    }
    ScrollSlot *slot = &scroll_slots[found];
    if (!piece->node) {
        return;
    }
    scroll_slot_keep(slot, piece->node);
}
