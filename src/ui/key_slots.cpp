#include "file/block.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/boot.h"
#include "game/mode.h"
#include "game/world.h"
#include "item/table.h"
#include "map/data.h"
#include "map/frame.h"
#include "map/ids.h"
#include "map/map.h"
#include "menu/inventory_lists.h"
#include "save/saved_game.h"
#include "system/main.h"
#include "ui/bank_slots.h"
#include "ui/image_bank.h"

#define KEY_SLOT_FADE_LENGTH 5 // steps from transparent to opaque
#define KEY_SLOT_NOT_FADING (-1)

// slots 0, 1, 2 and 7 share the Japanese equipment text bank. all other
// items use the second bank
#define READY_LISTS_KEY 4
#define OTHER_ITEMS_KEY 5

// the maps' keys, each named for one of its maps
#define YASIKI_KEY 14
#define ZEPPELIN_KEY 15
#define TAILON_KEY 16
#define CHURCH_KEY 17
#define TOMB_KEY 18
#define RAIL_KEY 19
#define SUIRO_KEY 20
#define HORI_KEY 21
#define CAVE_KEY 22
#define JIGOKU_KEY 23
#define MAKAI_KEY 24

// tournaments after the first replace these five files
#define TECHNIQUES_FILE 0x795
#define TECHNIQUES_FILE_TOURNAMENT 0xb14
#define READY_LISTS_FILE 0x799
#define READY_LISTS_FILE_TOURNAMENT 0xb23
#define ITEM_NAMES_FILE 0x79c
#define ITEM_NAMES_FILE_TOURNAMENT 0xb24
#define CARD_TITLES_FILE 0x79e
#define CARD_TITLES_FILE_TOURNAMENT 0xb25
#define MAKAI_FILE 0x7ad
#define MAKAI_FILE_TOURNAMENT 0xb31

// refresh the last-use time of the slot that holds key's file, loaded or still
// to load. return true for a hit or a key with no bank
bool key_slot_touch(unsigned short key);
// find key's file and bank, or FILE_KEY_NONE and BANK_SLOT_EMPTY if none
void key_catalog_lookup(unsigned short key, unsigned short *file,
                        unsigned short *bank);
void key_slot_fades_step(void);

// a key of KEYS terminates the catalog
CatalogEntry key_catalog[KEYS + 1] = {
#include "ui/key_slots/key_catalog.inc"
};

// steps remaining until full opacity, or KEY_SLOT_NOT_FADING
short key_slot_fade_steps[KEY_SLOTS];

unsigned short large_slot_map_image;

BankSlot key_slots[KEY_SLOTS];

float key_slot_fades[KEY_SLOTS];

static inline void key_slot_fade_start(unsigned short index)
{
    // @hack redundant: a test that key_slots_step's index always passes
    if (index < KEY_SLOTS) {
        key_slot_fade_steps[index] = KEY_SLOT_FADE_LENGTH;
        key_slot_fades[index] = 0.0F;
    }
}

void chapter_screen_key_take(void)
{
    unsigned short key = CHAPTER_SCREEN_KEY;
    if (language != LANGUAGE_JAPANESE) {
        return;
    }
    if (key_slot_is_loaded(key)) {
        return;
    }
    key_slots_take(1, &key, 1);
}

void current_map_key_take(void)
{
    if (language != LANGUAGE_JAPANESE) {
        return;
    }
    unsigned short key = map_key(map_current);
    if (key >= KEYS) {
        return;
    }
    key_slots_take(1, &key, map_frame_current);
}

void map_key_take(unsigned short id, unsigned char index)
{
    if (index >= KEY_SLOTS || language != LANGUAGE_JAPANESE) {
        return;
    }
    unsigned short key = map_key(id);
    if (key >= KEYS) {
        return;
    }
    key_slots_take(1, &key, index);
}

