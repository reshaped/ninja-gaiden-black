// menus and loading screens hold the last frame of play until the game resumes
#ifndef MAP_SUSPEND_H
#define MAP_SUSPEND_H

// menu images replace gameplay images while play is paused
#define MENU_IMAGES_BANK 5
#define MENU_IMAGES_FILE 0x649
#define RESUME_FADE_STEPS 20

extern unsigned char map_suspended; // nothing reads it
extern unsigned char load_cover_active; // 1 while the cover is on

// pause play and sound effects, lower music to 40%, hide the HUD and dim the
// last frame by half. the calling task waits for menu images to replace game
// images
void map_suspend_for_menu(void); // for a menu. it empties pending_slots
void map_suspend_for_save(void); // for the save screen
// for the launch of a title (stage_launch_start, menu/request.h)
void map_suspend_for_launch(void);
// reload gameplay images on the calling task. menus_out keeps play paused.
// nonzero fade_in dissolves back over RESUME_FADE_STEPS. zero holds the
// frame until screen_dissolve_return
void map_resume(int fade_in);

// hide the HUD and cover play with the last frame and loading mark. call
// load_cover_queue each step and load_cover_end once loading finishes
void load_cover_start(void);
// draw the cover for a step, and pause any copy to the utility drive
void load_cover_queue(void);
// restore the HUD only if a cover was active
void load_cover_end(void);

// restore reverb, lighting, fog and shade from the saved game
void play_effects_restore(void);

#endif
