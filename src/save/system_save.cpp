// the system save's settings, unlocks, missions' progress and time played

#include <d3d8.h>
#include <winbase.h>
#include "game/boot.h"
#include "game/difficulty.h"
#include "game/world.h"
#include "menu/mission_select.h"
#include "render/graphics.h"
#include "save/save_file.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "save/watched_totals.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "system/disc_error.h"
#include "system/main.h"
#include "save/system_save/text.inc"
#include "save/system_save/values.inc"

#define MILLISECONDS_PER_SECOND 1000U
#define MILLISECONDS_PER_MINUTE (60 * MILLISECONDS_PER_SECOND)
#define MILLISECONDS_PER_HOUR (60 * MILLISECONDS_PER_MINUTE)
#define PLAY_TIME_HOURS_MOST 999
#define MISSION_TIERS 9

// each clear threshold unlocks a longer prefix of mission_grid
struct MissionTier {
    unsigned char cleared;
    unsigned char opened;
};
struct SplitTime {
    unsigned short hours;
    unsigned short minutes;
    unsigned short seconds;
};

void progress_reset(SystemSave *save);
static inline void progress_missions_clear(SystemSave *save)
{
    for (int i = 0; i < UNK_1EB_ENTRIES; i++) {
        save->unk_1eb[i] = 0;
        save->unk_1f8[i] = 0;
    }
    for (int i = 0; i < MISSIONS; i++) {
        save->missions[i] = 0;
        save->mission_best_scores[i] = 0;
        save->mission_difficulty_next[i] = 1;
        save->mission_difficulty_best[i] = 0;
    }
}
static inline void split_time_from_ms(unsigned int ms, SplitTime *time)
{
    unsigned int left = ms;
    time->hours = left / MILLISECONDS_PER_HOUR;
    left -= time->hours * MILLISECONDS_PER_HOUR;
    time->minutes = left / MILLISECONDS_PER_MINUTE;
    left -= time->minutes * MILLISECONDS_PER_MINUTE;
    time->seconds = left / MILLISECONDS_PER_SECOND;
}
static inline void settings_sound_apply(SystemSave *save)
{
    music_level = save->music_level;
    tracks_refresh_volumes(save->music_level);
    common_bank_level = effects_level = save->effects_level;
    track_volume = music_level;
    stream_sound_level = save->stream_sound_level;
    stream_sounds_set_volume(save->stream_sound_level);
}
static inline void settings_initial_sound_apply(void)
{
    music_level = setting_ranges[SETTING_MUSIC_LEVEL].initial;
    tracks_refresh_volumes(setting_ranges[SETTING_MUSIC_LEVEL].initial);
    common_bank_level = effects_level =
        setting_ranges[SETTING_EFFECTS_LEVEL].initial;
    track_volume = music_level;
    stream_sound_level = setting_ranges[SETTING_STREAM_SOUND_LEVEL].initial;
    stream_sounds_set_volume(
        setting_ranges[SETTING_STREAM_SOUND_LEVEL].initial);
}
static __forceinline void settings_picture_apply(SystemSave *save)
{
    gamma = save->gamma_setting * 0.1F + 1.0F;
    gamma_contrast = save->contrast_setting * 0.5F - 10.0F;
    gamma_brightness = save->brightness_setting * 5.0F - 50.0F;
    gamma_ramp_build();
    D3DDevice_SetGammaRamp(D3DSGR_CALIBRATE, &gamma_ramp);
}
static inline void settings_width_apply(SystemSave *save)
{
    screen_width_scale = save->full_width == 0 ? 0.75F : 1.0F;
}

struct SettingRange setting_ranges[SETTINGS] = {
#include "save/system_save/setting_ranges.inc"
};

// the button slots' initial actions. nothing reads them, the two lists like
// them that follow, or the table of the three
unsigned char unread_42d3ec[BUTTON_SLOTS] = {
#include "save/system_save/unread_42d3ec.inc"
};

unsigned char unread_42d3f8[BUTTON_SLOTS] = {
#include "save/system_save/unread_42d3f8.inc"
};

unsigned char unread_42d404[BUTTON_SLOTS] = {
#include "save/system_save/unread_42d404.inc"
};