unsigned short map_key(unsigned short id)
{
    unsigned short key = KEY_NONE;
    if ((id >= MAP_MISSION_00 && id < MAP_IDS) || id == MAP_LIVE_STORY_02) {
        return YASIKI_KEY;
    }
    switch (id) {
    case MAP_YASIKI_00:
    case MAP_SSATO_00:
    case MAP_SSATO_02:
    case MAP_VS_MURAI:
    case MAP_VS_KIBAMUSYA:
    case MAP_VS_KIBAMUSYA_LEADER:
    case MAP_YASIKI_01_RTM:
    case MAP_YASIKI_02_RTM:
        key = YASIKI_KEY;
        break;
    case MAP_ZEPPELIN_01:
    case MAP_VS_DAINAMO:
        key = ZEPPELIN_KEY;
        break;
    case MAP_TAILON_A_01:
    case MAP_TAILON_A_03:
    case MAP_TAILON_A_04:
    case MAP_TAILON_B_01:
    case MAP_TAILON_B_02:
    case MAP_TAILON_B_03:
    case MAP_TAILON_B_04:
    case MAP_VS_HYDRABUCCUS_1:
    case MAP_VS_HELI_IN_TAYLON:
    case MAP_TAILON_A_05:
    case MAP_TAILON_B_05:
        key = TAILON_KEY;
        break;
    case MAP_CHURCH_01:
    case MAP_CHURCH_02:
    case MAP_CHURCH_03:
    case MAP_STADIUM:
    case MAP_VS_ARUMA:
    case MAP_VS_DOKU:
    case MAP_CHURCH_04:
        key = CHURCH_KEY;
        break;
    case MAP_TOMB_01:
    case MAP_TOMB_02:
    case MAP_TOMB_11:
    case MAP_TOMB_12:
    case MAP_VS_KASEKI_KYOURYU:
    case MAP_VS_HYDRABUCCUS_2:
    case MAP_TOMB_03:
        key = TOMB_KEY;
        break;
    case MAP_RAIL_11:
    case MAP_VS_TANK:
    case MAP_VS_HELI:
        key = RAIL_KEY;
        break;
    case MAP_SUIRO_00:
    case MAP_VS_UNAGI:
    case MAP_VS_UNAGI_X_2:
    case MAP_VS_YOKURYUU:
        key = SUIRO_KEY;
        break;
    case MAP_HORI:
    case MAP_ISLAND_01:
        key = HORI_KEY;
        break;
    case MAP_CAVE:
    case MAP_VS_YOTUN_FURAU:
    case MAP_VS_FIRE_UNAGI:
    case MAP_VS_SMOUGON:
        key = CAVE_KEY;
        break;
    case MAP_JIGOKU:
    case MAP_VS_SUPER_ARUMA:
        key = JIGOKU_KEY;
        break;
    case MAP_BOFF_01:
    case MAP_CORE_01:
    case MAP_MAKAI:
    case MAP_MEIKAI:
    case MAP_CHIJO:
    case MAP_KOTEI:
    case MAP_MAKAI_01:
    case MAP_MAKAI_11:
    case MAP_VS_DOHKUS_SPIRIT:
    case MAP_VS_MARUBASU_1:
    case MAP_VS_MARUBASU_2:
    case MAP_VS_MARUBASU_3:
    case MAP_VS_HOLY_EMPEROR:
    case MAP_VS_SUPER_MURAI:
    case MAP_VS_HOLY_EMPEROR_2ND:
        key = MAKAI_KEY;
        break;
    default: {
        unsigned short value = data_map_key(id);
        if (value < KEYS) {
            key = value;
        }
        break;
    }
    }
    return key;
}

void subtitle_key_take(void)
{
    unsigned short key = SUBTITLE_KEY;
    if (game_mode_running != MODE_VIEWER) {
        key_slots_take(1, &key, 3);
    } else {
        key_slots_take(1, &key, 1);
    }
}

void description_key_take(void)
{
    unsigned short key = DESCRIPTION_KEY;
    if (language != LANGUAGE_JAPANESE) {
        return;
    }
    if (key_slot_is_loaded(key)) {
        return;
    }
    key_slots_take(1, &key, 1);
}

void card_titles_key_take(void)
{
    unsigned short key = CARD_TITLES_KEY;
    if (language != LANGUAGE_JAPANESE) {
        return;
    }
    if (key_slot_is_loaded(key)) {
        return;
    }
    key_slots_take(1, &key, 1);
}

void remark_key_take(void)
{
    unsigned short key = REMARK_KEY;
    if (language != LANGUAGE_JAPANESE) {
        return;
    }
    if (key_slot_is_loaded(key)) {
        return;
    }
    key_slots_take(1, &key, 1);
}

