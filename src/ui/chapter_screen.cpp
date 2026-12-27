// the chapter screen's globals, and chapter_screen_clear

#include "menu/mission_end.h"
#include "ui/chapter_screen.h"
#include "ui/results.h"
#include "ui/screen.h"

unsigned int chapter_screen_wait;
short chapter_screen_scroll_far;
int chapter_screen_unattended;
int chapter_screen_prompt_step;
short chapter_screen_scroll_near;
unsigned int chapter_screen_state;

void chapter_screen_clear(void)
{
    chapter_screen_state = CHAPTER_SCREEN_IDLE;
    chapter_screen_wait = 0;
    screen_steps = 0;
    screen_steps_left = 0;
    screen_level = 0.0F;
    chapter_screen_prompt_step = 0;
    chapter_banner_shown = 1;
    chapter_screen_unattended = 0;
    chapter_screen_scroll_near = 0;
    chapter_screen_scroll_far = 0;
    mission_title_steps = 0;
}
