// the banner across the main menu's screens, and the title screen.
// menu_banner holds the state of both
#ifndef MENU_BANNER_H
#define MENU_BANNER_H

#include "menu/tween.h"

// the images of the banner
struct BannerImages {
    int middle;
    int back; // stretched across the screen behind the others
    int beside; // drawn on both sides of the middle
    int edge; // drawn at both edges, flipped on the left
    int inner_edge; // drawn just inside both edges, flipped on the left
};
// the images most screens use around their own middle one
#define BANNER_BACK_IMAGE 0x6d6
#define BANNER_BESIDE_IMAGE 0x6d5
#define BANNER_EDGE_IMAGE 0x6d8
#define BANNER_INNER_EDGE_IMAGE 0x6d7

// the modes of the title screen. it never changes mode by itself. to change
// it, set mode and clear steps
#define TITLE_SHOWN 0
// the middle image fades in over title_screen_enter_steps, and then the marks
// and the prompt over title_screen_rise_steps
#define TITLE_ENTERING 1
// the screen fades to white over title_screen_leave_steps. the marks then fade
// out over title_screen_fall_steps. last, the screen fades to black over
// title_screen_black_steps. screen tint 0 holds the black until it is stopped
// (screen/tint.h)
#define TITLE_LEAVING 2
#define TITLE_SCRIPT 3 // the sprite scripts run in its place
#define TITLE_OFF 4

// the title screen: a middle image, two marks, a pulsing prompt and a footer.
// the middle image is TITLE_MIDDLE_IMAGE, or another while the save last
// chosen is of difficulty 0
struct TitleScreen {
    unsigned int steps; // in the mode, from 0
    int mode; // a TITLE_ mode
    // set as a demo starts and cleared as the title shows. nothing reads it
    unsigned char demo_started;
    char pad_9[3];
    int kind; // what title_screen_script_start was given
    unsigned int script_steps; // the steps the scripts have run
    // the steps taken of the scripts' fade out, up to fade_steps. the fade
    // shows only while a scene plays
    unsigned int fade;
    unsigned int fade_steps;
};

struct MenuBanner {
    Progress progress; // the banner slides in as it rises
    BannerImages images;
    unsigned short inset; // pixels from the middle to images.beside
    char pad_2a[2];
    TitleScreen title;
};
extern MenuBanner menu_banner;

// the title's images, which the choice screen draws too
#define TITLE_MIDDLE_IMAGE 0xbd
#define TITLE_UPPER_MARK_IMAGE 0xbf
#define TITLE_LOWER_MARK_IMAGE 0xc0
#define TITLE_FOOTER_IMAGE 0xc4
#define TITLE_FOOTER_X 233
#define TITLE_FOOTER_Y 423
#define TITLE_PROMPT_IMAGE 0xc5
#define TITLE_PROMPT_OVERLAY_IMAGE 0xc6
// the bounds of the prompt's pulse, in 256ths
#define TITLE_PROMPT_PULSE_LOW 64
#define TITLE_PROMPT_PULSE_HIGH 230

extern unsigned int title_screen_enter_steps;
extern unsigned int title_screen_rise_steps;
extern unsigned int title_screen_leave_steps;
extern unsigned int title_screen_fall_steps;
extern unsigned int title_screen_black_steps;

// slide the banner in, with a copy of images. to slide it out, call
// progress_state_fall on its progress
void menu_banner_start(const BannerImages *images, unsigned short inset);
// take a step of the banner and draw it. it does nothing while a movie plays
void menu_banner_step_draw(void);

// put the title screen in TITLE_SCRIPT, with only kind's sprite script
// running. a kind outside 0 to 3 runs none
void title_screen_script_start(int kind);
// take a step of title and draw it, or do nothing in TITLE_OFF. while a scene
// plays it draws only the sprite scripts, over a black panel, and only until
// their fade ends
void title_screen_step_draw(TitleScreen *title);

#endif
