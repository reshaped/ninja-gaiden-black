// item data occupies a section of ModelFile. attachment, aim, damage and script
// offsets are relative to the section start. zero means absent
#ifndef ITEM_FILE_H
#define ITEM_FILE_H
#include "file/block.h"
#include "file/rows.h"
#include "item/table.h"
#include "model/file.h"
#include "unit/unit.h"

#define ITEM_FILE_MODEL_SECTION 1 // section index in ModelFile

enum ItemFileTable {
    ITEM_FILE_ATTACHMENTS, // move 0 ends the attachment list
    ITEM_FILE_AIM, // target offset followed by aim limits
    ITEM_FILE_PARAMETERS, // ItemParameters
    ITEM_FILE_KIND_WORDS, // indexed by unit kind
    // one byte per move. a set byte lets the item outlive its carrier
    ITEM_FILE_CARRIERLESS,
    ITEM_FILE_SCRIPTS, // script offset per move
    // the owner can reclaim a released item in these moves when its next
    // motion starts. move 0 ends the list
    ITEM_FILE_OWNER_MOVES,
    ITEM_FILE_CHOICES, // motion and key at move - ITEM_MOVE_CHOICE
    // one byte per move. item_units_finish_all spares marked moves
    ITEM_FILE_KEEPS
};
#define ITEM_FILE_TABLES 9

typedef struct ItemFile {
    int offsets[ITEM_FILE_TABLES]; // by ItemFileTable
} ItemFile;

typedef struct ItemParameters {
    union {
        // ITEM_DAMAGE_BY_MOVE uses one ItemWordPair per move. the first word
        // gives damage and the second selects the strike
        int move_words_offset;
        unsigned short damage; // base damage for other items
    };
    // one ItemWordPair per hit count. LIST_HITS reads the first word as
    // damage, SET_DAMAGE as a percentage
    int count_words_offset;
    int falloffs_offset; // ItemDamageFalloffs, nearest first
    int level_scales_offset; // an ItemLevelScale for each level
    int list_scales_offset; // one float per related item
    int unk_14;
    int share_scales_offset; // ItemShareScales, highest share first
    int unk_1c;
    char unk_20;
    unsigned char surface_rule; // an ItemSurfaceRule
    unsigned char owner_limit; // active with ITEM_OWNER_LIMITED
    char pad_23;
    unsigned short level_word; // item_level_word scales it by level
    char pad_26[2];
} ItemParameters;

typedef struct ItemWordPair {
    unsigned short first;
    unsigned short second;
} ItemWordPair;

// both words must equal this to end a hit count or falloff table
#define ITEM_END_WORD 0xffff

// use the first entry whose distance exceeds the distance from origin. the end
// marker occupies percent and unk_2
typedef struct ItemDamageFalloff {
    unsigned short percent;
    unsigned short unk_2; // second half of the end marker
    float distance;
} ItemDamageFalloff;

typedef struct ItemLevelScale {
    float damage;
    float level_word; // multiplier for ItemParameters.level_word
} ItemLevelScale;

// first health threshold at or below the remaining fraction wins. the last
// threshold must be zero because there is no end marker
typedef struct ItemShareScale {
    float share;
    float scale;
} ItemShareScale;

#define ITEM_CARRIER_ANY 0xfe // any carrier family and kind

// attach to the whole carrier
#define ITEM_CARRIER_PART_NONE 0xff

// match the move and carrier, then position and rotate the item in the local
// space of the carrier part
typedef struct ItemAttachment {
    unsigned char move;
    unsigned char carrier_family; // a UnitFamily, or ITEM_CARRIER_ANY
    unsigned short carrier_kind;
    unsigned char part; // or ITEM_CARRIER_PART_NONE
    char pad_5[3];
    float position[3];
    float degrees[3]; // about x, y and z
} ItemAttachment;

// last item file lookup, never read
extern ItemFile *item_file_last;

// return null if the model or item section is missing
inline int *item_file_offsets(int id)
{
    int *section = 0;
    if (item_count > id) {
        ModelFile *head = (ModelFile *)kind_file_address(
            FILE_KEY_NONE, UNIT_ITEM, id, 0, UNIT_ROW_FILE);
        if (head) {
            section = (int *)pack_entry(&head->pack, ITEM_FILE_MODEL_SECTION);
        }
    }
    return section;
}

// also save the result in item_file_last
inline ItemFile *item_file(int id)
{
    ItemFile *file = (ItemFile *)item_file_offsets(id);
    item_file_last = file;
    return file;
}

// return null if the file or parameters are missing
inline ItemParameters *item_file_parameters(ItemFile *file)
{
    ItemParameters *parameters = 0;
    if (file && file->offsets[ITEM_FILE_PARAMETERS]) {
        parameters = (ItemParameters *)((char *)file +
                                        file->offsets[ITEM_FILE_PARAMETERS]);
    }
    return parameters;
}

// select an ItemFileTable or return null if missing
inline void *item_file_table(int id, int table)
{
    int *section = item_file_offsets(id);
    void *result = 0;
    if (!section) {
        return result;
    }
    if (section[table]) {
        result = (char *)section + section[table];
    }
    return result;
}

// return null for a missing file, script table or script
inline unsigned short *item_file_script(ModelFile *file, unsigned short move)
{
    unsigned short *script = 0;
    if (file) {
        int *section = (int *)pack_entry(&file->pack, ITEM_FILE_MODEL_SECTION);
        if (section && section[ITEM_FILE_SCRIPTS]) {
            int *scripts =
                (int *)((char *)section + section[ITEM_FILE_SCRIPTS]);
            // @hack redundant: scripts has a nonzero offset
            if (scripts && scripts[move]) {
                script = (unsigned short *)((char *)section + scripts[move]);
            }
        }
    }
    return script;
}

// missing tables normally return null. use item_move_words only with
// ITEM_DAMAGE_BY_MOVE. it treats damage as an offset even when zero
ItemAttachment *item_attachments(int id);
void *item_aim_table(int id);
unsigned char *item_carrierless_moves(int id);
unsigned short *item_owner_moves(int id);
ItemParameters *item_parameters(int id);
ItemWordPair *item_move_words(int id);
ItemWordPair *item_count_words(int id);
ItemDamageFalloff *item_falloffs(int id);
ItemLevelScale *item_level_scales(int id);
ItemShareScale *item_share_scales(int id);

// search from *cursor for the low byte of move and a matching carrier. return
// 1 at a match or 0 at the terminator. a null *cursor returns 0
int item_attachment_find(ItemAttachment **cursor, unsigned short move,
                         unsigned short carrier);
// look up the unit's kind in the item's table, or return ITEM_WORD_NONE
unsigned short item_word_for_unit(unsigned char unit, unsigned short id);
// duration of the smoke bomb's struck_ahead state in steps
unsigned short smoke_bomb_steps(unsigned char difficulty);

#endif
