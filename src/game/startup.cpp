#include <winbase.h>
#include <xbox.h>
#include "file/install.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/boot.h"
#include "game/chapter.h"
#include "game/difficulty.h"
#include "game/mode.h"
#include "game/mode_files.h"
#include "game/world.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "menu/backdrop.h"
#include "menu/boot_screens.h"
#include "menu/tween.h"
#include "render/xpr.h"
#include "save/save_list.h"
#include "save/saved_game.h"
#include "system/task.h"
#include "ui/image_bank.h"
#include "ui/screen.h"

#define STARTUP_PHASES 5
// run each phase once per step until PHASE_DONE
#define PHASE_START 0
#define PHASE_WAITING 1
#define PHASE_DONE 2

typedef void (*StartupPhase)(void);

void startup_rumble_start(void);
void startup_install_record_load(void);
void startup_load(void);
void startup_launch(void);
void startup_common_motions_load(void);

static inline unsigned char startup_leave(void)
{
    task_leave(1);
    if (startup_screen_loaded) {
        return startup_screen_step_draw();
    }
    return 0;
}

StartupPhase startup_phases[STARTUP_PHASES] = {
    startup_rumble_start, startup_install_record_load, startup_load,
    startup_launch,       startup_common_motions_load,
};

int startup_phase_state; // PHASE_ code

int startup_phase;

void startup_run(void)
{
    startup_screen_load();
    save_list_read_start(&save_slots);
    unsigned long code;
    do {
        startup_leave();
    } while (GetExitCodeThread(save_slots.thread, &code) &&
             code == STILL_ACTIVE);
    startup_phase = 0;
    startup_phase_state = PHASE_START;
    do {
        do {
            startup_leave();
            startup_phases[startup_phase]();
        } while (startup_phase_state < PHASE_DONE);
        startup_phase++;
        startup_phase_state = PHASE_START;
    } while (startup_phase < STARTUP_PHASES);
    if (!install_record_get(INSTALL_STARTUP_ARCHIVE)) {
        do {
            startup_leave();
        } while (install_startup_archive_step());
    }
    while (startup_leave() && !(pads[PAD_ANY].held & (PAD_START | PAD_A)))
        ;
}

#define JAPAN_NOTICE_FILE 0xd11
#define JAPAN_NOTICE_BANK (IMAGE_BANKS - 1)

void japan_notice_show(void)
{
    if (XGetGameRegion() != XC_GAME_REGION_JAPAN) {
        return;
    }
    if (launch_hand_over_apply() != LAUNCH_REQUEST_NONE) {
        return;
    }
    shared_files_release();
    load_queue_file(JAPAN_NOTICE_FILE,
                    (FileAddress)loaded_files[LOADED_SHARED_FILES].data,
                    (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data);
    while (load_queue_busy_inline()) {
        task_leave(1);
    }
    ImageBank *bank = &image_banks[JAPAN_NOTICE_BANK];
    PalettedTexture *textures = paletted_texture(bank->first_texture);
    if (textures) {
        int count;
        image_bank_load(bank,
                        (XPR_HEADER *)loaded_files[LOADED_SHARED_FILES].data,
                        textures, &count, bank->texture_count);
    }
    region_notice_fade_state = BOOT_FADE_IN;
    screen_level = 1.0F;
    screen_steps_left = REGION_NOTICE_FADE_STEPS;
    while (region_notice_step_draw()) {
        task_leave(1);
    }
    image_bank_release(bank);
    load_queue_unload_file(JAPAN_NOTICE_FILE);
    shared_files_release();
}

void startup_rumble_start(void)
{
    task_start(RUMBLE_TASK, rumble_task);
    startup_phase_state = PHASE_DONE;
}

void startup_install_record_load(void)
{
    install_record_load();
    startup_phase_state = PHASE_DONE;
}

void startup_load(void)
{
    if (startup_phase_state == PHASE_START) {
        load_step_state = LOAD_STEP_START;
        load_step_current = 0;
        startup_phase_state = PHASE_WAITING;
    } else if (startup_phase_state == PHASE_WAITING) {
        if (load_step_run(0)) {
            startup_phase_state = PHASE_DONE;
        }
    }
}

void startup_launch(void)
{
    saved_game_reset(&saved_game);
    unsigned char launch = launch_hand_over_apply();
    // @hack spelling: handle LAUNCH_REQUEST_NONE separately instead of using
    // the default branch
    if (launch == LAUNCH_REQUEST_NONE) {
        game_mode = MODE_ATTRACT;
    } else if (launch == LAUNCH_REQUEST_NO_SLOT) {
        game_mode = MODE_TITLE_LAUNCH;
        progress_state_rise(&backdrop.progress.state);
    } else if (launch >= LAUNCH_REQUEST_SLOT &&
               launch < LAUNCH_REQUEST_SLOT + SAVE_SLOTS) {
        if (saved_game_load(launch - LAUNCH_REQUEST_SLOT)) {
            game_mode = MODE_PLAY;
        } else {
            saved_game_reset(&saved_game);
            restart_request = RESTART_KEEP_BEFORE;
        }
    } else {
        game_mode = MODE_ATTRACT;
    }
    startup_phase_state = PHASE_DONE;
}

void startup_common_motions_load(void)
{
    if (startup_phase_state == PHASE_START) {
        load_queue_file(COMMON_MOTIONS_FILE,
                        (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data,
                        (FileAddress)loaded_files[LOADED_PLAY_FILES].data);
        startup_phase_state = PHASE_WAITING;
    } else if (startup_phase_state == PHASE_WAITING) {
        if (!load_queue_busy_inline()) {
            startup_phase_state = PHASE_DONE;
        }
    }
}

// @hack link: translating the play mode in a helper instead of testing it
// directly keeps difficulty_for_loads out of line during loading
static inline int play_mode_kind(void)
{
    int kind = CHAPTER_SOURCE_DEFAULT;
    if (saved_game.play_mode == PLAY_MODE_CHAPTER_ROW) {
        kind = CHAPTER_SOURCE_ROW;
    } else if (saved_game.play_mode == PLAY_MODE_MISSION) {
        kind = CHAPTER_SOURCE_MISSION;
    }
    return kind;
}

int difficulty_for_loads(void)
{
    int row = saved_game.difficulty;
    if (game_mode_running == MODE_MISSION_PLAY) {
        int kind = play_mode_kind();
        row = DIFFICULTIES;
        if (kind == CHAPTER_SOURCE_ROW) {
            if (saved_game.chapter == CHAPTER_ROW_LIVE_STORY) {
                row = DIFFICULTIES + 1;
            }
        } else if (kind == CHAPTER_SOURCE_MISSION) {
            if (saved_game.chapter == CHAPTER_MAP_LIVE_STORY_01) {
                row = DIFFICULTIES + 1;
            }
        }
    }
    return row;
}
