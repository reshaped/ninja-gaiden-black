#include "file/block.h"
#include "file/rows.h"
#include "game/data_file.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// contiguous rows for one stage or unit kind
struct RowTableEntry {
    int first_row; // its offset from the data file's start, or 0 for none
    unsigned char count;
    char pad_5[3];
};

// the row chosen for stage, or 0 for none
unsigned char stage_row_choice(unsigned short stage);

StageRowChoice stage_row_choices[ROW_CHOICES];

UnitRowChoice kind_row_choices_saved[ROW_CHOICES];

UnitRowChoice kind_row_choices[ROW_CHOICES];

StageRowChoice stage_row_choices_saved[ROW_CHOICES];

// FileRowTable index. per-family tables add the family id to their base index
static inline RowTableEntry *row_table(int table)
{
    return (RowTableEntry *)((char *)DATA_FILE + file_row_tables()[table]);
}

FileRow *kind_row(unsigned char row, unsigned char family, unsigned short kind)
{
    RowTableEntry *table;
    unsigned int count;
    switch (family) {
    case UNIT_CHARACTER:
        table = row_table(ROW_TABLE_FAMILIES + UNIT_CHARACTER);
        count = CHARACTER_KINDS;
        break;
    case UNIT_OBJECT:
        table = row_table(ROW_TABLE_FAMILIES + UNIT_OBJECT);
        count = OBJECT_KINDS;
        break;
    case UNIT_ITEM:
        table = row_table(ROW_TABLE_FAMILIES + UNIT_ITEM);
        count = ITEM_KINDS;
        break;
    default:
        return 0;
    }
    DataFile *data = DATA_FILE;
    // @hack redundant: the tests of table, here and after the second switch.
    // a table is the data file's address plus an offset, never null
    if (!table) {
        return 0;
    }
    if (kind < count) {
        RowTableEntry *entry = &table[kind];
        int first_row = entry->first_row;
        if (!first_row) {
            return 0;
        }
        if (row >= entry->count) {
            row = 0;
        }
        return (FileRow *)((char *)DATA_FILE + first_row) + row;
    }
    kind -= count;
    switch (family) {
    case UNIT_CHARACTER:
        table =
            (RowTableEntry *)((char *)data +
                              ((int *)((char *)data + data->row_tables))
                                  [ROW_TABLE_FAMILIES_ADDED + UNIT_CHARACTER]);
        data = DATA_FILE;
        count = 0;
        if (data && data->family_rows_added[ROWS_ADDED_CHARACTERS]) {
            count = *(int *)((char *)data +
                             data->family_rows_added[ROWS_ADDED_CHARACTERS]);
        }
        break;
    case UNIT_OBJECT:
        table = (RowTableEntry *)((char *)data +
                                  ((int *)((char *)data + data->row_tables))
                                      [ROW_TABLE_FAMILIES_ADDED + UNIT_OBJECT]);
        data = DATA_FILE;
        count = 0;
        if (data && data->family_rows_added[ROWS_ADDED_OBJECTS]) {
            count = *(int *)((char *)data +
                             data->family_rows_added[ROWS_ADDED_OBJECTS]);
        }
        break;
    case UNIT_ITEM:
        table = (RowTableEntry *)((char *)data +
                                  ((int *)((char *)data + data->row_tables))
                                      [ROW_TABLE_FAMILIES_ADDED + UNIT_ITEM]);
        data = DATA_FILE;
        count = 0;
        if (data && data->family_rows_added[ROWS_ADDED_ITEMS]) {
            count = *(int *)((char *)data +
                             data->family_rows_added[ROWS_ADDED_ITEMS]);
        }
        break;
    }
    if (table && kind < count) {
        RowTableEntry *entry = &table[kind];
        int first_row = entry->first_row;
        if (first_row) {
            if (row >= entry->count) {
                row = 0;
            }
            return (FileRow *)((char *)DATA_FILE + first_row) + row;
        }
    }
    return 0;
}

FileRow *stage_row(unsigned short stage)
{
    if (stage >= FILE_KEY_NONE) {
        return 0;
    }
    RowTableEntry *table = row_table(ROW_TABLE_STAGES);
    unsigned int count = STAGE_ROWS_FIXED;
    if (stage < count) {
        unsigned char row = stage_row_choice(stage);
        RowTableEntry *entry = &table[stage];
        int first_row = entry->first_row;
        if (first_row) {
            if (row >= entry->count) {
                row = 0;
            }
            return (FileRow *)((char *)DATA_FILE + first_row) + row;
        }
    } else {
        stage -= count;
        table = row_table(ROW_TABLE_STAGES_ADDED);
        count = stage_rows_added();
        if (stage < count) {
            // @bug logic: stage is now relative to the second table. this looks
            // up a stage STAGE_ROWS_FIXED places earlier
            unsigned char row = stage_row_choice(stage);
            RowTableEntry *entry = &table[stage];
            int first_row = entry->first_row;
            if (first_row) {
                if (row >= entry->count) {
                    row = 0;
                }
                return (FileRow *)((char *)DATA_FILE + first_row) + row;
            }
        }
    }
    return 0;
}

