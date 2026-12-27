// events queue puzzles, menus, saves and end conditions for the next step of
// play
#ifndef MAP_REQUEST_H
#define MAP_REQUEST_H

// map_request selects the screen. each screen interprets map_request_value
#define MAP_REQUEST_NONE 0
#define MAP_REQUEST_SHOP 1 // stage_shop_run's list
#define MAP_REQUEST_TITLE 2 // no value
#define MAP_REQUEST_MAP_ITEM 3 // stage_map_item_run's word
#define MAP_REQUEST_DESCRIBED_ITEM 4 // stage_described_item_run's id
// no value. once a game is saved, the title launch screen runs too
#define MAP_REQUEST_SAVE 5
// the chapter to show, for this screen and the next. each starts at its fade,
// with nothing loaded for it, and its end lets play run, even when something
// else holds play
#define MAP_REQUEST_CHAPTER_SCREEN 6
#define MAP_REQUEST_RESULTS 7

#define PLAY_REQUEST_NONE 0
#define PLAY_REQUEST_CLEARED 1 // the map is cleared
// play_request_apply translates these to PLAY_OVER_KIND_ values in map/end.h
#define PLAY_REQUEST_OVER_DEFAULT 2
#define PLAY_REQUEST_OVER_1 3
#define PLAY_REQUEST_OVER_UNSAVED 4
#define PLAY_REQUEST_OVER_4 5

#define PUZZLES 4
#define PUZZLE_HORI_DIAL 1 // the dials of stage/set/hori.h
#define PUZZLE_NONE 0xff
// all puzzles share these results
#define PUZZLE_RUNNING 1
#define PUZZLE_SOLVED 3

extern unsigned char puzzle_request; // below PUZZLES, or PUZZLE_NONE
extern unsigned char map_request; // a MAP_REQUEST_
extern int map_request_value;
extern unsigned char play_request; // a PLAY_REQUEST_
// last result of each puzzle's step function, initially zero
extern unsigned char puzzle_results[PUZZLES];

// clear requests after handling them. all handlers except play_request_apply
// require a task

// pause sound and count the puzzle in menus_out until it ends
void puzzle_run(void);
// wait for MAIN_BOX and other message windows to close
void map_request_run(void);
// save the player and map. SAVE_REQUEST_WITH_SCREEN also opens the save screen
void save_request_run(void);
// defer changes to map_state and play_over_kind while play is on hold
void play_request_apply(void);

#endif
