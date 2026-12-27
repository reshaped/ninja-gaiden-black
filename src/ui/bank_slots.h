// four item slots and one large slot hold images by kind and ID. four key
// slots hold banks by key. key slots 2 and 3 share buffers with item slots
// 2 and 3. the large slot overlaps all four item buffers.
//
// taking a slot frees any overlapping slots and requests an unload for each
// resident bank. a pending read can still finish after item_slots_init,
// item_slots_release, item_slot_release or key_slots_init frees its slot.
// that leaves the file loaded with no slot to release it
#ifndef UI_BANK_SLOTS_H
#define UI_BANK_SLOTS_H

#include "file/block.h"

#define ITEM_SLOTS 4
#define KEY_SLOTS 4
#define KEY_SLOTS_UNSHARED 2 // slots 0 and 1 have dedicated buffers

#define KEYS 33
#define KEY_NONE KEYS // map has no text bank
// Japanese text banks. ui/key_slots.cpp defines map and inventory list keys
#define TECHNIQUES_KEY 0
#define DESCRIPTION_KEY 1
#define CHAPTER_SCREEN_KEY 3 // also used on the save screens
#define INSTALL_SCREEN_KEY 6
#define ITEM_NAMES_KEY 7
#define CARD_TITLES_KEY 9
#define OPTIONS_KEY 10 // and on the startup, choice and online screens
#define SUBTITLE_KEY 11
#define SCENE_KEY 12
#define REMARK_KEY 13
#define ONLINE_KEY 30
#define FRONT_END_KEY 31
// let key_slots_take choose between slots 0 and 1
#define KEY_SLOT_UNNAMED 0xff

#define BANK_SLOT_BUFFER_SIZE 0x11000 // an item or a key slot's, in bytes
// slot buffer offsets in bytes from the start of LOADED_IMAGE_BANK_FILES
// (file/loaded.h). the buffers for key slots 0 and 1 follow the item
// slot buffers
#define ITEM_SLOT_BUFFERS_OFFSET 0x136800
#define KEY_SLOT_BUFFERS_OFFSET                                                \
    (ITEM_SLOT_BUFFERS_OFFSET + ITEM_SLOTS * BANK_SLOT_BUFFER_SIZE)

// kinds below CATALOG_LARGE use item slots. kinds from CATALOG_LARGE up to
// but excluding CATALOG_NO_SLOT use the large slot
#define CATALOG_ITEM_IMAGE 0 // the id is the item
#define CATALOG_SAVE_IMAGE 1 // the id is a SaveSummary's picture
#define CATALOG_REVIVE_BANNER 2 // ignores the ID
#define CATALOG_LARGE 0x100
#define CATALOG_MAP_IMAGE 0x100 // the id is below MAP_PICTURES
#define CATALOG_CHAPTER_IMAGE 0x101 // the id is the chapter
#define CATALOG_TITLE_LOGO 0x102 // ignores the ID
#define CATALOG_VIEWER_PAGE 0x103 // the id is a page of the movie viewer
#define CATALOG_RANK_NAMES 0x105 // ignores the ID
#define CATALOG_NO_SLOT 0x200

#define REVIVE_BANNER_IMAGE 0x566
#define RANK_NAMES_FILE 0x791
#define RANK_NAMES_BANK 337

// a free slot's kind is BANK_SLOT_NO_KIND, its id and its bank are
// BANK_SLOT_EMPTY, and its file is FILE_KEY_NONE (file/block.h)
#define BANK_SLOT_NO_KIND 0x202
#define BANK_SLOT_EMPTY 0xffff

#define KEY_SLOT_KIND 0 // the kind of a key slot that holds a key
// retries after a failed read
#define BANK_SLOT_TRIES 3

enum BankSlotState {
    BANK_SLOT_FREE,
    BANK_SLOT_WAITING, // waiting for file data
    BANK_SLOT_LOADED,
    BANK_SLOT_QUEUED // key slot awaiting a load request
};

struct BankSlot {
    unsigned char state; // a BankSlotState
    unsigned char index; // nothing reads it
    unsigned short id; // the picture's id, or the key
    unsigned short kind;
    unsigned short file; // the file that holds the bank
    unsigned short bank; // its index in image_banks
    // previous file awaiting unload in a key slot, or FILE_KEY_NONE
    unsigned short file_unloading;
    unsigned short unload_asked; // 1 after requesting the unload
    char pad_e[2];
    FileAddress buffer; // the address its file loads at
    FileAddress buffer_end;
    // system_state.frame_count at the last assignment or repeat request
    // for a key or image. large images bypass this update
    unsigned int last_used;
    unsigned int tries; // the times its file has been asked for again
};

// leveled items have consecutive entries in the image catalog starting at
// level 0. the key catalog uses the same entry layout
struct CatalogEntry {
    unsigned int id; // the picture's id, or the key
    int image; // nothing reads it in the key catalog
    unsigned short file; // the file that holds the bank
    unsigned short bank;
};

