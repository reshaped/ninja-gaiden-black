// the options, for MENU_REQUEST_OPTIONS and MENU_REQUEST_OPTIONS_EMBLEM. a top
// page opens the pages of settings, and two of those open a page of their
// own
#ifndef MENU_OPTIONS_H
#define MENU_OPTIONS_H

#include "menu/band.h"
#include "menu/message_bar.h"
#include "menu/transition.h"
#include "save/system_save.h"

struct MenuLevel;
struct Sprite;

// the pages edit these copies of system_save and language. the menu request
// writes them back as it finishes
extern SystemSave options_edited;
extern unsigned int options_language;

// the MenuPage.key of the page that TOP_LANGUAGE_ROW opens
#define OPTIONS_PAGE_LANGUAGE 1

// the rows of the top page that open a page
#define TOP_LANGUAGE_ROW 0
#define TOP_SOUND_ROW 1
#define TOP_CONTROLS_ROW 2
#define TOP_SCREEN_ROW 3
#define TOP_TEXT_ROW 4
#define TOP_ROWS 6

// settings rows by page. the remaining rows reset or leave the page
#define PLAY_TIME_ROW 0 // the cursor never stands on it
#define LANGUAGE_ROW 1
#define VOICE_ROW 2
#define SUBTITLES_ROW 3
#define EMBLEM_ROW 4
#ifdef NGB_ARM64
#define FLASH_STEP_ROW 5
#define LANGUAGE_PAGE_ROWS 8
#else
#define LANGUAGE_PAGE_ROWS 7
#endif

#define MUSIC_LEVEL_ROW 0
#define EFFECTS_LEVEL_ROW 1
#define STREAM_LEVEL_ROW 2
#define MUSIC_ROW 3 // picks a music, which a confirm plays
#define SOUND_PAGE_ROWS 6

#define CONTROLLER_PAGE_ROW 0 // opens the controller's page
#define VIBRATION_ROW 1
#define TILT_ROW 2 // reverses the tilt of the first person view
#define UNDERWATER_STICK_ROW 3
#define CONTROLS_PAGE_ROWS 6

#define GAUGES_PAGE_ROW 0 // opens the gauges' page
#define FULL_WIDTH_ROW 1 // only on a widescreen
#define WIDE_SCREEN_PAGE_ROWS 4
#define NARROW_SCREEN_PAGE_ROWS 2

#define GAMMA_ROW 0
#define BRIGHTNESS_ROW 1
#define CONTRAST_ROW 2
#define GAUGES_ROWS 5

// the controller page has a row for each button slot. a last one resets them
#define X_ROW 0
#define Y_ROW 1
#define B_ROW 2
#define A_ROW 3
#define B_Y_ROW 4
#define A_X_ROW 5
#define LEFT_TRIGGER_ROW 6
#define RIGHT_TRIGGER_ROW 7
#define BLACK_ROW 8
#define WHITE_ROW 9
#define CONTROLLER_ROWS (BUTTON_SLOTS + 1)

#define BUTTON_ACTIONS 11 // the actions a slot may hold, from 0

// the pages' handlers, each a MenuHandler. only the top one ends the request
int options_top_handler(MenuLevel *level);
int options_language_handler(MenuLevel *level);
int options_sound_handler(MenuLevel *level);
int options_controls_handler(MenuLevel *level);
int options_screen_page_handler(MenuLevel *level);
// back is refused, with a message, until each action from PAD_ACTION_NINPO to
// PAD_ACTION_CAMERA (game/pads.h) has a button
int options_controller_handler(MenuLevel *level);
int options_gauges_handler(MenuLevel *level);
int options_banner_handler(MenuLevel *level);
int options_text_handler(MenuLevel *level);

// put the screen's moves, help, hints and message back to how the options open,
// and take the options' key into key slot 0 or 1
void options_transitions_reset(void);

// start the move request asks for, if the part has it, and take a step of
// transition. each returns 1 while the move has steps left, and 0 otherwise.
// options_page_transition_step returns 0 all through a TRANSITION_LEAVE
int options_page_transition_step(Transition *transition,
                                 const PageRequest *request);
int options_controller_transition_step(Transition *transition,
                                       const PageRequest *request);
int options_gauges_transition_step(Transition *transition,
                                   const PageRequest *request);
// transition's drop is how far the caption stands below its place, in pixels.
// the caption stays down after a TRANSITION_LEAVE
int options_caption_transition_step(Transition *transition,
                                    const PromptRequest *request);

