#ifndef GAME_MODE_FILES_H
#define GAME_MODE_FILES_H
#include "movie/movie.h"

#define MODE_FILES_RELEASE 0 // unload files the next mode no longer needs
#define MODE_FILES_QUEUE 1
#define MODE_FILES_WAIT 2
#define MODE_FILES_LOAD 3 // load image banks
#define MODE_FILES_LOADED 4 // ready to run the mode
// set MODE_FILES_RELEASE to start a transition
extern unsigned char mode_files_state;

#define MOVIE_NONE MOVIES
// current or pending movie, or MOVIE_NONE. attract mode bypasses this field
extern unsigned char movie_playing;

// advance loading. return 1 only if MODE_FILES_LOADED was set on entry
unsigned char mode_files_step(void);
// call movie_play_pending and movie_play_prepare from a task. both suspend play
// and file I/O for playback. in Japanese, losing the subtitle key slot while
// waiting for it to load hangs the task

// play the pending movie and clear movie_playing. playback stops all sound and
// leaves music off. Start skips a previously seen movie after 91 steps, or 181
// on a progressive display.
// the file heap must have room for the buffer. if the first texture cannot fit,
// effects stop and the texture overwrites LOADED_MODEL. drops and effects can
// read the overwritten meshes until load_steps_run reloads them. the second
// texture can borrow the image banks, which reload after playback
void movie_play_pending(void);
// reserve movie memory before waiting for I/O, so the load queue must already
// be idle. the caller plays the movie and must then call movie_play_finish
void movie_play_prepare(FileAddress *buffer, FileAddress *first_texture,
                        FileAddress *second_texture, int movie);
// stop playback, free movie memory, resume play and restore the previous music
void movie_play_finish(void);
// file block owner for movie buffers and textures
#define MOVIE_PLACES_OWNER 0
// with the load queue idle, reserve a movie buffer and two frame textures.
// each output is 0 if that allocation failed
void movie_places_reserve(int movie, FileAddress *buffer,
                          FileAddress *first_texture,
                          FileAddress *second_texture);
// unload shared files from LOADED_SHARED_FILES up to but excluding
// LOADED_COMMON_MOTIONS, even if marked to keep. release unused image banks and
// clear all key slots
void shared_files_release(void);

#endif