unsigned char *unread_42d410[3] = {
#include "save/system_save/unread_42d410.inc"
};

MissionTier mission_tiers[MISSION_TIERS] = {
#include "save/system_save/mission_tiers.inc"
};

// nothing reads these colours, nor the texts after them
D3DCOLOR unread_42d430[18] = {
#include "save/system_save/unread_42d430.inc"
};

const char *unread_42d478[3] = {
    UNREAD_TABLE_0_TEXT,
    UNREAD_TABLE_1_TEXT,
    UNREAD_TABLE_2_TEXT,
};

char unread_42d484[] = UNREAD_TEXT;

float screen_width_scale = SCREEN_WIDTH_SCALE_INITIAL;

int music_level = MUSIC_LEVEL_INITIAL;

int common_bank_level = COMMON_BANK_LEVEL_INITIAL;

int stream_sound_level = STREAM_SOUND_LEVEL_INITIAL;

unsigned int play_time_base;

void system_save_reset(SystemSave *save)
{
    save->version = SYSTEM_SAVE_VERSION;
    settings_reset_language(save);
    settings_reset_sound(save);
    settings_reset_buttons(save);
    save->first_person_tilt_inverted =
        setting_ranges[SETTING_FIRST_PERSON_TILT_INVERTED].initial;
    save->vibration = setting_ranges[SETTING_VIBRATION].initial;
    save->underwater_stick_inverted =
        setting_ranges[SETTING_UNDERWATER_STICK_INVERTED].initial;
    // @hack redundant: the button slots reset again, which changes nothing
    settings_reset_buttons(save);
    settings_reset_picture(save);
    save->full_width = setting_ranges[SETTING_FULL_WIDTH].initial;
    settings_width_apply(save);
    settings_sound_apply(save);
    settings_picture_apply(save);
    progress_reset(save);
    save->scenes_seen_size = sizeof(save->scenes_seen);
    save->movies_seen_size = sizeof(save->movies_seen);
    for (unsigned int i = 0; i < sizeof(save->scenes_seen); i++) {
        save->scenes_seen[i] = 0;
    }
    for (unsigned int i = 0; i < sizeof(save->movies_seen); i++) {
        save->movies_seen[i] = 0;
    }
    save->unk_1c5 = 0;
    save->easier_play_ends = 0;
}

// XGetLanguage returns zero if the console setting can't be read
#define SYSTEM_LANGUAGE_UNSET 0

void settings_reset_language(SystemSave *save)
{
    save->subtitles = setting_ranges[SETTING_SUBTITLES].initial;
    int chosen = LANGUAGE_ENGLISH;
    switch (system_state.language) {
    case SYSTEM_LANGUAGE_UNSET:
        chosen = LANGUAGE_ENGLISH;
        break;
    case XC_LANGUAGE_ENGLISH:
        chosen = LANGUAGE_ENGLISH;
        break;
    case XC_LANGUAGE_JAPANESE:
        chosen = LANGUAGE_JAPANESE;
        break;
    case XC_LANGUAGE_GERMAN:
        chosen = LANGUAGE_ENGLISH;
        break;
    case XC_LANGUAGE_FRENCH:
        chosen = LANGUAGE_ENGLISH;
        break;
    case XC_LANGUAGE_SPANISH:
        chosen = LANGUAGE_ENGLISH;
        break;
    case XC_LANGUAGE_ITALIAN:
        chosen = LANGUAGE_ENGLISH;
        break;
    }
    // @hack type: chosen is cast to a byte, though language could take
    // chosen directly
    language = (unsigned char)chosen;
    disc_error_language = language;
    save->emblem = setting_ranges[SETTING_EMBLEM].initial;
    save->voice_language = chosen;
    voice_language_kept = chosen;
}

void settings_reset_sound(SystemSave *save)
{
    save->music_level = setting_ranges[SETTING_MUSIC_LEVEL].initial;
    save->effects_level = setting_ranges[SETTING_EFFECTS_LEVEL].initial;
    save->stream_sound_level =
        setting_ranges[SETTING_STREAM_SOUND_LEVEL].initial;
    music_level = save->music_level;
    tracks_refresh_volumes(save->music_level);
    effects_level = save->effects_level;
    track_volume = music_level;
    stream_sound_level = save->stream_sound_level;
    stream_sounds_set_volume(save->stream_sound_level);
}

