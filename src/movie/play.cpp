#include <d3d8types.h>
#include <stddef.h>
#include <stdio.h>
#include "file/install.h"
#include "file/root.h"
#include "game/boot.h"
#include "game/mode.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "movie/movie.h"
#include "movie/player.h"
#include "render/graphics.h"
#include "save/system_save.h"
#include "screen/screen.h"
#include "screen/shade.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "system/task.h"
#include "ui/bank_slots.h"
#include "ui/text_box.h"
#include "ui/tween.h"
#include "movie/play/text.inc"
#include "movie/play/values.inc"

MovieEntry movies[MOVIES] = {
    {0, MOVIE_DISPLAY_SCALED, MOVIE_0_WIDESCREEN, 0, MOVIE_0_NAME_TEXT,
     MOVIE_0_GAIN},
    {0, MOVIE_DISPLAY_SCALED, MOVIE_1_WIDESCREEN, 0, MOVIE_1_NAME_TEXT,
     MOVIE_1_GAIN},
    {MOVIE_2_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_2_WIDESCREEN, MOVIE_2_CUED,
     MOVIE_2_NAME_TEXT, MOVIE_2_GAIN, 0, 0, 0, MOVIE_2_JAPANESE_CHANNEL},
    {MOVIE_3_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_3_WIDESCREEN, MOVIE_3_CUED,
     MOVIE_3_NAME_TEXT, MOVIE_3_GAIN, 0, 0, 0, MOVIE_3_JAPANESE_CHANNEL},
    {MOVIE_4_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_4_WIDESCREEN, MOVIE_4_CUED,
     MOVIE_4_NAME_TEXT, MOVIE_4_GAIN},
    {MOVIE_5_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_5_WIDESCREEN, MOVIE_5_CUED,
     MOVIE_5_NAME_TEXT, MOVIE_5_GAIN},
    {MOVIE_6_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_6_WIDESCREEN, MOVIE_6_CUED,
     MOVIE_6_NAME_TEXT, MOVIE_6_GAIN},
    {MOVIE_7_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_7_WIDESCREEN, MOVIE_7_CUED,
     MOVIE_7_NAME_TEXT, MOVIE_7_GAIN, MOVIE_7_MUSIC, MOVIE_7_MUSIC_FRAME,
     MOVIE_7_MUSIC_FRAME_50HZ},
    {MOVIE_8_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_8_WIDESCREEN, MOVIE_8_CUED,
     MOVIE_8_NAME_TEXT, MOVIE_8_GAIN, MOVIE_8_MUSIC, MOVIE_8_MUSIC_FRAME,
     MOVIE_8_MUSIC_FRAME_50HZ},
    {MOVIE_9_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_9_WIDESCREEN, MOVIE_9_CUED,
     MOVIE_9_NAME_TEXT, MOVIE_9_GAIN},
    {MOVIE_10_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_10_WIDESCREEN,
     MOVIE_10_CUED, MOVIE_10_NAME_TEXT, MOVIE_10_GAIN},
    {MOVIE_11_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_11_WIDESCREEN,
     MOVIE_11_CUED, MOVIE_11_NAME_TEXT, MOVIE_11_GAIN, MOVIE_11_MUSIC,
     MOVIE_11_MUSIC_FRAME, MOVIE_11_MUSIC_FRAME_50HZ},
    {MOVIE_12_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_12_WIDESCREEN,
     MOVIE_12_CUED, MOVIE_12_NAME_TEXT, MOVIE_12_GAIN},
    {MOVIE_13_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_13_WIDESCREEN,
     MOVIE_13_CUED, MOVIE_13_NAME_TEXT, MOVIE_13_GAIN, 0, 0, 0,
     MOVIE_13_JAPANESE_CHANNEL},
    {MOVIE_14_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_14_WIDESCREEN,
     MOVIE_14_CUED, MOVIE_14_NAME_TEXT, MOVIE_14_GAIN, MOVIE_14_MUSIC,
     MOVIE_14_MUSIC_FRAME, MOVIE_14_MUSIC_FRAME_50HZ},
    {MOVIE_15_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_15_WIDESCREEN,
     MOVIE_15_CUED, MOVIE_15_NAME_TEXT, MOVIE_15_GAIN},
    {MOVIE_16_SOUND_FILE, MOVIE_16_DISPLAY_MODE, MOVIE_16_WIDESCREEN, 0,
     MOVIE_16_NAME_TEXT, MOVIE_16_GAIN},
    {MOVIE_17_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_17_WIDESCREEN, 0,
     MOVIE_17_NAME_TEXT, MOVIE_17_GAIN},
    {MOVIE_18_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_18_WIDESCREEN, 0,
     MOVIE_18_NAME_TEXT, MOVIE_18_GAIN},
    {MOVIE_19_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_19_WIDESCREEN, 0,
     MOVIE_19_NAME_TEXT, MOVIE_19_GAIN},
    {MOVIE_20_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_20_WIDESCREEN, 0,
     MOVIE_20_NAME_TEXT, MOVIE_20_GAIN},
    {MOVIE_21_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_21_WIDESCREEN, 0,
     MOVIE_21_NAME_TEXT, MOVIE_21_GAIN},
    {MOVIE_22_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_22_WIDESCREEN, 0,
     MOVIE_22_NAME_TEXT, MOVIE_22_GAIN},
    {MOVIE_23_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_23_WIDESCREEN,
     MOVIE_23_CUED, MOVIE_23_NAME_TEXT, MOVIE_23_GAIN, 0, 0, 0,
     MOVIE_23_JAPANESE_CHANNEL},
    {MOVIE_24_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_24_WIDESCREEN, 0,
     MOVIE_24_NAME_TEXT, MOVIE_24_GAIN},
    {MOVIE_25_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_25_WIDESCREEN, 0,
     MOVIE_25_NAME_TEXT, MOVIE_25_GAIN},
    {MOVIE_26_SOUND_FILE, MOVIE_26_DISPLAY_MODE, MOVIE_26_WIDESCREEN, 0,
     MOVIE_26_NAME_TEXT, MOVIE_26_GAIN},
    {MOVIE_27_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_27_WIDESCREEN, 0,
     MOVIE_27_NAME_TEXT, MOVIE_27_GAIN},
    {MOVIE_28_SOUND_FILE, MOVIE_28_DISPLAY_MODE, MOVIE_28_WIDESCREEN, 0,
     MOVIE_28_NAME_TEXT, MOVIE_28_GAIN},
    {MOVIE_29_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_29_WIDESCREEN,
     MOVIE_29_CUED, MOVIE_29_NAME_TEXT, MOVIE_29_GAIN, 0, 0, 0,
     MOVIE_29_JAPANESE_CHANNEL},
    {MOVIE_30_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_30_WIDESCREEN, 0,
     MOVIE_30_NAME_TEXT, MOVIE_30_GAIN},
    {MOVIE_31_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_31_WIDESCREEN,
     MOVIE_31_CUED, MOVIE_31_NAME_TEXT, MOVIE_31_GAIN, 0, 0, 0,
     MOVIE_31_JAPANESE_CHANNEL},
    {MOVIE_32_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_32_WIDESCREEN,
     MOVIE_32_CUED, MOVIE_32_NAME_TEXT, MOVIE_32_GAIN, 0, 0, 0,
     MOVIE_32_JAPANESE_CHANNEL},
    {MOVIE_33_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_33_WIDESCREEN,
     MOVIE_33_CUED, MOVIE_33_NAME_TEXT, MOVIE_33_GAIN},
    {MOVIE_34_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_34_WIDESCREEN,
     MOVIE_34_CUED, MOVIE_34_NAME_TEXT, MOVIE_34_GAIN},
    {MOVIE_35_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_35_WIDESCREEN,
     MOVIE_35_CUED, MOVIE_35_NAME_TEXT, MOVIE_35_GAIN, MOVIE_35_MUSIC,
     MOVIE_35_MUSIC_FRAME, MOVIE_35_MUSIC_FRAME_50HZ},
    {MOVIE_36_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_36_WIDESCREEN,
     MOVIE_36_CUED, MOVIE_36_NAME_TEXT, MOVIE_36_GAIN},
    {MOVIE_37_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_37_WIDESCREEN,
     MOVIE_37_CUED, MOVIE_37_NAME_TEXT, MOVIE_37_GAIN, 0, 0, 0,
     MOVIE_37_JAPANESE_CHANNEL},
    {MOVIE_38_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_38_WIDESCREEN,
     MOVIE_38_CUED, MOVIE_38_NAME_TEXT, MOVIE_38_GAIN, MOVIE_38_MUSIC,
     MOVIE_38_MUSIC_FRAME, MOVIE_38_MUSIC_FRAME_50HZ},
    {MOVIE_39_SOUND_FILE, MOVIE_DISPLAY_SCALED, MOVIE_39_WIDESCREEN,
     MOVIE_39_CUED, MOVIE_39_NAME_TEXT, MOVIE_39_GAIN},
};

