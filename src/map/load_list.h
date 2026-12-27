// stages, room placements and the player's inventory all contribute files to
// the same load_list
#ifndef MAP_LOAD_LIST_H
#define MAP_LOAD_LIST_H

struct MapPlacement;

#define WANTED_FILES 64

// a kind whose files a stage wants. they gather in wanted_files, each once,
// before load_list takes them
struct WantedFile {
    unsigned short kind;
    unsigned short stage; // the stage that wants them. nothing reads it
    unsigned char family; // UNIT_NO_FAMILY after the last entry
    unsigned char row; // of the kind's files (file/rows.h), or ROW_CHOSEN
};

extern WantedFile wanted_files[WANTED_FILES];

// empty wanted_files, and drop the rows kept_row_add kept
void wanted_files_clear(void);
// remember the first row per kind for wanted_file_rows_apply, up to
// WANTED_FILES distinct kinds
void kept_row_add(unsigned char family, unsigned short kind, unsigned char row);
// give each wanted file the row its kind keeps
void wanted_file_rows_apply(void);
// add the wanted files to load_list, but for what template_family_mask omits
void load_list_add_wanted(void);

// the file of a stage's model loads with a trailing block (file/list.h), for
// the stage's collision. it has STAGE_ROW_PIECE_BYTES for each of the stage's
// pieces, and for STAGE_ROW_ADDED_PIECES more
#define STAGE_ROW_PIECE_BYTES 0xc0
#define STAGE_ROW_ADDED_PIECES 0x180
// the bytes of stage's trailing block in the current map, or 0 when the map has
// no piece of the stage
int stage_row_trail(unsigned short stage);
// how many pieces of stage are in space, a MAP_SECTION_SPACE, which must not
// be null
unsigned short space_pieces_count(const unsigned int *space,
                                  unsigned short stage);
// stage_row_trail by a map's space, which must not be null
inline int stage_row_size_in_space(const unsigned int *space,
                                   unsigned short stage)
{
    int size = 0;
    unsigned short pieces = space_pieces_count(space, stage);
    if (pieces) {
        size = (pieces + STAGE_ROW_ADDED_PIECES) * STAGE_ROW_PIECE_BYTES;
    }
    return size;
}
// copy up to most distinct kept stages from space into kept. return the
// number written. space must be non-null
unsigned char space_kept_stages_collect(const unsigned int *space,
                                        unsigned short *kept,
                                        unsigned char most);

// these functions append to load_list unless they explicitly clear it.
// load_list_add_placements, load_list_add_kinds and load_list_add_linked also
// load child kinds from map/data.h and items assigned by character scripts,
// except ITEM_EX_SYURI

// add the stage files and the files for unit kinds in its placements. include
// kinds paired directly with the stage in the map file without following their
// links. space and placements must point to sections of the current map_file. a
// nonzero reserve sets load_list.room. event_offsets is unused.
//
// skip the first placement (the map start) and families excluded by
// template_family_mask. see MapPlacement for the misread chapter word
void load_list_add_placements(const unsigned int *space, unsigned short stage,
                              int reserve, const unsigned int *placements,
                              const unsigned int *event_offsets);
// add the files of the kinds of list, a MAP_SECTION_FAMILIES, for stage: a
// family, a kind and a row each, which UNIT_NO_FAMILY ends. the families
// template_family_mask leaves out are passed over. a null list adds nothing
void load_list_add_kinds(const unsigned int *list, unsigned short stage);
// add the file of the player's motions with item, if there is one
void load_list_add_item_motion(unsigned short item);
// add the files of item, and of the items it carries (item_list_first_two)
void load_list_add_item(unsigned short item);
// add a kind's files. the items its script gives it bring no children here
void load_list_add_linked(unsigned char family, unsigned short kind);

// queue files for occupied player slots 0, 1, 2 and 7. items holds one id per
// slot. each reload clears load_list and uses the slot's file range
// (file/loaded.h), leaving the last item's files in load_list
void player_item_files_reload(unsigned short *items);
// empty load_list, fill it with stage's files as load_list_add_placements
// does, and queue it for map. the kinds of list, a MAP_SECTION_FAMILIES, are
// added only when space keeps no stage loaded
void stage_files_queue(unsigned short map, unsigned short stage, int reserve,
                       const unsigned int *space,
                       const unsigned int *placements,
                       const unsigned int *event_offsets,
                       const unsigned int *list);
// the same, but always with the kinds of list, and with the files' blocks
// bound to map (file/block.h)
void stage_files_queue_bound(unsigned short map, unsigned short stage,
                             int reserve, const unsigned int *space,
                             const unsigned int *placements,
                             const unsigned int *event_offsets,
                             const unsigned int *list);
// on a task, load the kinds from the first placement, the player's slot
// items and ITEM_HAND. clear unpinned row choices. after loading, load_list
// contains only the files for ITEM_HAND
//
// saved items take priority. otherwise use the kind script from start,
// then apply overrides from words (MAP_SECTION_START). if words is null,
// start must supply the override commands. slot indices must be below
// CHARACTER_SLOTS
void player_files_load(MapPlacement *start, unsigned int *words);

#endif
