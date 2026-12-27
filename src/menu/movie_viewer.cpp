// handler for the movie viewer. on its MenuLevel, item is the page and row is
// the entry on that page

#include "game/mode.h"
#include "game/mode_files.h"
#include "menu/front_end.h"
#include "menu/level.h"
#include "menu/movie_viewer.h"
#include "menu/pad_bindings.h"
#include "menu/transition.h"
#include "movie/movie.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "system/task.h"
#include "ui/bank_slots.h"

// the entry the cursor moves to each way, counted from 1
struct MovieLinks {
    unsigned char left;
    unsigned char right;
    unsigned char down;
    unsigned char up;
};
struct ViewerMovie {
    int unk_0; // nothing reads it
    int movie;
};

void movie_page_step_draw(const MenuLevel *level);
void movie_page_play(MenuLevel *level);

ViewerMovie movie_menu_movies[VIEWER_ENTRIES] = {
#include "menu/movie_viewer/movie_menu_movies.inc"
};

MovieLinks movie_menu_links[VIEWER_ENTRIES] = {
#include "menu/movie_viewer/movie_menu_links.inc"
};

Transition viewer_grid_transition;

// MenuLevel.state of the viewer
#define VIEWER_BROWSING 0
#define VIEWER_ASKED 1 // the movie starts at a later step
#define VIEWER_PLAYING 2 // while movie_page_play runs

int viewer_page_handler(MenuLevel *level)
{
    int choice = MENU_NEXT_MODE_NONE;
    if (level->item_before != level->item) {
        level->row = 0;
    }
    level->row_before = level->row;
    level->page_value_before = level->page_value;
    level->state_before = level->state;
    if (level->flags & MENU_LEVEL_BUSY) {
        menu_level_wait_step(level);
    } else {
        MenuPage *page = level->page_entry;
        int command = pad_bindings_command(menu_bindings[MENU_BINDING_CONFIRM]);
        if (level->back) {
            if (level->state == VIEWER_BROWSING) {
                bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
                menu_levels.phase = MENU_PHASE_LEAVE;
                level->next_mode = page->next_mode;
            }
        } else if (command == MENU_COMMAND_CONFIRM) {
            level->state = VIEWER_ASKED;
        } else if (level->state == VIEWER_ASKED) {
            level->state = VIEWER_PLAYING;
            movie_page_play(level);
            level->state = VIEWER_BROWSING;
        } else if (level->code == MENU_CODE_NONE &&
                   level->state == VIEWER_BROWSING) {
            unsigned char at = level->item * VIEWER_PAGE_ENTRIES + level->row;
            int across = pad_bindings_command(
                menu_alternate_bindings[MENU_BINDING_LEFT_RIGHT]);
            int down = pad_bindings_command(
                menu_alternate_bindings[MENU_BINDING_UP_DOWN]);
            unsigned char to = at;
            if (across == MENU_COMMAND_NEXT) {
                to = movie_menu_links[at].right - 1;
            } else if (across == MENU_COMMAND_PREVIOUS) {
                to = movie_menu_links[at].left - 1;
            } else if (down == MENU_COMMAND_NEXT) {
                to = movie_menu_links[at].down - 1;
            } else if (down == MENU_COMMAND_PREVIOUS) {
                to = movie_menu_links[at].up - 1;
            }
            if (at != to) {
                bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                if (to > VIEWER_PAGE_ENTRIES - 1) {
                    level->item = 1;
                    level->row = to - VIEWER_PAGE_ENTRIES;
                } else {
                    level->item = 0;
                    level->row = to;
                }
            }
        }
    }
    movie_page_step_draw(level);
    viewer_grid_prompt_draw();
    if (level->flags == 0 && level->next_mode != MENU_NEXT_MODE_NONE) {
        choice = level->next_mode;
    }
    if (level->item_before != level->item) {
        level->item_before = level->item;
    }
    return choice;
}

// MENU_FLAG_TABS keeps the pad from the level during a move. a slide clears it
// halfway
void movie_page_step_draw(const MenuLevel *level)
{
    PageRequest request;
    request.index = level->row;
    request.page = level->item;
    request.state = 0;
    if (menu_levels.phase == MENU_PHASE_ENTER) {
        request.state = TRANSITION_ENTER;
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        request.state = TRANSITION_LEAVE;
    } else if (level->item_before != level->item) {
        request.state = VIEWER_GRID_SLIDE;
    }
    int moving = viewer_grid_transition_step(&viewer_grid_transition, &request);
    viewer_grid_sides_step_draw(&viewer_grid_transition);
    viewer_grid_page_draw(&viewer_grid_transition, &request);
    menu_levels_set_flag(moving, MENU_FLAG_TABS);
}

void movie_page_play(MenuLevel *level)
{
    int movie =
        movie_menu_movies[level->item * VIEWER_PAGE_ENTRIES + level->row].movie;
    subtitle_key_take();
    music_stop();
    // menu_banner_step_draw draws nothing while movie_playing names a movie
    movie_playing = movie;
    movie_play(movie, viewer_movie_buffer, viewer_movie_first_texture,
               viewer_movie_second_texture);
    task_leave(1);
    while (!movie_step()) {
        task_leave(1);
        if (pad_bindings_command(menu_bindings[MENU_BINDING_BACK]) ==
            MENU_COMMAND_CONFIRM) {
            break;
        }
    }
    movie_stop();
    movie_playing = MOVIE_NONE;
    music_play(FRONT_END_MUSIC);
    current_map_key_take();
}