void settings_reset_buttons(SystemSave *save)
{
    save->setting_6 = setting_ranges[SETTING_6].initial;
    for (int i = 0; i < BUTTON_SLOTS; i++) {
        save->button_actions[i] =
            setting_ranges[SETTING_BUTTON_SLOTS + i].initial;
    }
}

void settings_reset_picture(SystemSave *save)
{
    save->gamma_setting = setting_ranges[SETTING_GAMMA].initial;
    save->brightness_setting = setting_ranges[SETTING_BRIGHTNESS].initial;
    save->contrast_setting = setting_ranges[SETTING_CONTRAST].initial;
}

// @bug logic: only a value both below low and above high fails, so all pass
int setting_in_range(int setting, unsigned char *value)
{
    if (setting_ranges[setting].low > *value &&
        setting_ranges[setting].high < *value) {
        return 0;
    }
    return 1;
}

int system_save_is_valid(SystemSave *save)
{
    if (!save || save->version != SYSTEM_SAVE_VERSION) {
        return 0;
    }
    for (int i = 0; i < SETTINGS; i++) {
        switch (i) {
        case SETTING_SUBTITLES:
            if (!setting_in_range(SETTING_SUBTITLES, &save->subtitles)) {
                return 0;
            }
            break;
        case SETTING_LANGUAGE:
            break;
        case SETTING_VIBRATION:
            if (!setting_in_range(SETTING_VIBRATION, &save->vibration)) {
                return 0;
            }
            break;
        case SETTING_MUSIC_LEVEL:
            if (!setting_in_range(SETTING_MUSIC_LEVEL, &save->music_level)) {
                return 0;
            }
            break;
        case SETTING_EFFECTS_LEVEL:
            if (!setting_in_range(SETTING_EFFECTS_LEVEL,
                                  &save->effects_level)) {
                return 0;
            }
            break;
        case SETTING_STREAM_SOUND_LEVEL:
            if (!setting_in_range(SETTING_STREAM_SOUND_LEVEL,
                                  &save->stream_sound_level)) {
                return 0;
            }
            break;
        case SETTING_6:
            if (!setting_in_range(SETTING_6, &save->setting_6)) {
                return 0;
            }
            break;
        case SETTING_FIRST_PERSON_TILT_INVERTED:
            if (!setting_in_range(SETTING_FIRST_PERSON_TILT_INVERTED,
                                  &save->first_person_tilt_inverted)) {
                return 0;
            }
            break;
        case SETTING_GAMMA:
            if (!setting_in_range(SETTING_GAMMA, &save->gamma_setting)) {
                return 0;
            }
            break;
        case SETTING_BRIGHTNESS:
            if (!setting_in_range(SETTING_BRIGHTNESS,
                                  &save->brightness_setting)) {
                return 0;
            }
            break;
        case SETTING_CONTRAST:
            if (!setting_in_range(SETTING_CONTRAST, &save->contrast_setting)) {
                return 0;
            }
            break;
        // @bug logic: this case and the next have no break, so the settings
        // after them are tested by their ranges too. setting_in_range passes
        // every value, so nothing comes of it
        case SETTING_FULL_WIDTH:
            if (!setting_in_range(SETTING_FULL_WIDTH, &save->full_width)) {
                return 0;
            }
        case SETTING_UNDERWATER_STICK_INVERTED:
            if (!setting_in_range(i, &save->underwater_stick_inverted)) {
                return 0;
            }
        case SETTING_EMBLEM:
            if (!setting_in_range(i, &save->emblem)) {
                return 0;
            }
            break;
        case SETTING_VOICE_LANGUAGE:
            if (!setting_in_range(SETTING_VOICE_LANGUAGE,
                                  &save->voice_language)) {
                return 0;
            }
            break;
        case SETTING_BUTTON_SLOTS:
        case SETTING_BUTTON_SLOTS + 1:
        case SETTING_BUTTON_SLOTS + 2:
        case SETTING_BUTTON_SLOTS + 3:
        case SETTING_BUTTON_SLOTS + 4:
        case SETTING_BUTTON_SLOTS + 5:
        case SETTING_BUTTON_SLOTS + 6:
        case SETTING_BUTTON_SLOTS + 7:
        case SETTING_BUTTON_SLOTS + 8:
        case SETTING_BUTTON_SLOTS + 9: {
            int action = save->button_actions[i - SETTING_BUTTON_SLOTS];
            int other = save->unk_c8[i - SETTING_BUTTON_SLOTS];
            // @bug logic: as in setting_in_range, every value passes
            if (setting_ranges[i].low > action &&
                setting_ranges[i].low > other &&
                setting_ranges[i].high < action &&
                setting_ranges[i].high < other) {
                return 0;
            }
            break;
        }
        default:
            return 0;
        }
    }
    return 1;
}

