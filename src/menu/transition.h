// the moves of a screen's parts, and the request a page hands it each step
#ifndef MENU_TRANSITION_H
#define MENU_TRANSITION_H

// the moves that screens share. 0 is for none. each screen adds its own
#define TRANSITION_ENTER 2
#define TRANSITION_LEAVE 3
// MENU_TAB_MAPS opens its map, and closes it. the tabs, band, backdrop and list
// move out for the map, and the map's caption moves in
#define TRANSITION_MAP_OPEN 11
#define TRANSITION_MAP_CLOSE 12

#define TRANSITION_STEPS 20 // of a move
// TRANSITION_FRACTION is the share of a move that elapsed steps make, 0 to 1.
// TRANSITION_PROGRESS is the share of its move that t has made
#define TRANSITION_FRACTION(elapsed)                                           \
    ((float)(elapsed) * (1.0F / TRANSITION_STEPS))
#define TRANSITION_PROGRESS(t)                                                 \
    TRANSITION_FRACTION(TRANSITION_STEPS - (t)->remaining)

// the move of one part of a screen, which the screen's step takes. screens read
// the fields differently, and these are the readings most of them share
struct Transition {
    char pad_0[4];
    unsigned int remaining; // the steps left of the move
    int steps; // the steps taken, where the screen counts them
    float fade; // 0 to 1
    float progress; // how far the move has come, 0 to 1
    float fade_other; // 0 to 1, as a rule 1 - fade
    short offset; // across, in pixels
    short drop; // down, in pixels
    unsigned short kind; // the kind of the move, or 0
    short unk_1e; // always 0
    // the steps left until the part takes pictures or starts its second fade
    short wait;
    short busy_steps; // the steps left for which the screen's step returns 1
    short second_fade_steps; // the steps left of the second fade
    short second_fade_on; // set while it runs
};

// the length of a list page's or the options' second fade, which starts once
// wait runs out. the text cards of MENU_TAB_CARDS fade in by it
#define PAGE_SECOND_FADE_STEPS 18

// stop transition: every field is 0 but fade_other, which is 1
void transition_stop(Transition *transition);

inline void transition_stop_inline(Transition *transition)
{
    transition->remaining = 0;
    transition->steps = 0;
    transition->fade = 0.0F;
    transition->progress = 0.0F;
    transition->fade_other = 1.0F;
    transition->offset = 0;
    transition->drop = 0;
    transition->kind = 0;
    transition->unk_1e = 0;
    transition->wait = 0;
    transition->busy_steps = 0;
    transition->second_fade_steps = 0;
    transition->second_fade_on = 0;
}

// transition_stop, but steps, progress and the fields after unk_1e are kept
inline void transition_stop_move(Transition *transition)
{
    transition->remaining = 0;
    transition->fade = 0.0F;
    transition->fade_other = 1.0F;
    transition->offset = 0;
    transition->drop = 0;
    transition->kind = 0;
    transition->unk_1e = 0;
}

// the kinds of a tab or a row, PageRequest.kinds
#define ROW_KIND_PLAIN 2
// the tab whose page has the cursor, or the row whose description is open
#define ROW_KIND_FOCUSED 3
#define ROW_KIND_TECHNIQUES_OPEN 4 // the row's technique list is open
// a word of the map that MENU_REQUEST_MAP_ITEM opens from play. kinds then has
// an entry for each of the map's words, not for each row
#define ROW_KIND_MAP_FROM_STAGE 5

// where a page's cursor stands, PageRequest.mode
#define PAGE_CURSOR_ON_TABS 1
#define PAGE_CURSOR_IN_LIST 2

// how a list's cursor moved, PageRequest.moved
#define PAGE_MOVED_NEXT 1
#define PAGE_MOVED_PREVIOUS 2

// the page handler supplies the list and cursor position each step. the
// inventory fills most fields. other screens can leave unread fields unset
struct PageRequest {
    union {
        unsigned char *kinds; // each row's kind, in the inventory's lists
        const char *states; // each row's state, in the options
    };
    unsigned char *levels; // each row's level. no draw reads it
    // in the usable list, how many of each row's item are held. in the others,
    // INVENTORY_FLAG_HELD or 0. no draw reads it
    unsigned char *held;
    union {
        // ids for the rows. each is an item id or one the page defines, such as
        // for the words of a shown map. the sound page in options passes only
        // one, the music id
        unsigned short *ids;
        unsigned char *marks; // each row's mark, in the save list
    };
    union {
        unsigned int index; // the row under the cursor
        // index as a short, for the movie viewer and the options
        short caption_index;
        // the technique list's scroll, in pixels, 35 a row
        unsigned int scroll;
    };
    unsigned int index_before; // the row before
    unsigned int count; // the rows of the list
    unsigned int first; // the first row shown
    float offset; // a description's scroll down, in pixels
    // the rows shown at once, or the save list's length
    unsigned short items;
    unsigned short mode; // a PAGE_CURSOR_
    unsigned short choice; // the page or list
    unsigned short page; // the movie viewer's page
    // @hack type: short pad_2c spans 2 unused bytes that char pad_2c[2] can
    // also describe
    unsigned short pad_2c;
    unsigned short state; // the kind of move to start, or 0
    // the choice that the map page gives its item view. no handler sets it
    unsigned short view_choice;
    // a PAGE_MOVED_, or on the map a bit for each way held. no draw reads it
    unsigned short moved;
};

#endif
