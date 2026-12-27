#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <winbase.h>
#include <winerror.h>
#include <xbox.h>
#ifdef NGB_ARM64
#include <memory>
#include "arm_save_text.h"
#include "profile.h"
#endif
#include "game/chapter.h"
#include "game/world.h"
#include "menu/save_summary.h"
#include "save/save_file.h"
#include "save/save_list.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "save/save_list/text.inc"

// keep the other title's save drive mounted for the lifetime of this object
struct AlternateTitleMount {
    char drive;
    bool mounted;
    AlternateTitleMount(const char *root, unsigned long title_id)
        : drive(0), mounted(false)
    {
        unsigned long error = XMountAlternateTitleA(root, title_id, &drive);
        mounted = error == ERROR_SUCCESS;
    }
    ~AlternateTitleMount();
};

unsigned long __stdcall save_list_read_thread(void *parameter);
void unlocks_from_other_title(void);

struct SaveList save_slots;

AlternateTitleMount::~AlternateTitleMount()
{
    if (mounted) {
        XUnmountAlternateTitleA(drive);
    }
}

// save_list_entry_read recovers the slot from the one-based number at the
// start of the name
WCHAR *save_game_name(WCHAR *name, int slot)
{
    WCHAR time[256];
    play_time_text_wide(time, saved_game.play_time);
    if (saved_game.play_mode >= PLAY_MODE_CHAPTER_ROW &&
        saved_game.play_mode <= PLAY_MODE_MISSION_ALT) {
#ifdef NGB_ARM64
        save_name_format(name, MAX_GAMENAME, MISSION_NAME_FORMAT_TEXT, slot + 1,
                         time);
#else
        swprintf(name, MISSION_NAME_FORMAT_TEXT, slot + 1, time);
#endif
    } else {
#ifdef NGB_ARM64
        save_name_format(name, MAX_GAMENAME, CHAPTER_NAME_FORMAT_TEXT, slot + 1,
                         chapter_current + 1, time);
#else
        swprintf(name, CHAPTER_NAME_FORMAT_TEXT, slot + 1, chapter_current + 1,
                 time);
#endif
    }
    return name;
}

void save_list_read_start(SaveList *list)
{
    for (int i = 0; i < SAVE_SLOTS; i++) {
        SaveListEntry *entry = &list->entries[i];
        entry->directory[0] = 0;
        entry->name[0] = 0;
        entry->result = SAVE_LIST_EMPTY;
    }
    list->thread = CreateThread(0, 0, save_list_read_thread, list, 0, 0);
}

#ifdef NGB_ARM64
int save_space_for_new(void)
{
    ngb::Profile::Volume info;
    if (!ngb::Profile::volume(info)) {
        return SAVE_IO_FAILED;
    }
    return info.available / SAVE_BLOCK_SIZE >= saved_game_blocks(info.cluster)
               ? SAVE_OK
               : SAVE_LIST_NO_ROOM;
}
#endif

int __stdcall save_list_write_new(SaveList *list)
{
#ifdef NGB_ARM64
    if (system_save.save_order.count >= SAVE_SLOTS) {
        return list->status = SAVE_LIST_NO_ROOM;
    }
    int space = save_space_for_new();
    if (space != SAVE_OK) {
        return list->status = space;
    }
#else
    ULARGE_INTEGER free_bytes;
    // @bug uninitialized: if the disk query fails, the space check uses
    // an uninitialized byte count
    GetDiskFreeSpaceExA(saves_root, &free_bytes, 0, 0);
    unsigned int free_blocks =
        (unsigned int)(free_bytes.QuadPart / SAVE_BLOCK_SIZE);
    // @bug arithmetic: a failed cluster query returns 0, which becomes
    // the divisor in saved_game_blocks
    unsigned int cluster_size = XGetDiskClusterSizeA(saves_root);
    unsigned int needed = saved_game_blocks(cluster_size);
    if (free_blocks < needed) {
        return list->status = SAVE_LIST_NO_ROOM;
    }
#endif
    SaveListEntry *entry = 0;
    int slot;
    for (slot = 0; slot < SAVE_SLOTS; slot++) {
        if (list->entries[slot].result == SAVE_LIST_EMPTY) {
            entry = &list->entries[slot];
            break;
        }
    }
#ifdef NGB_ARM64
    if (!entry) {
        return list->status = SAVE_LIST_NO_ROOM;
    }
    SaveListEntry *current = entry;
    SaveListEntry next = {};
    next.result = SAVE_LIST_EMPTY;
    entry = &next;
#endif
    save_game_name(entry->name, slot);
    int result = save_game_write(entry->directory, entry->name, &saved_game,
                                 sizeof(saved_game), 0, 0, 0);
    // @hack redundant: the chosen slot is always empty
    if (entry->result != SAVE_LIST_EMPTY || result == SAVE_OK) {
        entry->result = result;
        if (result == SAVE_OK) {
            system_save.save_order.slots[system_save.save_order.count++] = slot;
        }
    }
#ifdef NGB_ARM64
    if (result == SAVE_CHANGED) {
        return list->status = result;
    }
    if (result == SAVE_OK) {
        *current = next;
    }
#endif
    return list->status = entry->result;
}

