#include "file/block.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/boot.h"
#include "item/level.h"
#include "item/table.h"
#include "menu/inventory_lists.h"
#include "menu/map_view.h"
#include "render/xpr.h"
#include "system/main.h"
#include "ui/bank_slots.h"
#include "ui/image_bank.h"
#include "ui/results.h"

// unused catalog kinds. map item images have a lookup table but no case
// in image_catalog_lookup to select a file and bank
#define CATALOG_NO_IMAGE 3
#define CATALOG_MAP_ITEM_IMAGE 0x108
#define CATALOG_109 0x109
#define CATALOG_10A 0x10a
#define CATALOG_10B 0x10b

// these kinds always use the same image regardless of ID
#define REVIVE_BANNER_FILE 0x794
#define REVIVE_BANNER_BANK 340
#define TITLE_LOGO_IMAGE 0x547
#define TITLE_LOGO_FILE 0x790
#define TITLE_LOGO_BANK 336
#define RANK_NAMES_IMAGE 0x548
#define CATALOG_10A_IMAGE 0x58a
#define CATALOG_10A_FILE 0x7b7
#define CATALOG_10A_BANK 372
#define CATALOG_10B_IMAGE 0x58c
#define CATALOG_10B_FILE 0x7b8
#define CATALOG_10B_BANK 373

// fallbacks for missing entries. saves use the last entry, chapters use
// chapter 0 and the viewer uses page 0's file and bank without an image
#define SAVE_UNLISTED_IMAGE 0x50f
#define SAVE_UNLISTED_FILE 0x75c
#define SAVE_UNLISTED_BANK 280
#define CHAPTER_UNLISTED_IMAGE 0x4ef
#define CHAPTER_UNLISTED_FILE 0x74c
#define CHAPTER_UNLISTED_BANK 264
#define VIEWER_PAGE_UNLISTED_FILE 0x792
#define VIEWER_PAGE_UNLISTED_BANK 338

// the final ID also serves as the upper bound for searches
#define SAVE_IMAGES_END 0xff
#define VIEWER_PAGES_END 2
#define CATALOG_109_END 0x10
// search limit for tables without a terminator
#define NO_END_ENTRY 0xffff

// only CHAPTER_SHOWN_MISSION has a picture between the two chapter ranges
#define CHAPTER_PICTURED_LOW_LAST 0x10
#define CHAPTER_PICTURED_HIGH 0x80

// no level read. item_level never returns this value
#define LEVEL_NONE 0xff

// whether a slot holds the file of id's picture. it marks that slot used now.
// a picture that the catalog lacks, or that takes no slot, counts as held
bool item_slot_touch(unsigned short id, unsigned short kind,
                     unsigned short variant);
// look up the image file and bank. an unlisted save, chapter or viewer page
// gets its kind's _UNLISTED_ pair. a chapter outside the pictured ranges, or
// any other absent image, gets FILE_KEY_NONE and BANK_SLOT_EMPTY. items with
// levels use the first entry's file and bank except in INVENTORY_LIST_SLOT_0
void image_catalog_lookup(unsigned short *file, unsigned short *bank,
                          unsigned short id, unsigned short kind,
                          unsigned short variant);

CatalogEntry viewer_page_catalog[VIEWER_PAGES_END + 1] = {
#include "ui/item_slots/viewer_page_catalog.inc"
};

CatalogEntry chapter_image_catalog[21] = {
#include "ui/item_slots/chapter_image_catalog.inc"
};

CatalogEntry catalog_109_table[1] = {
#include "ui/item_slots/catalog_109_table.inc"
};

CatalogEntry save_image_catalog[58] = {
#include "ui/item_slots/save_image_catalog.inc"
};

CatalogEntry map_item_image_catalog[17] = {
#include "ui/item_slots/map_item_image_catalog.inc"
};

CatalogEntry map_image_catalog[MAP_PICTURES + 1] = {
#include "ui/item_slots/map_image_catalog.inc"
};

CatalogEntry map_image_catalog_japanese[MAP_PICTURES + 1] = {
#include "ui/item_slots/map_image_catalog_japanese.inc"
};