void progress_reset(SystemSave *save)
{
    save->play_time = 0;
    for (int i = 0; i < SAVE_SLOTS; i++) {
        save->slot_play_times[i] = 0;
    }
    save->story_reached = 0;
    for (int i = 0; i < sizeof(save->difficulties_unlocked); i++) {
        save->difficulties_unlocked[i] = 0;
    }
    save->difficulty_3_offered = 0;
    progress_missions_clear(save);
    for (int i = 0; i < RANKING_BOARDS; i++) {
        save->board_posted[i] = 1;
        save->board_scores[i] = 0;
    }
    save->viewer_unlocked = 0;
    save->title_launch_unlocked = 0;
    save->code_game_1_unlocked = 0;
    save->code_game_2_offered = 0;
    save->missions_unlocked = 0;
    save->difficulty_0_played = 0;
    save->launch_settings[0] = 2;
    save->launch_settings[1] = 3;
    for (int i = 0; i < sizeof(save->player_sets_unlocked); i++) {
        save->player_sets_unlocked[i] = 0;
    }
    save->player_set_2_offered = 0;
    save->player_set_3_offered = 0;
    // @hack redundant: the missions cleared again, which changes nothing
    progress_missions_clear(save);
    for (int i = 0; mission_tiers[0].opened > i; i++) {
        save->missions[mission_grid[i]] = MISSION_OPEN;
    }
    watched_changed[WATCHED_SYSTEM_UNK_1F8] = 1;
    watched_changed[WATCHED_MISSION_BEST_SCORES] = 1;
    watched_changed[WATCHED_BOARD_SCORES] = 1;
}

void progress_chapter_cleared(void)
{
    if (saved_game.play_mode == PLAY_MODE_STORY) {
        if (system_save.story_reached <= saved_game.story_chapter) {
            system_save.story_reached = saved_game.story_chapter + 1;
            system_save.easier_play_ends = 0;
        }
        for (int i = 0; i < UNLOCKS; i++) {
            if (unlock_earned(i)) {
                unlock_set(i, 1, 0);
            }
        }
        system_save.board_scores[saved_game.difficulty] = saved_game.score;
        system_save.board_posted[saved_game.difficulty] = 0;
        watched_changed[WATCHED_BOARD_SCORES] = 1;
    }
    play_time_keep();
    system_save_write();
}

void progress_mission_cleared(void)
{
    if (saved_game.play_mode == PLAY_MODE_CHAPTER_ROW) {
    } else if (saved_game.play_mode == PLAY_MODE_MISSION) {
        int mission = saved_game.chapter;
        if (system_save.mission_best_scores[mission] < saved_game.score) {
            system_save.mission_best_scores[mission] = saved_game.score;
            system_save.board_scores[RANKING_BOARD_MISSIONS] =
                mission_best_scores_sum();
            system_save.board_posted[RANKING_BOARD_MISSIONS] = 0;
        }
        system_save.missions[mission] |= MISSION_CLEARED;
        watched_changed[WATCHED_MISSION_BEST_SCORES] = 1;
        watched_changed[WATCHED_BOARD_SCORES] = 1;
        if (saved_game.difficulty >
            system_save.mission_difficulty_best[mission]) {
            system_save.mission_difficulty_best[mission] =
                saved_game.difficulty;
        }
        unsigned char next = system_save.mission_difficulty_next[mission];
        if (saved_game.difficulty == next) {
            next++;
            if (next < DIFFICULTIES) {
                system_save.mission_difficulty_next[mission] = next;
            }
        }
        int cleared = 0;
        int i = 0;
        do {
            if (mission_state(i) == MISSION_STATE_CLEARED) {
                cleared++;
            }
            i++;
        } while (i < MISSIONS);
        for (int tier = MISSION_TIERS - 1; 0 <= tier; tier--) {
            if (mission_tiers[tier].cleared <= cleared) {
                for (int i = 0; i < mission_tiers[tier].opened; i++) {
                    system_save.missions[mission_grid[i]] |= MISSION_OPEN;
                }
                break;
            }
        }
        for (int i = 0; i < UNLOCKS; i++) {
            if (unlock_earned(i)) {
                unlock_set(i, 1, 0);
            }
        }
    }
    system_save_write();
}

