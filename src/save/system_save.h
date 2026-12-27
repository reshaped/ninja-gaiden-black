// all save slots share one file for settings, unlocks, mission progress,
// ranking scores and viewing history
#ifndef SAVE_SYSTEM_SAVE_H
#define SAVE_SYSTEM_SAVE_H
#include "game/difficulty.h"

#define SYSTEM_SAVE_VERSION 0x20030730

// maximum number of saved games on the hard disk
#define SAVE_SLOTS 30

// each button or two-button combination indexes one action in button_actions
#define A_SLOT 0
#define B_SLOT 1
#define X_SLOT 2
#define Y_SLOT 3
#define BLACK_SLOT 4
#define WHITE_SLOT 5
#define LEFT_TRIGGER_SLOT 6
#define RIGHT_TRIGGER_SLOT 7
#define A_X_SLOT 8
#define B_Y_SLOT 9
#define BUTTON_SLOTS 10

// settings are single bytes except for SETTING_BUTTON_SLOTS + n, which
// selects button_actions[n]
#define SETTING_SUBTITLES 0
#define SETTING_LANGUAGE 1 // game/boot.h's language. its byte is unused
#define SETTING_VIBRATION 2
#define SETTING_MUSIC_LEVEL 3
#define SETTING_EFFECTS_LEVEL 4
#define SETTING_STREAM_SOUND_LEVEL 5
#define SETTING_6 6 // reset with the buttons. only the range check reads it
#define SETTING_BUTTON_SLOTS 7
#define SETTING_FIRST_PERSON_TILT_INVERTED 17
#define SETTING_GAMMA 18
#define SETTING_BRIGHTNESS 19
#define SETTING_CONTRAST 20
#define SETTING_FULL_WIDTH 21
#define SETTING_UNDERWATER_STICK_INVERTED 22
#define SETTING_EMBLEM 23
#define SETTING_VOICE_LANGUAGE 24
#define SETTINGS 25

struct SettingRange {
    unsigned char low;
    unsigned char high;
    unsigned char initial;
};

// the emblems a player may show beside a score on a ranking board
#define EMBLEMS 27

// add the player set or difficulty index to its base. player set 0 and
// difficulty 1 always pass the unlock test. difficulty 0 always fails it
#define UNLOCK_PLAYER_SETS 0
#define UNLOCK_DIFFICULTIES 5
#define UNLOCK_MISSIONS 10
#define UNLOCK_TITLE_LAUNCH 11 // to launch another title
#define UNLOCK_VIEWER 12
#define UNLOCK_CODE_GAME_1 13 // one hour of total play opens the second game
#define UNLOCKS 14
// set in an unlock's byte from unlock_set until unlock_clear_new
#define UNLOCK_NEW 0x80

#define MISSIONS 100
// a mission's flags
#define MISSION_OPEN 0x1
#define MISSION_CLEARED 0x2

// one story board per difficulty, followed by the missions board
#define RANKING_BOARD_MISSIONS DIFFICULTIES
#define RANKING_BOARDS (DIFFICULTIES + 1)

// the order the save list shows its slots in
struct SaveOrder {
    unsigned char count; // the slots in use
    unsigned char slots[SAVE_SLOTS]; // every slot once, those in use first
};

// the entries of unk_1eb and of unk_1f8
#define UNK_1EB_ENTRIES 13

typedef struct SystemSave {
    unsigned int play_time; // in milliseconds, as play_time_total gives it
    // the play_time of each slot's saved game, in steps
    unsigned int slot_play_times[SAVE_SLOTS];
    int version; // SYSTEM_SAVE_VERSION
    // one past the furthest story_chapter cleared
    unsigned int story_reached;
    unsigned char subtitles;
    unsigned char language_setting;
    unsigned char vibration; // 0 keeps every motor still
    unsigned char music_level;
    unsigned char effects_level;
    unsigned char stream_sound_level;
    unsigned char setting_6;
    unsigned char first_person_tilt_inverted;
    unsigned char gamma_setting;
    unsigned char brightness_setting;
    unsigned char contrast_setting;
    unsigned char full_width; // 1 for a screen_width_scale of 1, 0 for 0.75
    unsigned char underwater_stick_inverted;
    // below EMBLEMS, or none. without one the online screen stays offline
    unsigned char emblem;
    char unk_92;
    // LANGUAGE_JAPANESE or LANGUAGE_ENGLISH (game/boot.h)
    unsigned char voice_language;
    char unk_94[2];
    char viewer_unlocked;
    char title_launch_unlocked;
    // code_menu_open also offers game 1 through ITEM_USE_CODE_GAME_1
    char code_game_1_unlocked;
    // 1 for the code menu to offer code game 2. nothing sets it
    char code_game_2_offered;
    // the unused choice menu checks these to offer player sets 2 and 3.
    // neither flag is set
    unsigned char player_set_2_offered;
    unsigned char player_set_3_offered;
    char player_sets_unlocked[4]; // player sets 1 to 4
    int button_actions[BUTTON_SLOTS];
    // nothing sets it, and only system_save_is_valid reads it
    int unk_c8[BUTTON_SLOTS];
    // 1 to offer difficulty 3 even with story_reached 0. nothing sets it
    char difficulty_3_offered;
    char difficulties_unlocked[4]; // difficulties 0, 2, 3 and 4
    // the sizes of scenes_seen and movies_seen. nothing reads them
    unsigned char scenes_seen_size;
    unsigned char movies_seen_size;
    // by scene_current, 1 for a scene the player can skip
    unsigned char scenes_seen[158];
    // by movie_playing_index, 1 for a movie the player can cut short
    unsigned char movies_seen[48];
    unsigned char unk_1c5; // only ever 0. nothing reads it
    struct SaveOrder save_order;
    unsigned char save_chosen; // the slot of the save last chosen
    // failed attempts counted by easier_play_offer toward difficulty 0
    unsigned char easier_play_ends;
    // 1 once difficulty 0 has been played, which opens its ranking board
    unsigned char difficulty_0_played;
    unsigned char launch_settings[2]; // the title launch panel's two rows
    char missions_unlocked;
    // both only ever 0. nothing reads unk_1eb. only WATCHED_SYSTEM_UNK_1F8's
    // sum (save/watched_totals.h) reads unk_1f8
    unsigned char unk_1eb[UNK_1EB_ENTRIES];
    int unk_1f8[UNK_1EB_ENTRIES];
    unsigned char missions[MISSIONS]; // MISSION_ flags
    unsigned char mission_difficulty_next[MISSIONS]; // 1 to DIFFICULTY_TOP
    unsigned char mission_difficulty_best[MISSIONS]; // the highest cleared
    int mission_best_scores[MISSIONS];
    // 0 while the board's score waits to be posted
    unsigned char board_posted[RANKING_BOARDS];
    int board_scores[RANKING_BOARDS];
} SystemSave;