CatalogEntry item_image_catalog[172] = {
#include "ui/item_slots/item_image_catalog.inc"
};

BankSlot item_slots[ITEM_SLOTS];

BankSlot large_item_slot;

// unloading a slot leaves its pending file request active
static inline void item_slot_unload(BankSlot *slot)
{
    if (slot->state != BANK_SLOT_FREE && image_bank(slot->bank)->loaded) {
        image_bank_release_index(slot->bank);
        load_queue_unload_file(slot->file);
    }
}

static inline void large_slot_unload(void)
{
    if (large_item_slot.state == BANK_SLOT_LOADED &&
        image_bank(large_item_slot.bank)->loaded) {
        image_bank_release_index(large_item_slot.bank);
        load_queue_unload_file(large_item_slot.file);
    }
}

#define LARGE_SLOT_BUFFER_SIZE 0x41000 // in bytes

void item_slots_init(void)
{
    FileAddress buffer =
        (FileAddress)loaded_files[LOADED_IMAGE_BANK_FILES].data +
        ITEM_SLOT_BUFFERS_OFFSET;
    large_slot_map_image = MAP_PICTURES;
    BankSlot *slot = item_slots;
    for (int i = 0; i < ITEM_SLOTS; i++, slot++) {
        item_slot_unload(slot);
        slot->state = BANK_SLOT_FREE;
        slot->index = i;
        slot->id = BANK_SLOT_EMPTY;
        slot->kind = BANK_SLOT_NO_KIND;
        slot->file = FILE_KEY_NONE;
        slot->bank = BANK_SLOT_EMPTY;
        slot->buffer = buffer;
        buffer += BANK_SLOT_BUFFER_SIZE;
        slot->buffer_end = buffer;
        slot->last_used = 0;
        slot->tries = 0;
    }
    buffer = (FileAddress)loaded_files[LOADED_IMAGE_BANK_FILES].data +
             ITEM_SLOT_BUFFERS_OFFSET;
    large_slot_unload();
    large_item_slot.state = BANK_SLOT_FREE;
    large_item_slot.index = 0;
    large_item_slot.id = BANK_SLOT_EMPTY;
    large_item_slot.kind = BANK_SLOT_NO_KIND;
    large_item_slot.file = FILE_KEY_NONE;
    large_item_slot.bank = BANK_SLOT_EMPTY;
    large_item_slot.buffer = buffer;
    buffer += LARGE_SLOT_BUFFER_SIZE;
    large_item_slot.buffer_end = buffer;
    large_item_slot.last_used = 0;
    large_item_slot.tries = 0;
    key_slot_release(2);
    key_slot_release(3);
}

void item_slots_release(void)
{
    for (unsigned int i = 0; i < ITEM_SLOTS; i++) {
        BankSlot *slot = &item_slots[i];
        item_slot_unload(slot);
        bank_slot_clear(slot);
    }
    large_slot_unload();
    bank_slot_clear(&large_item_slot);
    key_slot_release(2);
    key_slot_release(3);
}

void item_slot_release(unsigned char index)
{
    if (index >= ITEM_SLOTS) {
        return;
    }
    BankSlot *slot = &item_slots[index];
    if (slot->state != BANK_SLOT_FREE && image_bank(slot->bank)->loaded) {
        image_bank_release_index(slot->bank);
        load_queue_unload_file(slot->file);
    }
    bank_slot_clear(slot);
    if (large_item_slot.state == BANK_SLOT_LOADED &&
        image_bank(large_item_slot.bank)->loaded) {
        image_bank_release_index(large_item_slot.bank);
        load_queue_unload_file(large_item_slot.file);
    }
    bank_slot_clear(&large_item_slot);
}

