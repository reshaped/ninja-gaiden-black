#include "file/load.h"
#include "file/rows.h"
#include "game/data_file.h"
#include "save/system_save.h"
#include "unit/unit.h"

void load_records_dedupe(void);

static inline void load_record_free(LoadRecord *record)
{
    record->state = LOAD_RECORD_FREE;
    record->reserve_only = 0;
    record->map = MAP_NONE;
    record->bound_map = MAP_NONE;
    record->scene = FILE_KEY_NONE;
    record->owner = FILE_KEY_NONE;
}

void load_records_reset(void)
{
    for (int i = 0; i < LOAD_RECORDS; i++) {
        load_record_free(&load_records[i]);
    }
}

bool load_record_done_without_scene(unsigned short owner, char reserve_only,
                                    unsigned short map)
{
    bool found = false;
    if (owner == FILE_KEY_NONE) {
        return false;
    }
    for (int i = 0; i < LOAD_RECORDS; i++) {
        LoadRecord *record = &load_records[i];
        if (record->state == LOAD_RECORD_DONE &&
            reserve_only == record->reserve_only && map == record->map &&
            record->scene == FILE_KEY_NONE && owner == record->owner) {
            found = true;
            break;
        }
    }
    return found;
}

bool load_record_done(unsigned short owner, char reserve_only,
                      unsigned short map)
{
    bool found = false;
    if (owner == FILE_KEY_NONE) {
        return false;
    }
    for (int i = 0; i < LOAD_RECORDS; i++) {
        LoadRecord *record = &load_records[i];
        if (record->state == LOAD_RECORD_DONE &&
            reserve_only == record->reserve_only && map == record->map &&
            owner == record->owner) {
            found = true;
            break;
        }
    }
    return found;
}

void load_record_begin(unsigned short map, unsigned short bound_map,
                       unsigned short scene, unsigned short owner,
                       char reserve_only)
{
    if (owner == FILE_KEY_NONE) {
        return;
    }
    load_records_drop_begun();
    int i;
    for (i = 0; i < LOAD_RECORDS; i++) {
        LoadRecord *record = &load_records[i];
        if (record->state != LOAD_RECORD_FREE &&
            reserve_only == record->reserve_only && map == record->map &&
            bound_map == record->bound_map && scene == record->scene &&
            owner == record->owner) {
            break;
        }
    }
    if (i >= LOAD_RECORDS) {
        for (i = 0; i < LOAD_RECORDS; i++) {
            LoadRecord *record = &load_records[i];
            if (record->state == LOAD_RECORD_FREE) {
                record->state = LOAD_RECORD_BEGUN;
                record->reserve_only = reserve_only;
                record->map = map;
                record->bound_map = bound_map;
                record->scene = scene;
                record->owner = owner;
                break;
            }
        }
    }
    load_records_dedupe();
}

void load_record_finish(unsigned short map, unsigned short bound_map,
                        unsigned short scene, unsigned short owner,
                        char reserve_only)
{
    if (owner == FILE_KEY_NONE) {
        return;
    }
    int i;
    for (i = 0; i < LOAD_RECORDS; i++) {
        LoadRecord *record = &load_records[i];
        if (record->state != LOAD_RECORD_FREE &&
            reserve_only == record->reserve_only && map == record->map &&
            bound_map == record->bound_map && scene == record->scene &&
            owner == record->owner) {
            record->state = LOAD_RECORD_DONE;
            break;
        }
    }
    if (i >= LOAD_RECORDS) {
        for (i = 0; i < LOAD_RECORDS; i++) {
            LoadRecord *record = &load_records[i];
            if (record->state == LOAD_RECORD_FREE) {
                record->state = LOAD_RECORD_DONE;
                record->reserve_only = reserve_only;
                record->map = map;
                record->bound_map = bound_map;
                record->scene = scene;
                record->owner = owner;
                break;
            }
        }
    }
    load_records_dedupe();
}

void load_record_release(unsigned short bound_map, unsigned short scene,
                         unsigned short owner, char reserve_only)
{
    if (owner == FILE_KEY_NONE) {
        return;
    }
    for (int i = 0; i < LOAD_RECORDS; i++) {
        LoadRecord *record = &load_records[i];
        if (record->state != LOAD_RECORD_FREE &&
            reserve_only == record->reserve_only &&
            bound_map == record->bound_map && scene == record->scene &&
            owner == record->owner) {
            load_record_free(record);
        }
    }
    load_records_dedupe();
}

void load_records_dedupe(void)
{
    for (int i = 0; i < LOAD_RECORDS; i++) {
        LoadRecord *record = &load_records[i];
        if (record->state == LOAD_RECORD_FREE) {
            continue;
        }
        for (int j = i + 1; j < LOAD_RECORDS; j++) {
            LoadRecord *repeat = &load_records[j];
            if (repeat->state != LOAD_RECORD_FREE &&
                record->state == repeat->state &&
                record->reserve_only == repeat->reserve_only &&
                record->bound_map == repeat->bound_map &&
                record->scene == repeat->scene &&
                record->owner == repeat->owner) {
                // free records retain an unused map id
                repeat->state = LOAD_RECORD_FREE;
                repeat->reserve_only = 0;
                repeat->bound_map = MAP_NONE;
                repeat->scene = FILE_KEY_NONE;
                repeat->owner = FILE_KEY_NONE;
            }
        }
    }
}

void load_records_drop_begun(void)
{
    for (int i = 0; i < LOAD_RECORDS; i++) {
        LoadRecord *record = &load_records[i];
        if (record->state == LOAD_RECORD_BEGUN) {
            load_record_free(record);
        }
    }
    load_records_dedupe();
}

unsigned short load_record_map(unsigned short owner)
{
    unsigned short map = MAP_NONE;
    for (int i = 0; i < LOAD_RECORDS; i++) {
        LoadRecord *record = &load_records[i];
        if (record->state != LOAD_RECORD_FREE && record->reserve_only != 1 &&
            owner == record->owner) {
            map = record->map;
            break;
        }
    }
    return map;
}

unsigned short row_file_override(unsigned char family, unsigned short kind,
                                 unsigned char column)
{
    unsigned short file = FILE_KEY_NONE;
    // rows of five words, ended by a family of UNIT_NO_FAMILY
    int *row =
        (int *)((char *)DATA_FILE + file_row_tables()[ROW_TABLE_OVERRIDES]);
    while (*row != UNIT_NO_FAMILY) {
        unsigned char row_family = *row++;
        unsigned short row_kind = *row++;
        unsigned char row_column = *row++;
        unsigned char language = *row++;
        unsigned short row_file = *row++;
        if (row_family == family && row_kind == kind && row_column == column &&
            language == system_save.voice_language) {
            file = row_file;
            break;
        }
    }
    return file;
}
