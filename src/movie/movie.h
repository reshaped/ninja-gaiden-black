// call movie_play from a task, then movie_step until it stops returning
// MOVIE_PLAYING. always call movie_stop, even on failure or an early exit
#ifndef MOVIE_MOVIE_H
#define MOVIE_MOVIE_H
#include "file/address.h"

#define MOVIES 40
#define MOVIE_SOUND_FILES 1

// movie_step's results
#define MOVIE_PLAYING 0
#define MOVIE_ENDED 1 // each later call returns it too, until movie_stop
#define MOVIE_FAILED 2 // Sofdec failed. movie_stop shows the disc error

#define MOVIE_NO_WIDESCREEN 0xff
#define MOVIE_INDEX_NONE (-1)

struct MovieEntry {
    // soundtrack index in movie_sound_files. values >= MOVIE_SOUND_FILES
    // keep the embedded audio
    unsigned char sound_file;
    unsigned char display_mode; // a MOVIE_DISPLAY_ mode (movie/player.h)
    // widescreen movie index or MOVIE_NO_WIDESCREEN
    unsigned char widescreen;
    unsigned char cued; // subtitle channel contains cues
    const char *name; // relative to the movie directory
    // boost to the embedded audio, as a percentage of music_level
    int gain;
    // music ID outside MODE_VIEWER, or 0 for none
    unsigned short music;
    // resume music at this movie_frames count, doubled for progressive scan
    unsigned short music_frame;
    // alternate count when refresh_50hz is set
    unsigned short music_frame_50hz;
    // channel 1 carries Japanese voices when set
    char japanese_channel;
    char pad_13;
};

extern MovieEntry movies[MOVIES];
// selected version after language and widescreen checks, or MOVIE_INDEX_NONE
extern int movie_playing_index;
// movie_step count. the first decoded frame resets it to zero
extern int movie_frames;
// set until the music cue or movie_stop
extern int tracks_paused_for_movie;

// select the movie by voice language and aspect ratio. clear screen effects.
// pass the three addresses from movie_places_reserve. Japanese text with
// subtitles enabled waits for SUBTITLE_KEY, so call subtitle_key_take first.
// a missing movie triggers a fatal disc error. with AC-3 enabled, a missing
// separate soundtrack leaves the previous buffer contents in use
void movie_play(int movie, FileAddress buffer, FileAddress first_texture,
                FileAddress second_texture);
// run cues, draw the latest frame and pause installation. outside attract
// mode even a playback error marks both voice versions as seen
int movie_step(void);
// resume music and installation, fade subtitles and stop player one's rumble.
// MOVIE_FAILED triggers a fatal disc error during shutdown
void movie_stop(void);

#endif