bool item_slots_take(unsigned short *ids, unsigned short kind,
                     unsigned short variant, unsigned char count)
{
    bool taken = false;
    unsigned short file;
    unsigned short bank;
    // @hack spelling: the code compares the high byte of kind, here and in
    // item_slot_touch and item_slot_is_loaded. kind could compare directly with
    // CATALOG_LARGE and CATALOG_NO_SLOT
    unsigned short slot_class = kind >> 8;
    if (slot_class >= CATALOG_NO_SLOT >> 8) {
        return false;
    }
    if (slot_class == 0) {
        if (count > ITEM_SLOTS) {
            count = ITEM_SLOTS;
        }
        for (int i = 0; i < count; i++) {
            unsigned short id = ids[i];
            BankSlot *each = item_slots;
            BankSlot *slot = 0;
            image_catalog_lookup(&file, &bank, id, kind, variant);
            if (file == FILE_KEY_NONE || bank == BANK_SLOT_EMPTY) {
                continue;
            }
            if (item_slot_touch(id, kind, variant)) {
                continue;
            }
            for (int j = 0; j < ITEM_SLOTS; j++, each++) {
                if (each->state == BANK_SLOT_FREE) {
                    slot = each;
                    break;
                }
                if (!slot || each->last_used < slot->last_used) {
                    slot = each;
                }
            }
            // @hack redundant: a null test, as the walk always finds a slot
            if (!slot) {
                continue;
            }
            // the large slot buffer overlaps the buffer of every item slot
            //
            // @hack spelling: each arm calls the unload, here and in the
            // take for the large slot. a single call after the test could
            // cover both arms
            if (large_item_slot.state != BANK_SLOT_FREE) {
                if (image_bank(large_item_slot.bank)->loaded) {
                    image_bank_release_index(large_item_slot.bank);
                    load_queue_unload_file(large_item_slot.file);
                } else {
                    load_queue_unload_file(large_item_slot.file);
                }
            }
            bank_slot_clear(&large_item_slot);
            if (slot->state != BANK_SLOT_FREE) {
                image_bank_release_index(slot->bank);
                load_queue_unload_file(slot->file);
            }
            slot->id = ids[i];
            slot->kind = kind;
            slot->last_used = system_state.frame_count;
            slot->state = BANK_SLOT_WAITING;
            slot->file = file;
            slot->bank = bank;
            slot->tries = 0;
            // item slots 2 and 3 share their buffers with key slots 2 and 3
            if (slot - item_slots >= KEY_SLOTS_UNSHARED) {
                key_slot_release(slot - item_slots);
            }
            load_queue_file(slot->file, slot->buffer, slot->buffer_end);
            taken = true;
        }
    } else {
        unsigned short id;
        if (kind == CATALOG_MAP_IMAGE) {
            id = large_slot_map_image;
            if (large_slot_map_image >= MAP_PICTURES) {
                return false;
            }
        } else {
            id = ids[0];
        }
        image_catalog_lookup(&file, &bank, id, kind, 0);
        if (file == FILE_KEY_NONE || bank == BANK_SLOT_EMPTY) {
            return false;
        }
        if (large_item_slot.file == file &&
            large_item_slot.state != BANK_SLOT_FREE) {
            return false;
        }
        for (unsigned int i = 0; i < ITEM_SLOTS; i++) {
            BankSlot *slot = &item_slots[i];
            if (slot->state != BANK_SLOT_FREE) {
                if (image_bank(slot->bank)->loaded) {
                    image_bank_release_index(slot->bank);
                    load_queue_unload_file(slot->file);
                } else {
                    load_queue_unload_file(slot->file);
                }
            }
            bank_slot_clear(slot);
        }
        if (large_item_slot.state != BANK_SLOT_FREE) {
            image_bank_release_index(large_item_slot.bank);
            load_queue_unload_file(large_item_slot.file);
        }
        key_slot_release(2);
        key_slot_release(3);
        large_item_slot.id = id;
        large_item_slot.kind = kind;
        large_item_slot.state = BANK_SLOT_WAITING;
        large_item_slot.file = file;
        large_item_slot.bank = bank;
        large_item_slot.tries = 0;
        load_queue_file(file, large_item_slot.buffer,
                        large_item_slot.buffer_end);
        if (large_item_slot.kind == CATALOG_MAP_IMAGE) {
            map_view.marker_shown = 0;
        }
        taken = true;
    }
    return taken;
}