#ifdef __cplusplus
extern "C" {
#endif
extern struct SystemSave system_save;
extern int voice_language_kept; // nothing reads it
#ifdef __cplusplus
}
#endif
extern struct SettingRange setting_ranges[SETTINGS];

// the sound's levels, as the settings last gave them
extern int music_level;
// sound level for the common bank. effects_level controls the other banks
// (sound/play.h)
extern int common_bank_level;
extern int stream_sound_level;
// the share of the screen's width that a MOVIE_DISPLAY_SCALED movie takes on
// a widescreen display: 0.75, or 1 with full_width set. by a shipped bug, the
// options' reset of full_width doesn't change it until settings_apply
extern float screen_width_scale;
// the milliseconds played before the console started
extern unsigned int play_time_base;

// the sound's settings are SETTING_MUSIC_LEVEL to SETTING_STREAM_SOUND_LEVEL,
// and the picture's SETTING_GAMMA to SETTING_CONTRAST

// make save new, and apply its settings. nothing is earned, played or seen in
// it, and only the first missions are open. save_order and save_chosen are
// left as they are
void system_save_reset(SystemSave *save);
// reset the subtitles and the emblem. the voices, the texts and the disc error
// become Japanese on a console set to Japanese, and English on any other
void settings_reset_language(SystemSave *save);
// reset the sound's settings and apply them, but not to common_bank_level
void settings_reset_sound(SystemSave *save);
// reset SETTING_6 and the button slots' actions
void settings_reset_buttons(SystemSave *save);
// reset the picture's settings, without applying them
void settings_reset_picture(SystemSave *save);
// accept any non-null save with SYSTEM_SAVE_VERSION. individual settings are
// unchecked
int system_save_is_valid(SystemSave *save);
// apply the audio and video settings and full_width
void settings_apply(SystemSave *save);
void settings_reset_sound_and_apply(SystemSave *save);
// apply the same settings using default audio levels. leave the stored audio
// settings unchanged
void settings_apply_default_sound(SystemSave *save);
// return whether the saved sound settings differ from the active volume levels
int settings_sound_changed(SystemSave *save);
// clear play_time_base, which game_boot then takes from the system save, and
// play the sound at its settings' initial levels
void play_time_and_sound_reset(void);
// total play time including play_time_base, in milliseconds at whole-second
// precision. the maximum is 1000 hours, 59 minutes and 58 seconds
unsigned int play_time_total(void);
// bring system_save's play_time up to date, and write it. it does nothing while
// system_save_unread is set. a failed write is not reported
void system_save_write(void);
// keep saved_game's play_time in slot_play_times, if player_kept is set
void slot_play_time_set(int slot);

int unlock_is_on(int unlock);
// whether unlock is new: on, and not yet cleared by unlock_clear_new
int unlock_is_new(int unlock);
// turn unlock on, as new, or off. it does nothing to an unlock already in that
// state. turning UNLOCK_MISSIONS on opens the first missions. the system save
// is then written, unless write is 0
void unlock_set(int unlock, int on, int write);
void unlock_clear_new(int unlock);
// whether unlock is off and the chapter or mission just cleared earns it
int unlock_earned(int unlock);

// in PLAY_MODE_STORY, keep the furthest chapter and the score for the
// difficulty's board, and turn on the unlocks earned. in any play mode, run
// play_time_keep, and write the system save
void progress_chapter_cleared(void);
// write the system save in every mode. in PLAY_MODE_MISSION, saved_game.chapter
// must be below MISSIONS. mark it cleared, grant unlocks and record the best
// score, difficulties and missions board score
void progress_mission_cleared(void);
int mission_best_scores_sum(void);
// the difficulty mission is played at next, from 1 to DIFFICULTY_TOP
unsigned char mission_difficulty_next(int mission);

#ifdef __cplusplus
// it returns -1 for a mission of MISSIONS or more
inline int mission_best_score(int mission)
{
    int score = -1;
    if (mission < MISSIONS) {
        score = system_save.mission_best_scores[mission];
    }
    return score;
}
#endif

#endif
