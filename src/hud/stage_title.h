// the title card: a logo and the title that saved_game.card_title picks, over
// a curtain. a map's script asks for it by MAP_REQUEST_TITLE (map/request.h),
// and a press of a button closes it
#ifndef HUD_STAGE_TITLE_H
#define HUD_STAGE_TITLE_H

// an opening takes 16 steps, and a closing 17
enum TitleCardState {
    TITLE_CARD_OFF,
    TITLE_CARD_WAITING, // until its files have loaded
    TITLE_CARD_OPENING,
    TITLE_CARD_HELD = 5, // until a button is pressed
    TITLE_CARD_CLOSING,
    TITLE_CARD_HIDDEN // draws nothing. nothing sets it
};

extern unsigned short title_card_state; // a TitleCardState

// start the card, unless one is on or its logo or its title is missing. it
// hides the HUD, holds play's tasks and pauses the world. it closes the
// caption, the prompt and the main box
void title_card_start(void);
// advance the card by a step. the title's voice (menu/stage_voice.h) starts as
// the card opens. one step before the card has closed, play resumes and the
// voice fades. once closed, the card shows the HUD and requests the map's key.
// at difficulty 0 a title of dark_card_titles (stage_title.cpp) leaves the HUD
// hidden, and requests no key
void title_card_step(void);
// draw the card, and move the scrolls of hud/item_get.h's backdrop. call it
// only while the card is on: at TITLE_CARD_OFF it covers the screen with the
// last frame
void title_card_draw(void);

#endif