void settings_apply(SystemSave *save)
{
    settings_sound_apply(save);
    settings_picture_apply(save);
    settings_width_apply(save);
}

// @hack link: repeat the helper calls from settings_apply to keep
// settings_reset_sound_and_apply out of line in system_save_load
void settings_reset_sound_and_apply(SystemSave *save)
{
    settings_reset_sound(save);
    settings_sound_apply(save);
    settings_picture_apply(save);
    settings_width_apply(save);
}

void settings_apply_default_sound(SystemSave *save)
{
    settings_initial_sound_apply();
    settings_picture_apply(save);
    settings_width_apply(save);
}

// @hack type: each level is cast to a byte, though the levels could be
// compared as ints
int settings_sound_changed(SystemSave *save)
{
    int changed = 0;
    if (save->music_level != (unsigned char)music_level ||
        save->effects_level != (unsigned char)common_bank_level ||
        save->effects_level != (unsigned char)effects_level ||
        save->stream_sound_level != (unsigned char)stream_sound_level) {
        changed = 1;
    }
    return changed;
}

void play_time_and_sound_reset(void)
{
    time_played_loaded = 0;
    play_time_base = 0;
    settings_initial_sound_apply();
}

unsigned int play_time_total(void)
{
    SplitTime base;
    split_time_from_ms(play_time_base, &base);
    // @hack type: held keeps base's parts in an array, though each part could
    // have its own local
    //
    // @hack redundant: hours and minutes are copied into shorts as well
    unsigned short held[3];
    short hours = held[0] =
        base.hours > PLAY_TIME_HOURS_MOST ? PLAY_TIME_HOURS_MOST : base.hours;
    short minutes = held[1] = base.minutes > 59 ? 59 : base.minutes;
    held[2] = base.seconds > 59 ? 59 : base.seconds;
    if ((hours << 16) == (PLAY_TIME_HOURS_MOST << 16) &&
        (minutes << 16) == (59 << 16)) {
        return (held[0] * 60 + held[1]) * MILLISECONDS_PER_MINUTE;
    }

    SplitTime now;
    split_time_from_ms(GetTickCount(), &now);
    // @hack type: each part of now passes through part, a struct of one short,
    // though now's own fields could hold the values
    //
    // @hack redundant: the seconds are held a second time
    struct {
        unsigned short value;
    } part;
    now.hours = part.value =
        now.hours > PLAY_TIME_HOURS_MOST ? PLAY_TIME_HOURS_MOST : now.hours;
    now.minutes = part.value = now.minutes > 59 ? 59 : now.minutes;
    part.value = now.seconds > 59 ? 59 : now.seconds;
    part.value = part.value > 59 ? 59 : part.value;
    now.hours += held[0];
    // @bug arithmetic: minutes and seconds can carry the sum past
    // PLAY_TIME_HOURS_MOST hours and 59 minutes. the next start drops the extra
    // hour
    now.minutes += held[1];
    part.value += held[2];
    if (now.hours > PLAY_TIME_HOURS_MOST) {
        now.hours = PLAY_TIME_HOURS_MOST;
    }
    return ((now.hours * 60 + now.minutes) * 60 + part.value) *
           MILLISECONDS_PER_SECOND;
}