int __stdcall save_list_write_over(SaveList *list, int slot)
{
    SaveListEntry *entry = &list->entries[slot];
    // @bug logic: if deletion fails and the new name differs, a successful
    // write leaves two saves for the same slot
#ifdef NGB_ARM64
    // the Mac device replaces the slot in one transaction. publish its new
    // name and directory only after a successful commit
    if (entry->result == SAVE_LIST_EMPTY) {
        return list->status = SAVE_LIST_EMPTY;
    }
    SaveListEntry *current = entry;
    SaveListEntry next = *entry;
    entry = &next;
#else
    XDeleteSaveGame(saves_root, entry->name);
#endif
    save_game_name(entry->name, slot);
    int result = save_game_write(entry->directory, entry->name, &saved_game,
                                 sizeof(saved_game), 0, 0, 0);
    if (entry->result != SAVE_LIST_EMPTY || result == SAVE_OK) {
        entry->result = result;
    }
#ifdef NGB_ARM64
    if (result == SAVE_OK) {
        *current = *entry;
    }
#endif
    return list->status = entry->result;
}

#ifdef NGB_ARM64
static bool save_list_entry_fill(XGAME_FIND_DATA *find, SaveList *list,
                                 SavedGame *data, int result,
                                 SaveSummary *summaries);
#endif

// a missing file leaves the entry and summary untouched and returns false.
// other read failures still occupy a slot marked SAVE_SUMMARY_FAILED
bool __stdcall save_list_entry_read(unsigned int size, XGAME_FIND_DATA *find,
                                    SaveList *list, SavedGame *data)
{
    int result = save_game_read(find->szSaveGameDirectory, data, size, 0, 0, 0);
#ifdef NGB_ARM64
    return save_list_entry_fill(find, list, data, result, save_summaries);
}

static bool save_list_entry_fill(XGAME_FIND_DATA *find, SaveList *list,
                                 SavedGame *data, int result,
                                 SaveSummary *summaries)
{
#endif
    // @hack redundant: the inner test already excludes SAVE_OK
    if (result != SAVE_OK) {
        if (result == SAVE_NOT_FOUND) {
            return false;
        }
    }
    // @bug memory: an unchecked slot number outside 1 through SAVE_SLOTS
    // writes past both arrays. a missing number gives index -1
#ifdef NGB_ARM64
    int slot = save_name_number(find->szSaveGameName, MAX_GAMENAME) - 1;
    SaveSummary *summary = &summaries[slot];
#else
    int slot = wcstol(find->szSaveGameName, 0, 10) - 1;
    SaveSummary *summary = &save_summaries[slot];
#endif
    unsigned char state;
    // @hack redundant: SAVE_NOT_FOUND already returned false
    if (result != SAVE_NOT_FOUND) {
        state = result == SAVE_OK ? SAVE_SUMMARY_USED : SAVE_SUMMARY_FAILED;
    } else {
        state = SAVE_SUMMARY_EMPTY;
    }
    summary->state = state;
    if (state == SAVE_SUMMARY_USED) {
        save_summary_fill(data, summary, slot);
    } else {
        summary->picture = SAVE_PICTURE_FAILED;
    }
    SaveListEntry *entry = &list->entries[slot];
    strcpy(entry->directory, find->szSaveGameDirectory);
#ifdef NGB_ARM64
    save_name_copy(entry->name, find->szSaveGameName, MAX_GAMENAME);
#else
    wcscpy(entry->name, find->szSaveGameName);
#endif
    entry->result = result;
    return true;
}

// keep existing saves in order, append newly found saves and put empty
// slots last. if the selected slot is empty, select the first save or 0.
// the read count is unused
void __stdcall save_order_update(SaveList *list, int read)
{
    unsigned char kept[SAVE_SLOTS];
    unsigned char listed[SAVE_SLOTS];
    unsigned char order[SAVE_SLOTS];
    unsigned char count = 0;
    unsigned int i;
    memset(listed, 0, sizeof(listed));
    memset(kept, 0, sizeof(kept));
    // @bug memory: unchecked counts and slot indices from the system save
    // can exceed the arrays. duplicate occupied slots can also overflow
    // save_order when the remaining slots are appended
    for (i = 0; i < system_save.save_order.count; i++) {
        int slot = system_save.save_order.slots[i];
        if (list->entries[slot].result != SAVE_LIST_EMPTY) {
            kept[slot] = 1;
            order[count++] = slot;
        }
    }
    for (i = 0; i < SAVE_SLOTS; i++) {
        if (!kept[i] && list->entries[i].result != SAVE_LIST_EMPTY) {
            order[count++] = i;
        }
    }
    for (i = 0; i < count; i++) {
        system_save.save_order.slots[i] = order[i];
    }
    for (i = 0; i < count; i++) {
        listed[order[i]] = 1;
    }
    unsigned char *rest;
    for (i = 0, rest = &system_save.save_order.slots[count]; i < SAVE_SLOTS;
         i++) {
        if (!listed[i]) {
            *rest++ = i;
        }
    }
    system_save.save_order.count = count;
    // @bug memory: a save_chosen of SAVE_SLOTS or more reads past entries
    if (list->entries[system_save.save_chosen].result == SAVE_LIST_EMPTY) {
        system_save.save_chosen =
            count > 0 ? system_save.save_order.slots[0] : 0;
    }
}