void item_names_key_take(void)
{
    unsigned short key = ITEM_NAMES_KEY;
    if (language != LANGUAGE_JAPANESE) {
        return;
    }
    if (key_slot_is_loaded(key)) {
        return;
    }
    key_slots_take(1, &key, 0);
}

void item_list_key_take(unsigned short id)
{
    if (language != LANGUAGE_JAPANESE) {
        return;
    }
    if (id >= ITEM_NONE) {
        return;
    }
    if (item_list_key_is_loaded(id)) {
        return;
    }
    char list = item_inventory_list(id);
    unsigned short key;
    // @hack spelling: test slot 7 before slot 2, out of list order
    if (list == INVENTORY_LIST_SLOT_0 || list == INVENTORY_LIST_SLOT_1 ||
        list == INVENTORY_LIST_SLOT_7 || list == INVENTORY_LIST_SLOT_2) {
        key = READY_LISTS_KEY;
    } else {
        key = OTHER_ITEMS_KEY;
    }
    key_slots_take(1, &key, 1);
}

int item_list_key_is_loaded(unsigned short id)
{
    if (id >= ITEM_NONE) {
        return 0;
    }
    char list = item_inventory_list_inline(id);
    // @hack spelling: test slot 7 before slot 2, out of list order
    if (list == INVENTORY_LIST_SLOT_0 || list == INVENTORY_LIST_SLOT_1 ||
        list == INVENTORY_LIST_SLOT_7 || list == INVENTORY_LIST_SLOT_2) {
        return key_slot_is_loaded(READY_LISTS_KEY);
    }
    return key_slot_is_loaded(OTHER_ITEMS_KEY);
}

float item_list_key_fade(unsigned short id)
{
    if (id >= ITEM_NONE) {
        return 0.0F;
    }
    char list = item_inventory_list_inline(id);
    // @hack spelling: test slot 7 before slot 2, out of list order
    if (list == INVENTORY_LIST_SLOT_0 || list == INVENTORY_LIST_SLOT_1 ||
        list == INVENTORY_LIST_SLOT_7 || list == INVENTORY_LIST_SLOT_2) {
        return key_fade(READY_LISTS_KEY);
    }
    return key_fade(OTHER_ITEMS_KEY);
}

void key_slots_init(void)
{
    FileAddress own_buffer =
        (FileAddress)loaded_files[LOADED_IMAGE_BANK_FILES].data +
        KEY_SLOT_BUFFERS_OFFSET;
    FileAddress shared_buffer =
        (FileAddress)loaded_files[LOADED_IMAGE_BANK_FILES].data +
        (ITEM_SLOT_BUFFERS_OFFSET + KEY_SLOTS_UNSHARED * BANK_SLOT_BUFFER_SIZE);
    BankSlot *slot = key_slots;
    for (int i = 0; i < KEY_SLOTS; i++, slot++) {
        if (slot->state != BANK_SLOT_FREE && slot->bank < IMAGE_BANKS &&
            image_bank(slot->bank)->loaded) {
            image_bank_release_index(slot->bank);
            load_queue_unload_file(slot->file);
        }
        slot->state = BANK_SLOT_FREE;
        slot->index = i;
        slot->id = BANK_SLOT_EMPTY;
        slot->kind = BANK_SLOT_NO_KIND;
        slot->file = FILE_KEY_NONE;
        slot->bank = BANK_SLOT_EMPTY;
        // @bug logic: reset drops any unload that key_slots_step has
        // yet to request, just as reusing the slot does in key_slots_take
        slot->file_unloading = FILE_KEY_NONE;
        slot->unload_asked = 0;
        if (i < KEY_SLOTS_UNSHARED) {
            slot->buffer = own_buffer;
            own_buffer += BANK_SLOT_BUFFER_SIZE;
            slot->buffer_end = own_buffer;
        } else {
            slot->buffer = shared_buffer;
            shared_buffer += BANK_SLOT_BUFFER_SIZE;
            slot->buffer_end = shared_buffer;
        }
        key_slot_fade_steps[i] = KEY_SLOT_NOT_FADING;
        key_slot_fades[i] = 0.0F;
        slot->last_used = 0;
        slot->tries = 0;
    }
}