void item_slots_step(void)
{
    BankSlot *slot = item_slots;
    for (int i = 0; i < ITEM_SLOTS; i++, slot++) {
        if (slot->state == BANK_SLOT_WAITING && !load_queue_busy_inline()) {
            // @hack spelling: a missing file and a failed load each have a copy
            // of the retry, here and for the large slot. testing both cases
            // first would leave one copy
            unsigned short file = slot->file;
            if (!file_address(file, slot->buffer, slot->buffer_end)) {
                if (slot->tries < BANK_SLOT_TRIES) {
                    load_queue_unload_file(slot->file);
                    load_queue_file(slot->file, slot->buffer, slot->buffer_end);
                    slot->tries++;
                } else {
                    bank_slot_clear(slot);
                }
            } else if (image_bank_load_index(slot->bank,
                                             (XPR_HEADER *)slot->buffer)) {
                slot->state = BANK_SLOT_LOADED;
                ImageBank *bank = image_bank(slot->bank);
                if (bank) {
                    bank->in_use = 1;
                }
            } else if (slot->tries < BANK_SLOT_TRIES) {
                load_queue_unload_file(slot->file);
                load_queue_file(slot->file, slot->buffer, slot->buffer_end);
                slot->tries++;
            } else {
                bank_slot_clear(slot);
            }
        }
    }
    if (large_item_slot.state == BANK_SLOT_WAITING &&
        !load_queue_busy_inline()) {
        if (!file_address(large_item_slot.file, large_item_slot.buffer,
                          large_item_slot.buffer_end)) {
            if (large_item_slot.tries < BANK_SLOT_TRIES) {
                load_queue_file(large_item_slot.file, large_item_slot.buffer,
                                large_item_slot.buffer_end);
                large_item_slot.tries++;
            } else {
                bank_slot_clear(&large_item_slot);
            }
        } else if (image_bank_load_index(
                       large_item_slot.bank,
                       (XPR_HEADER *)large_item_slot.buffer)) {
            large_item_slot.state = BANK_SLOT_LOADED;
            ImageBank *bank = image_bank(large_item_slot.bank);
            if (bank) {
                bank->in_use = 1;
            }
            if (large_item_slot.kind == CATALOG_MAP_IMAGE) {
                map_view_set(large_item_slot.id);
            }
        } else if (large_item_slot.tries < BANK_SLOT_TRIES) {
            // @bug logic: the file isn't unloaded first, as an item slot's is.
            // it is still in memory, so the retry reads nothing
            load_queue_file(large_item_slot.file, large_item_slot.buffer,
                            large_item_slot.buffer_end);
            large_item_slot.tries++;
        } else {
            bank_slot_clear(&large_item_slot);
        }
    }
}

bool item_slot_touch(unsigned short id, unsigned short kind,
                     unsigned short variant)
{
    bool held = false;
    unsigned short slot_class = kind >> 8;
    if (slot_class >= CATALOG_NO_SLOT >> 8) {
        return true;
    }
    unsigned short file;
    unsigned short bank;
    image_catalog_lookup(&file, &bank, id, kind, variant);
    if (file == FILE_KEY_NONE || bank == BANK_SLOT_EMPTY) {
        return true;
    }
    if (slot_class == 0) {
        BankSlot *slot = item_slots;
        for (int i = 0; i < ITEM_SLOTS; i++, slot++) {
            if (slot->file == file && slot->state != BANK_SLOT_FREE) {
                slot->last_used = system_state.frame_count;
                held = true;
                break;
            }
        }
    } else if (large_item_slot.file == file &&
               large_item_slot.state != BANK_SLOT_FREE) {
        large_item_slot.last_used = system_state.frame_count;
        held = true;
    }
    return held;
}

