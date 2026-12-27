#ifndef GAME_SCREENS_H
#define GAME_SCREENS_H

#define SCREENS_TASK 13

// initialize fonts and buffers, then update and queue the HUD, menus, text and
// notices once per step. never returns
void screens_task(void);
// close all screens, clear pad_missing and choose a menu font for the language
void screens_reset(void);
// suspend all tasks and display only NOTICE_FATAL. never returns
void notice_fatal_show(void);

#endif
