// Sofdec decodes into alternating textures. the quad displays the latest one
#ifndef MOVIE_PLAYER_H
#define MOVIE_PLAYER_H
#include <d3d8.h>

#include "file/address.h"
#include "render/vertex.h"

struct MwsfdFrmObj;
struct MwsfdHandle;

// on widescreen, scaled movies use screen_width_scale. the other two modes
// use three quarters of the screen width
#define MOVIE_DISPLAY_SCALED 0
// switch to interlaced output for playback
#define MOVIE_DISPLAY_INTERLACED 1
#define MOVIE_DISPLAY_PROGRESSIVE 2

// maximum frame size in texels
#define MOVIE_WIDTH 720
#define MOVIE_HEIGHT 480
#define MOVIE_TEXTURES 2

#define MOVIE_AUDIO_DEFAULT 0
#define MOVIE_AUDIO_JAPANESE 1

struct MovieRequest {
    int movie; // index into movies
    FileAddress buffer; // shared AIXP and Sofdec work buffer
    FileAddress first_texture;
    FileAddress second_texture;
    const char *path; // the movie's file
    int sound_apart; // use a separate soundtrack if AC-3 is enabled
    const char *sound_path; // soundtrack path or null
    int display_mode; // a MOVIE_DISPLAY_ mode
    int cued; // as MovieEntry.cued
    int gain; // as MovieEntry.gain
    int channel; // MOVIE_AUDIO_DEFAULT or MOVIE_AUDIO_JAPANESE
};

extern MwsfdHandle *movie_player; // or null. kept until movie_end
extern int movie_running; // 1 until the movie ends or movie_end stops it
extern unsigned char movie_cued; // nonzero while a movie with cues plays
// defaults to MOVIE_DISPLAY_INTERLACED between movies
extern int movie_display_mode;
extern char movie_cue_text[256]; // the cues due now, or empty
extern int movie_cue_channel; // the subtitle channel of the cues, always 0
extern D3DTexture movie_textures[MOVIE_TEXTURES];
#ifdef NGB_ARM64
extern FileAddress movie_texture_bases[MOVIE_TEXTURES];
#endif
extern int movie_texture_index; // front texture
extern ScreenVertex movie_quad[4];
// request 50 Hz on a display emulating 60 Hz. never set
extern int refresh_50hz;

// initialize Sofdec and read the speaker configuration once, after dsound
void movie_system_init(void);
// call from a task. switching to interlaced output can suspend it. requests
// DISPLAY_MODE_60 and sets frame_steps to 1 for playback
void movie_start(MovieRequest *request);
// draw only while Sofdec is playing. leaves fog off, texture stage 0 empty
// and the movie vertex shader active
int movie_frame_draw(void);
// after each present, poll for a decoded frame and collect any cues
void movie_frame_take(void);
// destroy both players and restore display timing. enable progressive scan
// if 480p is available. an error reported by Sofdec triggers disc_error_show
//
// without a movie this sets frame_steps to 1 and clears display_mode_next
void movie_end(void);
// use the soft filter during playback and the flicker filter afterward
void display_use_soft_filter(void);
void display_use_flicker_filter(void);
// clear both buffers and position the quad. each buffer needs contiguous
// space for MOVIE_WIDTH by MOVIE_HEIGHT texels at four bytes per texel
int movie_textures_init(FileAddress first, FileAddress second);
// convert into the back texture and swap
void movie_frame_to_texture(MwsfdFrmObj *frame);
void movie_cue_take(void);
// process subtitle and rumble cues in order. an unknown cue stops parsing
void movie_cues_run(void);

#endif