extern struct BankSlot key_slots[KEY_SLOTS];
// each key slot's fade, which rises from 0 to 1 once its bank loads
extern float key_slot_fades[KEY_SLOTS];
// map picture to load for CATALOG_MAP_IMAGE, or MAP_PICTURES for none
extern unsigned short large_slot_map_image;

// free the item slots, the large slot and key slots 2 and 3
void item_slots_release(void);
// free the same slots, and give the item slots and the large slot their
// buffers. large_slot_map_image becomes MAP_PICTURES
void item_slots_init(void);
// free the item slot at index, and the large slot
void item_slot_release(unsigned char index);
// request images and return whether any slot was taken. skip images
// already held and unknown IDs. missing save pictures use SAVE_PICTURE_EMPTY.
// missing viewer pages use page 0. see image_catalog_image for chapters.
//
// take up to ITEM_SLOTS IDs, using free slots first and then the least
// recently used. the large slot takes only ids[0]. CATALOG_MAP_IMAGE uses
// large_slot_map_image instead and clears map_view.marker_shown.
//
// variant selects a weapon level for INVENTORY_LIST_SLOT_0. zero uses
// the current level
bool item_slots_take(unsigned short *ids, unsigned short kind,
                     unsigned short variant, unsigned char count);
// once per step, load banks for completed reads and call map_view_set for
// map pictures. a failed read frees the slot after BANK_SLOT_TRIES retries
void item_slots_step(void);
// check the current item level. for large images this ignores id and
// returns true if the large slot holds any loaded bank
bool item_slot_is_loaded(unsigned short id, unsigned short kind);
// return the image index or -1 for a missing entry. variant selects the
// item level, with 0 for the current level. missing save pictures use
// SAVE_PICTURE_EMPTY. a missing chapter at or above 0x80 can match another
// catalog's entry. CHAPTER_NONE matches SAVE_PICTURE_EMPTY
int image_catalog_image(unsigned short id, unsigned short kind,
                        unsigned short variant);

// free and assign buffers to all key slots. this drops pending unloads
// that key_slots_step has yet to request
void key_slots_init(void);
// free the key slot at index
void key_slot_release(unsigned char index);
// release key slots except those holding key. KEY_NONE releases nothing
void key_slots_release_others(unsigned short key);
// reserve up to KEY_SLOTS banks. skip keys with no bank and those already
// held. return true if any slot was taken.
//
// a single key can request a specific slot. KEY_SLOT_UNNAMED and multi-key
// requests use slots 0 and 1, preferring a free slot, then the least recently
// used. reusing a slot twice before key_slots_step loses the first unload
bool key_slots_take(unsigned char count, const unsigned short *keys,
                    unsigned char index);
// once per step, advance fades and load banks for completed reads.
// after BANK_SLOT_TRIES retries a failed read frees the slot. the caller
// must request that key again
void key_slots_step(void);
// check the slot state. a successful read followed by a failed bank load
// still counts as loaded
bool key_slot_is_loaded(unsigned short key);
// the key of map id's bank, or KEY_NONE
unsigned short map_key(unsigned short id);

// in LANGUAGE_JAPANESE, take a key into a slot unless its bank is loaded. the
// slot is 1, but item_names_key_take's is 0
void chapter_screen_key_take(void);
void description_key_take(void);
void card_titles_key_take(void);
void remark_key_take(void);
void item_names_key_take(void);
// request the key selected by the inventory list for this item. ITEM_NONE has
// no key
void item_list_key_take(unsigned short id);
int item_list_key_is_loaded(unsigned short id);
float item_list_key_fade(unsigned short id); // key_fade for that key

// in LANGUAGE_JAPANESE, take map_current's key into slot map_frame_current
void current_map_key_take(void);
// in LANGUAGE_JAPANESE, take map id's key into slot index
void map_key_take(unsigned short id, unsigned char index);
// take SUBTITLE_KEY, in any language, into slot 3, or slot 1 in MODE_VIEWER
void subtitle_key_take(void);

// release the bank and request a file unload before clearing the slot
inline void bank_slot_clear(BankSlot *slot)
{
    slot->state = BANK_SLOT_FREE;
    slot->kind = BANK_SLOT_NO_KIND;
    slot->id = BANK_SLOT_EMPTY;
    slot->file = FILE_KEY_NONE;
    slot->bank = BANK_SLOT_EMPTY;
    slot->last_used = 0;
    slot->tries = 0;
}

// return the slot's fade, or 0 if no slot holds key
//
// @hack link: __forceinline in place of inline keeps key_fade inside
// item_list_key_fade
__forceinline float key_fade(unsigned short key)
{
    struct BankSlot *slot = key_slots;
    int i = 0;
    do {
        if (slot->id == key) {
            return key_slot_fades[i];
        }
        i++;
        slot++;
    } while (i < KEY_SLOTS);
    return 0.0F;
}

#endif