void system_save_write(void)
{
    if (system_save_unread) {
        return;
    }
    unsigned int played = play_time_total();
    system_save.play_time = played;
    if (played >= MILLISECONDS_PER_HOUR) {
        unlock_set(UNLOCK_CODE_GAME_1, 1, 0);
    }
    save_write(SAVE_FILE_TITLE, 0, &system_save, sizeof(system_save),
               (SaveCheck)system_save_is_valid, 0, 0);
}

void slot_play_time_set(int slot)
{
    if (slot < SAVE_SLOTS && saved_game.player_kept) {
        system_save.slot_play_times[slot] = saved_game.play_time;
    }
}

int unlock_is_on(int unlock)
{
    int result = 0;
    if (unlock < UNLOCKS) {
        switch (unlock) {
        case UNLOCK_PLAYER_SETS:
        case UNLOCK_DIFFICULTIES + 1:
            return 1;
        case UNLOCK_PLAYER_SETS + 1:
            if (system_save.player_sets_unlocked[0]) {
                result = 1;
            }
            break;
        case UNLOCK_PLAYER_SETS + 2:
            if (system_save.player_sets_unlocked[1]) {
                result = 1;
            }
            break;
        case UNLOCK_PLAYER_SETS + 3:
            if (system_save.player_sets_unlocked[2]) {
                result = 1;
            }
            break;
        case UNLOCK_PLAYER_SETS + 4:
            if (system_save.player_sets_unlocked[3]) {
                result = 1;
            }
            break;
        case UNLOCK_DIFFICULTIES:
            return 0;
        case UNLOCK_DIFFICULTIES + 2:
            if (system_save.difficulties_unlocked[1]) {
                result = 1;
            }
            break;
        case UNLOCK_DIFFICULTIES + 3:
            if (system_save.difficulties_unlocked[2]) {
                result = 1;
            }
            break;
        case UNLOCK_DIFFICULTIES + 4:
            if (system_save.difficulties_unlocked[3]) {
                result = 1;
            }
            break;
        case UNLOCK_MISSIONS:
            if (system_save.missions_unlocked) {
                result = 1;
            }
            break;
        case UNLOCK_TITLE_LAUNCH:
            if (system_save.title_launch_unlocked) {
                result = 1;
            }
            break;
        case UNLOCK_VIEWER:
            if (system_save.viewer_unlocked) {
                result = 1;
            }
            break;
        case UNLOCK_CODE_GAME_1:
            if (system_save.code_game_1_unlocked) {
                result = 1;
            }
            break;
        }
    }
    return result;
}

int unlock_is_new(int unlock)
{
    int result = 0;
    if (unlock < UNLOCKS) {
        switch (unlock) {
        case UNLOCK_PLAYER_SETS:
        case UNLOCK_DIFFICULTIES:
        case UNLOCK_DIFFICULTIES + 1:
            return 0;
        case UNLOCK_PLAYER_SETS + 1:
            if (system_save.player_sets_unlocked[0] & UNLOCK_NEW) {
                result = 1;
            }
            break;
        case UNLOCK_PLAYER_SETS + 2:
            if (system_save.player_sets_unlocked[1] & UNLOCK_NEW) {
                result = 1;
            }
            break;
        case UNLOCK_PLAYER_SETS + 3:
            if (system_save.player_sets_unlocked[2] & UNLOCK_NEW) {
                result = 1;
            }
            break;
        case UNLOCK_PLAYER_SETS + 4:
            if (system_save.player_sets_unlocked[3] & UNLOCK_NEW) {
                result = 1;
            }
            break;
        case UNLOCK_DIFFICULTIES + 2:
            if (system_save.difficulties_unlocked[1] & UNLOCK_NEW) {
                result = 1;
            }
            break;
        case UNLOCK_DIFFICULTIES + 3:
            if (system_save.difficulties_unlocked[2] & UNLOCK_NEW) {
                result = 1;
            }
            break;
        case UNLOCK_DIFFICULTIES + 4:
            if (system_save.difficulties_unlocked[3] & UNLOCK_NEW) {
                result = 1;
            }
            break;
        case UNLOCK_MISSIONS:
            if (system_save.missions_unlocked & UNLOCK_NEW) {
                result = 1;
            }
            break;
        case UNLOCK_TITLE_LAUNCH:
            if (system_save.title_launch_unlocked & UNLOCK_NEW) {
                result = 1;
            }
            break;
        case UNLOCK_VIEWER:
            if (system_save.viewer_unlocked & UNLOCK_NEW) {
                result = 1;
            }
            break;
        case UNLOCK_CODE_GAME_1:
            if (system_save.code_game_1_unlocked & UNLOCK_NEW) {
                result = 1;
            }
            break;
        }
    }
    return result;
}

