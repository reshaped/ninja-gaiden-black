// the movie viewer, MENU_REQUEST_VIEWER. it shows the chapters' movies on a
// grid of two pages, and plays the one picked
#ifndef MENU_MOVIE_VIEWER_H
#define MENU_MOVIE_VIEWER_H

#include "menu/transition.h"

struct MenuLevel;

// the handler of the viewer's page. it returns the choice that ends the
// request, or MENU_NEXT_MODE_NONE to go on. on the step after a pick it plays
// the movie, and returns once that ends or a back stops it. call it on a
// task
int viewer_page_handler(MenuLevel *level);

#define VIEWER_ENTRIES 16 // one for each movie
#define VIEWER_PAGE_ENTRIES 12 // on page 0. page 1 has the rest

// put the grid back on its first entry, at rest, and free the item slots
void viewer_grid_reset(void);
#define VIEWER_GRID_SLIDE 7 // PageRequest.state, for a change of page
// advance the grid transition. return 1 throughout entry and exit and for the
// first half of a slide.
//
// the grid reads the requested page and cursor at rest and partway through a
// slide. request a slide on the step of the press because the pad determines
// its direction
int viewer_grid_transition_step(Transition *transition, PageRequest *request);
// the grid's draws. each follows its transition in and out, and returns 0

// the page and the cursor, as viewer_grid_transition_step last took them.
// request isn't read
int viewer_grid_page_draw(Transition *transition, const PageRequest *request);
// the images at either side. it counts the steps that the page's marks pulse
// by, so call it once a step
int viewer_grid_sides_step_draw(Transition *transition);
// the prompt. it drops and fades with viewer_grid_transition
int viewer_grid_prompt_draw(void);
extern Transition viewer_grid_transition;

#endif