const char *movie_sound_files[MOVIE_SOUND_FILES] = {MOVIE_SOUND_FILE_0_TEXT};

int unread_42aea4[2] = {
#include "movie/play/unread_42aea4.inc"
};

// movies with one voice version map to themselves in both tables
int movie_japanese_versions[MOVIES] = {
#include "movie/play/movie_japanese_versions.inc"
};

int movie_english_versions[MOVIES] = {
#include "movie/play/movie_english_versions.inc"
};

int movie_playing_index = MOVIE_PLAYING_INDEX_INITIAL;

int movie_frames;

int tracks_paused_for_movie = 0;

#define MUSIC_WAIT_STEPS 7

void movie_play(int movie, FileAddress buffer, FileAddress first_texture,
                FileAddress second_texture)
{
    if (system_save.voice_language == LANGUAGE_JAPANESE) {
        movie = movie_japanese_versions[movie];
    }
    if (language == LANGUAGE_JAPANESE && system_save.subtitles) {
        // @hack spelling: keep the explicit comparison with true
        while (key_slot_is_loaded(SUBTITLE_KEY) != true) {
            task_leave(1);
        }
    }
    MovieRequest request;
    // @hack redundant: widescreen selection can overwrite this store
    request.movie = movie;
    request.buffer = buffer;
    request.first_texture = first_texture;
    request.second_texture = second_texture;
    if (0 != (present_parameters.Flags & D3DPRESENTFLAG_WIDESCREEN) &&
        movies[movie].widescreen != MOVIE_NO_WIDESCREEN) {
        movie = movies[movie].widescreen;
        request.movie = movie;
    }
    if (game_mode_running != MODE_VIEWER && movies[movie].music) {
        music_play(movies[movie].music);
        tracks_pause();
        tracks_paused_for_movie = 1;
        movie_frames = 0;
        task_leave(MUSIC_WAIT_STEPS);
    }
    char name[48];
    sprintf(name, MOVIE_PATH_FORMAT_TEXT, movies[movie].name);
    char path[128];
    root_path_join(path, name);
    request.path = path;
    request.channel = MOVIE_AUDIO_DEFAULT;
    if (movies[movie].japanese_channel &&
        system_save.voice_language == LANGUAGE_JAPANESE) {
        request.channel = MOVIE_AUDIO_JAPANESE;
    }
    char sound_path[128];
    if (movies[movie].sound_file < MOVIE_SOUND_FILES) {
        request.sound_apart = 1;
        sprintf(name, MOVIE_PATH_FORMAT_TEXT,
                movie_sound_files[movies[movie].sound_file]);
        root_path_join(sound_path, name);
        request.sound_path = sound_path;
    } else {
        request.sound_apart = 0;
        request.sound_path = NULL;
    }
    request.display_mode = movies[movie].display_mode;
    request.cued = movies[movie].cued;
    request.gain = movies[movie].gain;
    screen_effects_clear();
    screen_shade.tracks.count = 0;
    movie_start(&request);
}