void unlock_set(int unlock, int on, int write)
{
    if (unlock < UNLOCKS) {
        int value = 0;
        if (on) {
            value = UNLOCK_NEW | 1;
        }
        if (unlock_is_on(unlock) != on) {
            switch (unlock) {
            case UNLOCK_PLAYER_SETS + 1:
                system_save.player_sets_unlocked[0] = value;
                break;
            case UNLOCK_PLAYER_SETS + 2:
                system_save.player_sets_unlocked[1] = value;
                break;
            case UNLOCK_PLAYER_SETS + 3:
                system_save.player_sets_unlocked[2] = value;
                break;
            case UNLOCK_PLAYER_SETS + 4:
                system_save.player_sets_unlocked[3] = value;
                break;
            case UNLOCK_DIFFICULTIES:
                system_save.difficulties_unlocked[0] = value;
                break;
            case UNLOCK_DIFFICULTIES + 2:
                system_save.difficulties_unlocked[1] = value;
                break;
            case UNLOCK_DIFFICULTIES + 3:
                system_save.difficulties_unlocked[2] = value;
                break;
            case UNLOCK_DIFFICULTIES + 4:
                system_save.difficulties_unlocked[3] = value;
                break;
            case UNLOCK_MISSIONS:
                system_save.missions_unlocked = value;
                if (on) {
                    for (int i = 0; i < mission_tiers[0].opened; i++) {
                        system_save.missions[mission_grid[i]] = MISSION_OPEN;
                    }
                }
                break;
            case UNLOCK_TITLE_LAUNCH:
                system_save.title_launch_unlocked = value;
                break;
            case UNLOCK_VIEWER:
                system_save.viewer_unlocked = value;
                break;
            case UNLOCK_CODE_GAME_1:
                system_save.code_game_1_unlocked = value;
                break;
            }
        }
    }
    if (write) {
        system_save_write();
    }
}

void unlock_clear_new(int unlock)
{
    if (unlock >= UNLOCKS) {
        return;
    }
    switch (unlock) {
    case UNLOCK_PLAYER_SETS + 1:
        system_save.player_sets_unlocked[0] &= ~UNLOCK_NEW;
        break;
    case UNLOCK_PLAYER_SETS + 2:
        system_save.player_sets_unlocked[1] &= ~UNLOCK_NEW;
        break;
    case UNLOCK_PLAYER_SETS + 3:
        system_save.player_sets_unlocked[2] &= ~UNLOCK_NEW;
        break;
    case UNLOCK_PLAYER_SETS + 4:
        system_save.player_sets_unlocked[3] &= ~UNLOCK_NEW;
        break;
    case UNLOCK_DIFFICULTIES + 2:
        system_save.difficulties_unlocked[1] &= ~UNLOCK_NEW;
        break;
    case UNLOCK_DIFFICULTIES + 3:
        system_save.difficulties_unlocked[2] &= ~UNLOCK_NEW;
        break;
    case UNLOCK_DIFFICULTIES + 4:
        system_save.difficulties_unlocked[3] &= ~UNLOCK_NEW;
        break;
    case UNLOCK_MISSIONS:
        system_save.missions_unlocked &= ~UNLOCK_NEW;
        break;
    case UNLOCK_TITLE_LAUNCH:
        system_save.title_launch_unlocked &= ~UNLOCK_NEW;
        break;
    case UNLOCK_VIEWER:
        system_save.viewer_unlocked &= ~UNLOCK_NEW;
        break;
    case UNLOCK_CODE_GAME_1:
        system_save.code_game_1_unlocked &= ~UNLOCK_NEW;
        break;
    }
}