bool item_slot_is_loaded(unsigned short id, unsigned short kind)
{
    bool loaded = false;
    unsigned short slot_class = kind >> 8;
    if (slot_class >= CATALOG_NO_SLOT >> 8) {
        return true;
    }
    if (slot_class == 0) {
        unsigned short file;
        unsigned short bank;
        image_catalog_lookup(&file, &bank, id, kind, 0);
        if (file == FILE_KEY_NONE || bank == BANK_SLOT_EMPTY) {
            return false;
        }
        BankSlot *slot = item_slots;
        for (int i = 0; i < ITEM_SLOTS; i++, slot++) {
            if (slot->file == file && slot->state == BANK_SLOT_LOADED) {
                loaded = true;
                break;
            }
        }
    } else if (large_item_slot.state == BANK_SLOT_LOADED &&
               image_bank(large_item_slot.bank)->loaded) {
        loaded = true;
    }
    return loaded;
}

int image_catalog_image(unsigned short id, unsigned short kind,
                        unsigned short variant)
{
    CatalogEntry *entry;
    unsigned int end;
    // @hack type: id goes into a wider local, here and in image_catalog_lookup.
    // using id itself avoids the copy
    unsigned int wanted = id;
    int image = -1;
    switch (kind) {
    case CATALOG_REVIVE_BANNER:
        return REVIVE_BANNER_IMAGE;
    case CATALOG_SAVE_IMAGE:
        end = SAVE_IMAGES_END;
        entry = save_image_catalog;
        image = SAVE_UNLISTED_IMAGE;
        break;
    case CATALOG_ITEM_IMAGE:
        end = ITEM_NONE;
        entry = item_image_catalog;
        // @hack redundant: image is -1 already, here and in four cases below
        image = -1;
        break;
    case CATALOG_CHAPTER_IMAGE:
        // @bug memory: chapter_image_catalog has no terminator. a missing
        // chapter sends both searches into the following tables. CHAPTER_NONE
        // matches the last entry of save_image_catalog
        end = NO_END_ENTRY;
        entry = chapter_image_catalog;
        image = CHAPTER_UNLISTED_IMAGE;
        // @hack spelling: the stores come before the chapter test, here and in
        // image_catalog_lookup. testing the chapter first would allow a return
        // ahead of them
        if (id <= CHAPTER_PICTURED_LOW_LAST || id >= CHAPTER_PICTURED_HIGH ||
            id == CHAPTER_SHOWN_MISSION) {
            break;
        }
        // fall through
    case CATALOG_NO_IMAGE:
        return -1;
    case CATALOG_MAP_IMAGE:
        end = MAP_PICTURES;
        entry = language == LANGUAGE_JAPANESE ? map_image_catalog_japanese
                                              : map_image_catalog;
        image = -1;
        break;
    case CATALOG_TITLE_LOGO:
        return TITLE_LOGO_IMAGE;
    case CATALOG_MAP_ITEM_IMAGE:
        end = NO_END_ENTRY;
        entry = map_item_image_catalog;
        image = -1;
        break;
    case CATALOG_VIEWER_PAGE:
        end = VIEWER_PAGES_END;
        entry = viewer_page_catalog;
        image = -1;
        break;
    case CATALOG_RANK_NAMES:
        return RANK_NAMES_IMAGE;
    case CATALOG_109:
        end = CATALOG_109_END;
        entry = catalog_109_table;
        image = -1;
        break;
    case CATALOG_10A:
        return CATALOG_10A_IMAGE;
    case CATALOG_10B:
        return CATALOG_10B_IMAGE;
    }
    if (wanted >= end) {
        return image;
    }
    for (; entry->id != end; entry++) {
        if (wanted == entry->id) {
            image = entry->image;
            break;
        }
    }
    unsigned char level = LEVEL_NONE;
    int top_level = -1;
    int has_levels = 0;
    if (kind == CATALOG_ITEM_IMAGE) {
        level = item_level(id);
        top_level = item_chain_top_level(id);
        has_levels = item_has_levels(id);
    }
    if (has_levels && level != LEVEL_NONE && top_level >= 0) {
        CatalogEntry *leveled = !variant ? &entry[level] : &entry[variant];
        if (leveled->id == id) {
            image = leveled->image;
        }
    }
    // Japanese variants use the next image, file and bank
    if (language == LANGUAGE_JAPANESE && kind == CATALOG_ITEM_IMAGE &&
        (id >= ITEM_NR_1 && id <= ITEM_NR_3 || id == ITEM_NR_AC)) {
        image++;
    }
    return image;
}