int movie_step(void)
{
    if (movie_cued) {
        movie_cues_run();
    }
    if (game_mode_running != MODE_VIEWER && movies[movie_playing_index].music) {
        unsigned short music_frame;
        if (refresh_50hz == 1) {
            music_frame = movies[movie_playing_index].music_frame_50hz;
        } else {
            music_frame = movies[movie_playing_index].music_frame;
        }
        if (0 != (present_parameters.Flags & D3DPRESENTFLAG_PROGRESSIVE)) {
            music_frame *= 2;
        }
        if (movie_frames == music_frame) {
            tracks_resume();
            tracks_paused_for_movie = 0;
        }
    }
    int result = movie_frame_draw();
    movie_frames++;
    if (install_copy_status_take() == INSTALL_COPYING) {
        install_copy_command = INSTALL_COPY_PAUSE;
    }
    if (result != MOVIE_PLAYING && game_mode_running != MODE_ATTRACT) {
        system_save.movies_seen[movie_playing_index] = 1;
        if (system_save.voice_language != LANGUAGE_JAPANESE) {
            system_save
                .movies_seen[movie_japanese_versions[movie_playing_index]] = 1;
        } else {
            system_save
                .movies_seen[movie_english_versions[movie_playing_index]] = 1;
        }
    }
    return result;
}

#define SUBTITLE_FADE_DURATION 5 // in 60ths of a second

void movie_stop(void)
{
    if (movie_playing_index != MOVIE_INDEX_NONE &&
        game_mode_running != MODE_VIEWER && movies[movie_playing_index].music) {
        tracks_resume();
        tracks_paused_for_movie = 0;
    }
    movie_end();
    rumble_requests_reset_port(player_pads[0]);
    TweenRequest request;
    request.to = 0.0F;
    request.duration = SUBTITLE_FADE_DURATION;
    request.index = MAIN_BOX;
    request.target = TWEEN_ALPHA;
    request.curve = TWEEN_LINEAR;
    request.holds = 0;
    request.waits_while_paused = 0;
    request.ends_owner = 1;
    text_box_tween_add(&request);
    if (install_copy_status_take() == INSTALL_COPYING) {
        install_copy_command = INSTALL_COPY_RUN;
    }
}
