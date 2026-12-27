// LOADED_ITEM_CATEGORIES lists moves and effects per category, starting moves
// per carry key and starting items per character kind. offsets are relative to
// the file start. zero means absent
#ifndef ITEM_CATEGORY_H
#define ITEM_CATEGORY_H
#include "file/loaded.h"

typedef struct ItemCategoryFile {
    int categories_offset; // ItemCategory offsets by category
    // CharacterItems offsets by character kind
    int characters_offset;
} ItemCategoryFile;

#define ITEM_CATEGORY_FILE                                                     \
    ((ItemCategoryFile *)loaded_files[LOADED_ITEM_CATEGORIES].data)

typedef struct ItemCategory {
    int moves_offset; // an ItemMove for each move
    int keys_offset; // ItemKeyMoves, ended by ITEM_KEY_END
    int effects_offset; // a zero conditions_offset ends the list
} ItemCategory;

// use the owner as carrier if the item has none
#define ITEM_HANGS_TAKING_OWNER 2

// other modes aim from the item to the defender. if the defender carried it
// two steps ago, use the defender's smoothed travel instead
#define ITEM_BLOW_WAY_ALONG_VELOCITY 1 // along z when it barely moves
#define ITEM_BLOW_WAY_ALONG_Z 2 // the unit's own z

typedef struct ItemMove {
    unsigned char move_subclass; // ITEM_SUBCLASS_ in unit/unit.h
    // attach to the carrier. zero releases an owner-carried item on normal
    // move entry
    unsigned char hangs;
    unsigned char returns; // save this move as the return move
    unsigned char holding; // the owner holds this item
    unsigned char blow_way_mode;
    // switch moves without stopping the motion. skip reattachment and
    // release, and use only MESH_KIND_PLACED_PART meshes
    unsigned char in_place;
    // let the hand slot keep the item
    unsigned char hand_keeps;
    // item_unit_end_step checks stock or cost when the move changes
    unsigned char spends;
    // return move for character_hand_place. zero keeps the current one
    unsigned char hand_return_move;
    unsigned char look_target; // a character can look at this item
} ItemMove;

// an unknown condition makes the whole list fail
enum ItemConditionKind {
    ITEM_IF_END, // ends a list
    ITEM_IF_MOVE,
    ITEM_IF_MOVE_START, // the move, in its first step only
    ITEM_IF_OWNER_KIND,
    // match move_steps exactly. active motion counts twice per step
    ITEM_IF_MOVE_STEP,
    // accept multiples of value. a zero value accepts every step
    ITEM_IF_MOVE_PERIOD,
    ITEM_IF_KIND
};

typedef struct ItemCondition {
    int kind; // an ItemConditionKind
    unsigned int value;
} ItemCondition;

enum ItemEffectTarget {
    ITEM_EFFECT_ON_UNIT,
    ITEM_EFFECT_ON_CARRIER,
    ITEM_EFFECT_ON_OWNER
};

// request the effect whenever all conditions hold, even during removal
typedef struct ItemCategoryEffect {
    int conditions_offset; // ItemConditions, ended by ITEM_IF_END
    unsigned char request; // the id effect_request takes
    unsigned char target; // an ItemEffectTarget
    // 1 to start the effect and 0 to end it, for a request that does both
    unsigned char on;
    char pad_7;
} ItemCategoryEffect;

#define ITEM_KEY_AWAY 4 // select ITEM_MOVE_GONE without a key lookup
#define ITEM_KEY_END 0xff

// starting move for a carry key
typedef struct ItemKeyMove {
    unsigned char key;
    unsigned char move;
    char pad_2[2];
} ItemKeyMove;

// starting item and move for a character kind
typedef struct CharacterItem {
    unsigned char item;
    unsigned char move;
    char pad_2[2];
} CharacterItem;

// category's record, or null for none
inline ItemCategory *item_category_record(unsigned char category)
{
    ItemCategoryFile *file = ITEM_CATEGORY_FILE;
    int offset = ((int *)((char *)file + file->categories_offset))[category];
    if (!offset) {
        return 0;
    }
    return (ItemCategory *)((char *)file + offset);
}

// move table, or null if absent
inline ItemMove *item_category_moves_inline(unsigned char category)
{
    ItemMove *result;
    ItemCategory *record = item_category_record(category);
    if (!record) {
        result = 0;
    } else {
        int offset = record->moves_offset;
        result = 0;
        if (offset) {
            result = (ItemMove *)((char *)ITEM_CATEGORY_FILE + offset);
        }
    }
    return result;
}

// category's effects, or null for none
inline ItemCategoryEffect *item_category_effects(unsigned char category)
{
    ItemCategoryEffect *result;
    ItemCategory *record = item_category_record(category);
    if (!record) {
        result = 0;
    } else {
        int offset = record->effects_offset;
        result = 0;
        if (offset) {
            result =
                (ItemCategoryEffect *)((char *)ITEM_CATEGORY_FILE + offset);
        }
    }
    return result;
}

// starting items for this character kind, or null
inline CharacterItem *character_item_list(unsigned short kind)
{
    ItemCategoryFile *file = ITEM_CATEGORY_FILE;
    int offset = ((int *)((char *)file + file->characters_offset))[kind];
    if (!offset) {
        return 0;
    }
    return (CharacterItem *)((char *)file + offset);
}

ItemMove *item_category_moves(int category);
// copy the move to out and return 1. without a move table, return 0 and leave
// out untouched even for ITEM_MOVE_GONE, the only valid move in that case
int item_move_get(ItemMove *out, unsigned char category, unsigned short move);
// write the move for this carry key to out. a missing key or ITEM_NONE returns
// false and leaves out untouched
bool item_key_move(unsigned char *out, unsigned short item, unsigned char key);

#endif