// a page's rows slide one after another: each starts OPTIONS_ROW_STAGGER steps
// after the row above, and takes OPTIONS_ROW_SLIDE_STEPS
#define OPTIONS_ROW_STAGGER 2
#define OPTIONS_ROW_SLIDE_STEPS 10
// set offset and fade for row index of the controller's or the gauges' page:
// how far right of its place it stands, in pixels, and its alpha, 0 to 1
void options_row_slide(Transition *transition, short *offset, float *fade,
                       unsigned int index);

// a row's state in PageRequest.states, which only the top page's draw reads
#define ROW_PLAIN 2
#define ROW_PICKED 3 // its page is open

// step a part's transition and draw it. each returns as the steps above do
int options_header_step_draw(const PageRequest *request);
int options_top_rows_step_draw(const PageRequest *request);
int options_language_step_draw(const PageRequest *request);
int options_sound_step_draw(const PageRequest *request);
int options_controls_step_draw(const PageRequest *request);
int options_screen_page_step_draw(const PageRequest *request);
int options_controller_step_draw(const PageRequest *request);
int options_gauges_step_draw(const PageRequest *request);
int options_text_step_draw(const PageRequest *request);
// the banner never moves. it returns 0, and reads nothing of request
int options_banner_draw(const PageRequest *request);
// take a step of the caption's transition, and draw the caption with its hint
// and a text. it returns as the steps above do.
//
// request's message is a text id, which shows for MESSAGE_BAR_SHOW_STEPS once
// asked for. for a message of 0 the caption shows the help of the row under the
// cursor, and writes the help's id over the 0
int options_caption_step_draw(PromptRequest *request);

// the font of the options' rows, hints and gauges, in every language
#define OPTIONS_FONT 2

#define OPTIONS_GAUGE_IMAGE 0x25d
// queue a gauge at base, with base's alpha: a bar filled to value's place
// between low and high, and the three numbers. format prints each number, and
// takes one double. the bar goes an order below base's, and the numbers an
// order above. scale takes the place of base's scale_x.
//
// base must be unturned and anchored at its top left, and low and high must
// differ. the numbers at the ends are drawn in label_color, which is left
// white
void options_gauge_draw(const Sprite *base, float low, float high, float value,
                        const char *format, float scale);

extern Transition options_page_transition;
extern Transition options_controller_transition;
extern Transition options_gauges_transition;
extern Transition options_caption_transition;
extern MessageBar options_caption_message;

// options_hint_shown enables the hint. options_hint_pick selects
// PICK_PROMPT_TEXT_ID or, when clear, NO_PICK_PROMPT_TEXT_ID.
// options_hint_stream_level overrides both with the stream volume hint
extern int options_hint_shown;
extern int options_hint_pick;
extern int options_hint_stream_level;

extern float options_slide_distance; // how far a page slides, in pixels
// set for the rows to slide. while it is clear they stay in place
extern short options_slide_on;
// the TEXT_ language of the options' texts, by options_language
extern unsigned char options_text_language;
// a count of steps, by which the cursor's marks pulse
extern int options_pulse_steps;

// the options' own kinds of move. the pages of settings slide on the PAGE_
// kinds. the pages those open, the controller's and the gauges', slide on the
// INNER_ kinds
#define OPTIONS_TRANSITION_INNER_OPEN 0x14
#define OPTIONS_TRANSITION_INNER_CLOSE 0x15
#define OPTIONS_TRANSITION_PAGE_OPEN 0x16
#define OPTIONS_TRANSITION_PAGE_CLOSE 0x17

// the move the handlers ask their draws for, or 0 for none. each OPTIONS_ASK_
// asks for the OPTIONS_TRANSITION_ of its name
extern int options_transition_ask;
#define OPTIONS_ASK_PAGE_OPEN 1
#define OPTIONS_ASK_PAGE_CLOSE 0x81
#define OPTIONS_ASK_INNER_OPEN 2
#define OPTIONS_ASK_INNER_CLOSE 0x82

// the caption's help goes by the page drawn last, an OPTIONS_HELP_, and by the
// rows under the cursor
#define OPTIONS_HELP_TOP 0
#define OPTIONS_HELP_SETTINGS 1
#define OPTIONS_HELP_INNER 2 // the controller's page, the banner or gauges
extern unsigned short options_help_mode;
extern unsigned short options_help_page; // the top page's row
// the settings page's row. it stays while a page that the row opened is up
extern unsigned short options_help_index;

// the help shows only while both of these are set
extern int options_page_still; // clear while a page of settings slides
extern int options_caption_free; // clear while a message shows

// the top page clears both text page values when no settings page is open
extern short options_text_scroll; // how far down the text is, in pixels
extern int options_text_steps; // steps on screen, or 0 in Japanese

#endif
