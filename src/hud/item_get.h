// the item-get screen: an item's picture and name over a moving backdrop. a run
// of it shows an item that a map's script or the shop gives, or a reward for
// continuing. it waits for its files, rises, holds until a button is pressed,
// and falls
#ifndef HUD_ITEM_GET_H
#define HUD_ITEM_GET_H

// the states of each kind of run. a rise or a fall takes 16 steps
enum ItemGetState {
    ITEM_GET_OFF,
    ITEM_GET_SCRIPT_WAITING,
    ITEM_GET_SCRIPT_RISING,
    ITEM_GET_SCRIPT_HELD,
    ITEM_GET_SCRIPT_FALLING,
    ITEM_GET_SCRIPT_UNUSED, // nothing sets it
    ITEM_GET_SHOP_WAITING,
    ITEM_GET_SHOP_RISING,
    ITEM_GET_SHOP_HELD,
    ITEM_GET_SHOP_FALLING,
    ITEM_GET_SHOP_RELOADING, // waits for the shop's own images to load
    ITEM_GET_REWARD_WAITING,
    ITEM_GET_REWARD_RISING,
    ITEM_GET_REWARD_HELD,
    ITEM_GET_REWARD_FALLING,
    ITEM_GET_REWARD_UNUSED // nothing sets it
};

extern unsigned short item_get_state; // an ItemGetState
extern unsigned short item_get_id; // the item shown
extern int item_get_image; // its image, or -1
extern const char *item_get_name; // its name's text, or null
extern int item_get_font; // FONT_FULL_WIDTH in Japanese, else FONT_OTHER
extern float item_get_level; // how far the screen has risen, 0 to 1
extern unsigned short item_get_timer; // the steps left in a rise or a fall
extern unsigned short item_get_steps; // the steps since the state began

// the backdrop. the title card's curtain shares its strips and its rules, and
// the draws of both screens move its scrolls. a scroll moves a pixel at every
// other draw, but the strips move at each draw of the item-get screen. places
// and spacings are in pixels
#define ITEM_GET_STRIP_IMAGE 0x136
#define ITEM_GET_RULE_IMAGE 0x137
#define ITEM_GET_WIDE_SPACING 1024 // from one wide piece to the next
#define ITEM_GET_BAND_PIECE_SPACING 132 // from one band piece to the next
#define ITEM_GET_BAND_Y_MARGIN 119 // kept clear below the band's top
#define ITEM_GET_BORDER_WRAP 780 // how far the border rises past the top
extern unsigned int item_get_backdrop_draws; // 1 more at each draw
extern short item_get_strip_x;
extern short item_get_band_x;
extern short item_get_band_y; // another at random as item_get_band_x wraps
extern short item_get_wide_x;
extern short item_get_border_y; // the border's top

// return 1 if the script shows gameplay again after the pickup. ITEM_TL_MAP
// outside chapter 2 and every item listed in item_get_resume.cpp return 0,
// leaving the screen black and the HUD hidden
int item_get_shows_play(unsigned short id);

// start a pickup and stop screen tint 0. an active pickup or a missing image or
// name prevents the start, but the call still overwrites item_get_id,
// item_get_image and item_get_name

// the script's run hides the HUD, holds play's tasks and pauses the world. it
// closes the caption, the prompt, the main box and both message windows. the
// last frame stays behind the screen as it rises
void item_get_start_script(unsigned short id);
// a shop pickup temporarily replaces SHOP_SCREEN_BANK (menu/shop.h) with its
// own image bank. reload the shop bank before the pickup ends
void item_get_start_shop(unsigned short id);
// a reward replaces the end prompt bank with PLAY_IMAGES_BANK
// (ui/image_bank.h), plays the reward voice and frees the bank on exit
void item_get_start_reward(unsigned short id);

// advance the run a step. play resumes one step before the script's run ends
void item_get_step(void);
// draw the screen, and move the backdrop's scrolls. call it only while a run is
// on: at ITEM_GET_OFF it covers the screen with the last frame
void item_get_draw(void);
// advance and draw the reward sequence in place of item_get_step and
// item_get_draw. return 1 when complete or 0 while running. show only one line
// of text during the voice. afterward each call starts SCREEN_OPEN_SOUND
// (hud/hud.h) until the files load and the screen rises
int item_get_run(void);

#endif