void key_slot_release(unsigned char index)
{
    if (index >= KEY_SLOTS) {
        return;
    }
    BankSlot *slot = &key_slots[index];
    if (slot->state != BANK_SLOT_FREE && slot->state != BANK_SLOT_QUEUED &&
        slot->bank < IMAGE_BANKS) {
        if (image_bank(slot->bank)->loaded) {
            image_bank_release_index(slot->bank);
        }
        load_queue_unload_file(slot->file);
    }
    key_slot_fade_steps[index] = KEY_SLOT_NOT_FADING;
    key_slot_fades[index] = 0.0F;
    bank_slot_clear(slot);
}

void key_slots_release_others(unsigned short key)
{
    if (key >= KEYS) {
        return;
    }
    BankSlot *slot = key_slots;
    for (int i = 0; i < KEY_SLOTS; i++, slot++) {
        if (slot->id != key && slot->state != BANK_SLOT_FREE) {
            if (slot->state != BANK_SLOT_QUEUED && slot->bank < IMAGE_BANKS) {
                if (image_bank(slot->bank)->loaded) {
                    image_bank_release_index(slot->bank);
                }
                slot->file_unloading = slot->file;
                slot->unload_asked = 0;
            }
            bank_slot_clear(slot);
            key_slot_fade_steps[i] = KEY_SLOT_NOT_FADING;
            key_slot_fades[i] = 0.0F;
        }
    }
}

bool key_slots_take(unsigned char count, const unsigned short *keys,
                    unsigned char index)
{
    bool taken = false;
    bool at_index = false;
    if (count > KEY_SLOTS) {
        count = KEY_SLOTS;
    } else if (count == 1 && index < KEY_SLOTS) {
        at_index = true;
    }
    for (int i = 0; i < count; i++) {
        BankSlot *each = key_slots;
        BankSlot *slot = 0;
        unsigned short file;
        unsigned short bank;
        key_catalog_lookup(keys[i], &file, &bank);
        if (file == FILE_KEY_NONE || bank == BANK_SLOT_EMPTY) {
            continue;
        }
        if (key_slot_touch(keys[i])) {
            continue;
        }
        if (at_index) {
            slot = &key_slots[index];
            if (index >= KEY_SLOTS_UNSHARED) {
                item_slot_release(index);
            }
        } else {
            for (int j = 0; j < KEY_SLOTS_UNSHARED; j++, each++) {
                if (each->state == BANK_SLOT_FREE) {
                    slot = each;
                    break;
                }
                if (!slot || each->last_used < slot->last_used) {
                    slot = each;
                }
            }
        }
        // @hack redundant: both selection paths assign a non-null slot
        if (!slot) {
            continue;
        }
        if (slot->state != BANK_SLOT_FREE && slot->bank != BANK_SLOT_EMPTY) {
            image_bank_release_index(slot->bank);
            // @bug logic: reusing this slot before key_slots_step loses
            // the pending unload. the next file overwrites the buffer, but
            // file_blocks still lists the old file. a later request for the
            // old file skips the read
            slot->file_unloading = slot->file;
            slot->unload_asked = 0;
        }
        slot->id = keys[i];
        slot->state = BANK_SLOT_QUEUED;
        slot->kind = KEY_SLOT_KIND;
        slot->last_used = system_state.frame_count;
        slot->file = file;
        slot->bank = bank;
        slot->tries = 0;
        key_slot_fades[slot - key_slots] = 0.0F;
        taken = true;
    }
    return taken;
}