#ifdef NGB_ARM64
bool save_list_shows(const WCHAR *name, const char *directory)
{
    int slot = save_name_number(name, MAX_GAMENAME) - 1;
    const char *shown = save_slots.entries[slot].directory;
    return !*shown || !strcmp(shown, directory);
}

// the next entries and summaries. nobody sees them before the last read
struct SaveListDraft {
    SaveList list;
    SaveSummary summaries[SAVE_SUMMARIES];
    int read;
};

// read the wanted saves into next, then show its entries and summaries
static bool save_list_draft_read(SaveListDraft *next,
                                 bool (*wanted)(const XGAME_FIND_DATA &find))
{
    auto take = [next](XGAME_FIND_DATA &find, SavedGame &data, int result) {
        save_list_entry_fill(&find, &next->list, &data, result,
                             next->summaries);
        next->read++;
    };
    if (!ngb::read_games(wanted, take)) {
        return false;
    }
    memcpy(save_slots.entries, next->list.entries, sizeof(save_slots.entries));
    memcpy(save_summaries, next->summaries, sizeof(save_summaries));
    return true;
}

bool save_list_update_rows(void)
{
    std::unique_ptr<SaveListDraft> next(new SaveListDraft());
    next->list = save_slots;
    memcpy(next->summaries, save_summaries, sizeof(save_summaries));
    return save_list_draft_read(next.get(), [](const XGAME_FIND_DATA &find) {
        return !save_list_shows(find.szSaveGameName, find.szSaveGameDirectory);
    });
}

bool save_list_rebuild(void)
{
    std::unique_ptr<SaveListDraft> next(new SaveListDraft());
    for (int i = 0; i < SAVE_SLOTS; i++) {
        next->list.entries[i].result = SAVE_LIST_EMPTY;
        save_summary_reset(&next->summaries[i]);
    }
    if (!save_list_draft_read(next.get(),
                              [](const XGAME_FIND_DATA &) { return true; })) {
        return false;
    }
    save_order_update(&save_slots, next->read);
    return true;
}
#endif

unsigned long __stdcall save_list_read_thread(void *parameter)
{
    SaveList *list = (SaveList *)parameter;
    SaveSummary *summary = save_summaries;
    for (int i = 0; i < SAVE_SUMMARIES; i++, summary++) {
        save_summary_reset(summary);
    }
    XGAME_FIND_DATA find;
    int read = 0;
    void *search = XFindFirstSaveGame(SAVES_FIND_ROOT_TEXT, &find);
    if (search != INVALID_HANDLE_VALUE) {
        do {
            if (save_list_entry_read(sizeof(saved_game_copy), &find, list,
                                     &saved_game_copy)) {
                read++;
            }
        } while (XFindNextSaveGame(search, &find));
        XFindClose(search);
    }
    save_order_update(list, read);
    unlocks_from_other_title();
    return 0;
}

#define OTHER_TITLE_SAVES 10
// only two bytes affect unlocks here. their meaning in the other title
// is unknown
#define OTHER_UNLOCK_DIFFICULTY_2 0
#define OTHER_UNLOCK_DIFFICULTIES_2_AND_3 2
struct OtherTitleSavedGame {
    char unk_0[0x16808];
    char unlock_group; // other values grant nothing
    char unk_16809[0xc32];
    char unlock_eligible; // zero skips the whole save
    char unk_1743c[4];
};

void unlocks_from_other_title(void)
{
    AlternateTitleMount title(OTHER_TITLE_ROOT_TEXT, OTHER_TITLE_ID);
    if (!title.mounted) {
        return;
    }
    OtherTitleSavedGame *saved = (OtherTitleSavedGame *)&saved_game_copy;
    for (unsigned int i = 0; i < OTHER_TITLE_SAVES; i++) {
        if (save_read_other_title(SAVE_FILE_GAME, i, saved, sizeof(*saved), 0,
                                  0, 0) == SAVE_OK &&
            saved->unlock_eligible) {
            if (saved->unlock_group == OTHER_UNLOCK_DIFFICULTY_2) {
                unlock_set(UNLOCK_DIFFICULTIES + 2, 1, 0);
            } else if (saved->unlock_group ==
                       OTHER_UNLOCK_DIFFICULTIES_2_AND_3) {
                unlock_set(UNLOCK_DIFFICULTIES + 2, 1, 0);
                unlock_set(UNLOCK_DIFFICULTIES + 3, 1, 0);
            }
        }
    }
}
