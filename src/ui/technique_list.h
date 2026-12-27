// the technique list, which the inventory opens over a weapon: its techniques
// in five lists, each with its button input once it is unlocked
#ifndef UI_TECHNIQUE_LIST_H
#define UI_TECHNIQUE_LIST_H

struct PageRequest;

// the PageRequest.state that opens the list
#define TECHNIQUE_LIST_OPENING 5
#define TECHNIQUE_ROWS_SHOWN 6
// the pixels of PageRequest.scroll that make a row
#define TECHNIQUE_SCROLL_ROW 35

// step the list's fade and draw item id's techniques from request's scroll.
// call it once a step. in Japanese, take TECHNIQUES_KEY first
// (ui/bank_slots.h): the rows' texts don't show until it is loaded.
//
// a request->state of TECHNIQUE_LIST_OPENING or TRANSITION_ENTER starts a fade
// in, and TRANSITION_LEAVE starts a fade out. it draws nothing for an item
// without techniques, and always returns 0
unsigned short technique_list_draw(struct PageRequest *request,
                                   unsigned short id);
// return how many rows technique_list_draw lays out for item id, the gaps
// between its lists included. it is 0 for an item without techniques
unsigned short technique_list_row_count(unsigned short id);

#endif