void key_slots_step(void)
{
    key_slot_fades_step();
    BankSlot *slot = key_slots;
    for (int i = 0; i < KEY_SLOTS; i++, slot++) {
        unsigned short unloading = slot->file_unloading;
        // wait for the old file to leave the buffer before loading another
        if (unloading != FILE_KEY_NONE) {
            if (!slot->unload_asked ||
                file_address(unloading, slot->buffer, slot->buffer_end)) {
                if (!slot->unload_asked) {
                    load_queue_unload_file(slot->file_unloading);
                    slot->unload_asked = 1;
                }
                continue;
            }
            slot->file_unloading = FILE_KEY_NONE;
            slot->unload_asked = 0;
        }
        if (slot->state == BANK_SLOT_WAITING) {
            // once the queue drains, a missing file means the load failed
            if (!load_queue_busy_inline()) {
                unsigned short file = slot->file;
                if (!file_address(file, slot->buffer, slot->buffer_end)) {
                    if (slot->tries < BANK_SLOT_TRIES) {
                        load_queue_file(slot->file, slot->buffer,
                                        slot->buffer_end);
                        slot->tries++;
                    } else {
                        slot->id = BANK_SLOT_EMPTY;
                        slot->file = FILE_KEY_NONE;
                        // @hack redundant: the unload check already cleared
                        // file_unloading
                        slot->file_unloading = FILE_KEY_NONE;
                        slot->bank = BANK_SLOT_EMPTY;
                        slot->state = BANK_SLOT_FREE;
                        slot->kind = BANK_SLOT_NO_KIND;
                        slot->last_used = 0;
                        slot->tries = 0;
                    }
                } else {
                    slot->state = BANK_SLOT_LOADED;
                    // @bug logic: ignoring image_bank_load_index's result
                    // leaves the slot marked loaded on failure. the same
                    // key cannot trigger a retry until the slot is free
                    image_bank_load_index(slot->bank,
                                          (XPR_HEADER *)slot->buffer);
                    ImageBank *bank = image_bank(slot->bank);
                    if (bank) {
                        bank->in_use = 1;
                    }
                    key_slot_fade_start(i);
                }
            }
        } else if (slot->state == BANK_SLOT_QUEUED) {
            load_queue_file(slot->file, slot->buffer, slot->buffer_end);
            slot->state = BANK_SLOT_WAITING;
        }
    }
}

bool key_slot_touch(unsigned short key)
{
    bool held = false;
    unsigned short file;
    unsigned short bank;
    key_catalog_lookup(key, &file, &bank);
    if (file == FILE_KEY_NONE || bank == BANK_SLOT_EMPTY) {
        return true;
    }
    BankSlot *slot = key_slots;
    for (int i = 0; i < KEY_SLOTS; i++, slot++) {
        if (slot->file == file && slot->state != BANK_SLOT_FREE) {
            slot->last_used = system_state.frame_count;
            held = true;
            break;
        }
    }
    return held;
}

bool key_slot_is_loaded(unsigned short key)
{
    bool loaded = false;
    unsigned short file;
    unsigned short bank;
    key_catalog_lookup(key, &file, &bank);
    if (file == FILE_KEY_NONE || bank == BANK_SLOT_EMPTY) {
        return false;
    }
    BankSlot *slot = key_slots;
    for (int i = 0; i < KEY_SLOTS; i++, slot++) {
        if (slot->file == file && slot->state == BANK_SLOT_LOADED) {
            loaded = true;
            break;
        }
    }
    return loaded;
}

void key_catalog_lookup(unsigned short key, unsigned short *file,
                        unsigned short *bank)
{
    // @hack spelling: widen key before comparing it with catalog IDs
    unsigned int wanted = key;
    *file = FILE_KEY_NONE;
    *bank = BANK_SLOT_EMPTY;
    CatalogEntry *entry = key_catalog;
    if (wanted >= KEYS) {
        return;
    }
    for (; entry->id != KEYS; entry++) {
        if (wanted == entry->id) {
            *file = entry->file;
            *bank = entry->bank;
            if (saved_game.tournament > 1) {
                switch (*file) {
                case TECHNIQUES_FILE:
                    *file = TECHNIQUES_FILE_TOURNAMENT;
                    break;
                case READY_LISTS_FILE:
                    *file = READY_LISTS_FILE_TOURNAMENT;
                    break;
                case ITEM_NAMES_FILE:
                    *file = ITEM_NAMES_FILE_TOURNAMENT;
                    break;
                case CARD_TITLES_FILE:
                    *file = CARD_TITLES_FILE_TOURNAMENT;
                    break;
                case MAKAI_FILE:
                    *file = MAKAI_FILE_TOURNAMENT;
                    break;
                }
            }
            return;
        }
    }
}

void key_slot_fades_step(void)
{
    for (int i = 0; i < KEY_SLOTS; i++) {
        if (key_slot_fade_steps[i] >= 0) {
            key_slot_fades[i] =
                1.0F - key_slot_fade_steps[i] * (1.0F / KEY_SLOT_FADE_LENGTH);
            key_slot_fade_steps[i]--;
        }
    }
}