FileRow *stage_row_at(unsigned char row, unsigned short stage)
{
    RowTableEntry *table;
    int first_row;
    if (stage >= FILE_KEY_NONE) {
        return 0;
    }
    DataFile *data = DATA_FILE;
    unsigned int count = STAGE_ROWS_FIXED;
    if (stage < count) {
        table = (RowTableEntry *)((char *)data +
                                  file_row_tables()[ROW_TABLE_STAGES]);
        table += stage;
        first_row = table->first_row;
        if (!first_row) {
            return 0;
        }
        if (row >= table->count) {
            row = 0;
        }
        // @bug logic: here and below, rows advance by 8 bytes but a FileRow is
        // 10 bytes. every row except the first gives files that aren't its own
        return (FileRow *)((char *)DATA_FILE + first_row + row * 8);
    }
    stage -= count;
    table = (RowTableEntry *)((char *)data +
                              file_row_tables()[ROW_TABLE_STAGES_ADDED]);
    count = stage_rows_added();
    if (stage < count) {
        table += stage;
        first_row = table->first_row;
        if (!first_row) {
            return 0;
        }
        if (row >= table->count) {
            row = 0;
        }
        return (FileRow *)((char *)DATA_FILE + first_row + row * 8);
    }
    return 0;
}

void row_choices_reset(void)
{
    for (int i = 0; i < ROW_CHOICES; i++) {
        kind_row_choices[i].family = UNIT_NO_FAMILY;
        kind_row_choices_saved[i].family = UNIT_NO_FAMILY;
        stage_row_choices[i].stage = FILE_KEY_NONE;
        stage_row_choices_saved[i].stage = FILE_KEY_NONE;
    }
}

void row_choices_save(void)
{
    for (int i = 0; i < ROW_CHOICES; i++) {
        kind_row_choices_saved[i] = kind_row_choices[i];
        stage_row_choices_saved[i] = stage_row_choices[i];
        // @bug logic: each copy is marked free as it is made, so
        // row_choices_restore gives none of them back
        kind_row_choices_saved[i].family = UNIT_NO_FAMILY;
        stage_row_choices_saved[i].stage = FILE_KEY_NONE;
    }
}

void row_choices_restore(void)
{
    for (int i = 0; i < ROW_CHOICES; i++) {
        kind_row_choices[i] = kind_row_choices_saved[i];
        stage_row_choices[i] = stage_row_choices_saved[i];
    }
}

void kind_row_choice_set(unsigned char family, unsigned short kind,
                         unsigned char row, unsigned char pinned)
{
    int first_free = ROW_CHOICES;
    int i;
    for (i = 0; i < ROW_CHOICES; i++) {
        UnitRowChoice *choice = &kind_row_choices[i];
        if (choice->family == UNIT_NO_FAMILY && first_free == ROW_CHOICES) {
            first_free = i;
        }
        if (family == choice->family && kind == choice->kind) {
            if (pinned == 1 || !choice->pinned) {
                choice->row = row;
                if (row == 0) {
                    choice->family = UNIT_NO_FAMILY;
                }
            }
            break;
        }
    }
    if (i >= ROW_CHOICES && first_free < ROW_CHOICES) {
        UnitRowChoice *choice = &kind_row_choices[first_free];
        choice->pinned = pinned;
        choice->family = family;
        choice->kind = kind;
        choice->row = row;
    }
}

void stage_row_choice_set(unsigned short stage, unsigned char row,
                          unsigned char pinned)
{
    int first_free = ROW_CHOICES;
    int i;
    for (i = 0; i < ROW_CHOICES; i++) {
        StageRowChoice *choice = &stage_row_choices[i];
        if (choice->stage == FILE_KEY_NONE && first_free == ROW_CHOICES) {
            first_free = i;
        }
        if (stage == choice->stage) {
            if (pinned == 1 || !choice->pinned) {
                choice->row = row;
                if (row == 0) {
                    choice->stage = FILE_KEY_NONE;
                }
            }
            break;
        }
    }
    if (i >= ROW_CHOICES && first_free < ROW_CHOICES) {
        StageRowChoice *choice = &stage_row_choices[first_free];
        choice->pinned = pinned;
        choice->stage = stage;
        choice->row = row;
    }
}

unsigned char kind_row_choice(unsigned char family, unsigned short kind)
{
    unsigned char row = 0;
    for (int i = 0; i < ROW_CHOICES; i++) {
        if (family == kind_row_choices[i].family &&
            kind == kind_row_choices[i].kind) {
            row = kind_row_choices[i].row;
            break;
        }
    }
    return row;
}

unsigned char stage_row_choice(unsigned short stage)
{
    unsigned char row = 0;
    for (int i = 0; i < ROW_CHOICES; i++) {
        if (stage == stage_row_choices[i].stage) {
            row = stage_row_choices[i].row;
            break;
        }
    }
    return row;
}