void image_catalog_lookup(unsigned short *file, unsigned short *bank,
                          unsigned short id, unsigned short kind,
                          unsigned short variant)
{
    CatalogEntry *entry;
    unsigned int end;
    unsigned int wanted = id;
    *file = FILE_KEY_NONE;
    *bank = BANK_SLOT_EMPTY;
    // @hack spelling: each case with an unlisted picture stores the file, then
    // the table, then the bank. the file and bank stores could sit together
    switch (kind) {
    case CATALOG_REVIVE_BANNER:
        *file = REVIVE_BANNER_FILE;
        *bank = REVIVE_BANNER_BANK;
        return;
    case CATALOG_SAVE_IMAGE:
        *file = SAVE_UNLISTED_FILE;
        end = SAVE_IMAGES_END;
        entry = save_image_catalog;
        *bank = SAVE_UNLISTED_BANK;
        break;
    case CATALOG_ITEM_IMAGE:
        end = ITEM_NONE;
        entry = item_image_catalog;
        break;
    case CATALOG_CHAPTER_IMAGE:
        *file = CHAPTER_UNLISTED_FILE;
        end = NO_END_ENTRY;
        entry = chapter_image_catalog;
        *bank = CHAPTER_UNLISTED_BANK;
        if (id <= CHAPTER_PICTURED_LOW_LAST || id >= CHAPTER_PICTURED_HIGH ||
            id == CHAPTER_SHOWN_MISSION) {
            break;
        }
        // fall through
    case CATALOG_NO_IMAGE:
        *file = FILE_KEY_NONE;
        *bank = BANK_SLOT_EMPTY;
        return;
    case CATALOG_MAP_IMAGE:
        end = MAP_PICTURES;
        entry = language == LANGUAGE_JAPANESE ? map_image_catalog_japanese
                                              : map_image_catalog;
        break;
    case CATALOG_TITLE_LOGO:
        *file = TITLE_LOGO_FILE;
        *bank = TITLE_LOGO_BANK;
        return;
    case CATALOG_VIEWER_PAGE:
        *file = VIEWER_PAGE_UNLISTED_FILE;
        end = VIEWER_PAGES_END;
        entry = viewer_page_catalog;
        *bank = VIEWER_PAGE_UNLISTED_BANK;
        break;
    case CATALOG_RANK_NAMES:
        *file = RANK_NAMES_FILE;
        *bank = RANK_NAMES_BANK;
        return;
    case CATALOG_109:
        // @hack redundant: repeat the initial file and bank sentinels
        *file = FILE_KEY_NONE;
        end = CATALOG_109_END;
        entry = catalog_109_table;
        *bank = BANK_SLOT_EMPTY;
        break;
    case CATALOG_10A:
        *file = CATALOG_10A_FILE;
        *bank = CATALOG_10A_BANK;
        return;
    case CATALOG_10B:
        *file = CATALOG_10B_FILE;
        *bank = CATALOG_10B_BANK;
        return;
    }
    if (wanted >= end) {
        return;
    }
    for (; entry->id != end; entry++) {
        if (wanted == entry->id) {
            *file = entry->file;
            *bank = entry->bank;
            break;
        }
    }
    unsigned char level = LEVEL_NONE;
    int top_level = -1;
    int has_levels = 0;
    if (kind == CATALOG_ITEM_IMAGE &&
        item_inventory_list(id) == INVENTORY_LIST_SLOT_0) {
        level = item_level(id);
        top_level = item_chain_top_level(id);
        has_levels = item_has_levels(id);
    }
    if (has_levels && level != LEVEL_NONE && top_level >= 0) {
        CatalogEntry *leveled = !variant ? &entry[level] : &entry[variant];
        if (leveled->id == id) {
            *file = leveled->file;
            *bank = leveled->bank;
        }
    }
    if (language == LANGUAGE_JAPANESE && kind == CATALOG_ITEM_IMAGE &&
        (id >= ITEM_NR_1 && id <= ITEM_NR_3 || id == ITEM_NR_AC)) {
        (*file)++;
        (*bank)++;
    }
}
