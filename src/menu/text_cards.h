// the texts MENU_TAB_CARDS shows over its list: an item's description, a
// chapter's card and a title's card
#ifndef MENU_TEXT_CARDS_H
#define MENU_TEXT_CARDS_H

struct PageRequest;

// measure item id's description, as text_measure (ui/label.h) does
int description_measure(int *width, int *height, unsigned short id);

// the draws below take the key of their Japanese texts (ui/bank_slots.h), and
// show the texts once it is loaded. they draw dimmed while menu_page_focused
// (menu/pages.h) is clear. a dimmed draw that doesn't find its text leaves
// draw_list_color_scale at PAGE_UNFOCUSED_SCALE

// draw item id's description in its window, scrolled down by request's offset
// in pixels. an offset past either end shows that end. it returns 0
short description_draw(unsigned short id, const PageRequest *request);
// draw the chapter card over the banner for chapter_current. each call advances
// the second fade in cards_page_transition
void chapter_card_step_draw(unsigned short chapter);
// id selects a title in CARD_TITLES_GROUP (text/texts.h). title cards fade in
// like chapter cards. dim draws a faint title without the background band
void title_card_step_draw(unsigned short id, unsigned short dim);

#endif
