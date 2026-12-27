// loading or saving a game updates the summary for its slot
#ifndef MENU_SAVE_SUMMARY_H
#define MENU_SAVE_SUMMARY_H

#include <stddef.h>
#include <winnt.h>

struct PageRequest;
struct SavedGame;

#define SAVE_SUMMARIES 30

// the states of a slot's summary
#define SAVE_SUMMARY_EMPTY 0
#define SAVE_SUMMARY_USED 1
#define SAVE_SUMMARY_FAILED 2 // its file failed to be read or written

#define SAVE_PICTURE_HALF_WIDTH 117.0F // in pixels
// row_images in saves_screen.cpp and the text callbacks in save_rows.cpp
// use the same order. mission saves replace the name with the chapter
#define SAVE_ROW_NAME 0
#define SAVE_ROW_VALUE 1
#define SAVE_ROW_TIME 2
#define SAVE_ROW_DIFFICULTY 3
#define SAVE_ROW_SCORE 4
#define SAVE_SUMMARY_ROWS 5
#define SAVE_ROW_WIDTH_MOST 237.0F // maximum text width in pixels
#define SAVE_ROW_DIVIDER_SCALE 2.921875F // scale_x of the line under a row

#define SAVE_NAME_IMAGE 0x2cd
#define SAVE_VALUE_IMAGE 0x2ce
#define SAVE_TIME_IMAGE 0x2cf
#define SAVE_DIFFICULTY_IMAGE 0x2d1
#define SAVE_SCORE_IMAGE 0x2d0
#define SAVE_ROW_MARK_IMAGE 0x2d4
#define SAVE_ROW_DIVIDER_IMAGE 0x2d7

#define SAVE_PICTURE_SIDE_IMAGE 0x2d9
#define SAVE_PICTURE_END_IMAGE 0x2da
#define SAVE_STORY_MARK_IMAGE 0x2e1
#define SAVE_WIDE_PICTURE_SCALE 0.8F // scale_x on a widescreen display

// a summary's draw orders, from the back. its picture is at
// SUMMARY_PICTURE_ORDER, and the picture's marks and border are over it
#define SUMMARY_SHADE_ORDER 0x1ba
#define SUMMARY_EDGE_ORDER 0x1bb
#define SUMMARY_ROW_ORDER 0x1c4
#define SUMMARY_PICTURE_ORDER 0x1c7

#define SUMMARY_SHADE_FADE 10 // the height of the shade's fades, in pixels

#define SAVE_DIFFICULTY_TEXT_ID 0x55 // for difficulty 0. the others follow

// SaveSummary.picture. the first SAVE_PICTURES are pictures of saved games
#define SAVE_PICTURES 0x36
// SAVE_VALUE_KIND_FIRST through SAVE_VALUE_KIND_LAST share this picture.
// mission saves also use it. EASIER_PLAY_INSTALL_LIST and CHAPTER_END
// take precedence
#define SAVE_PICTURE_CHAPTER 0x31
#define SAVE_PICTURE_FAILED 0xfd // for a state of SAVE_SUMMARY_FAILED
#define SAVE_PICTURE_EMPTY 0xff // what save_summary_reset sets
#define SAVE_PICTURE_NONE 0xffff

// the load and save screens display these fields from SavedGame
struct SaveSummary {
    // play time in steps. save_summary_fill uses the higher of the saved
    // time and slot_play_times[slot]. the front-end save screen and the
    // main menu's load screen always use the slot time on entry
    unsigned int play_time;
    int money; // nothing reads it
    unsigned int score;
    unsigned short health_max; // player_health_max_total
    unsigned short health; // player_health_total
    unsigned short points_max; // player_points_max
    unsigned short points; // player_points
    unsigned short slot_2_item; // player_slot_items[2], or ITEM_NONE
    unsigned short picture; // image index or SAVE_PICTURE_ sentinel
    unsigned short kind; // the low byte of install_list
    unsigned char variant; // kept_chapter_current, including CHAPTER_END
    unsigned char story_chapter;
    unsigned char state; // a SAVE_SUMMARY_ state
    unsigned char difficulty;
    unsigned char tournament; // or 0 for none
    char whole_game_ranked;
    char unk_20; // unk_1744f. nothing reads it
    char unk_21; // 1 once the summary is emptied. nothing reads it
    unsigned char chapter;
    unsigned char mode; // play_mode. PLAY_MODE_NONE shows as the story
    unsigned char row_position; // displayed as a one-based index
    char name[16]; // user_name
    char title[64]; // summary_title. nothing reads it
    char pad_75[3];
};
extern SaveSummary save_summaries[SAVE_SUMMARIES];

// fill the summary for slot < SAVE_SLOTS and mark it SAVE_SUMMARY_USED
void save_summary_fill(SavedGame *saved, SaveSummary *summary, int slot);
// reset to an empty slot with full meters and the game title
void save_summary_reset(SaveSummary *summary);
// mark every summary that isn't empty, and the first that is. nothing reads the
// marks
void save_summaries_mark(void);

// look up a picture by SaveSummary.kind, variant and mode. chapter is the
// saved chapter_current, not the mission index. return SAVE_PICTURE_NONE
// for an invalid list or chapter
unsigned short save_picture_index(unsigned short install_list,
                                  unsigned short chapter, char mode);
// load saves_picture_kept and three summary pictures into the item slots.
// window->items must be SAVE_SUMMARIES. on the last two rows the range
// starts at the penultimate summary and runs one past the array
void save_pictures_take(PageRequest *window);

// offset the summary by top pixels. all three draw functions clamp a used
// slot's difficulty to DIFFICULTY_TOP in the summary itself
void save_summary_draw(int top, SaveSummary *summary, float alpha);
// draw only summary's rows, with their values while it is used
void save_summary_rows_draw(int top, SaveSummary *summary, float alpha);
// the same, for a mode other than the story's
void save_summary_chapter_rows_draw(int top, SaveSummary *summary, float alpha);
// queue the shade behind the summaries. level is its strength, 0 to 1
void save_summary_shade_queue(float level);

// the names of a story's saved game, by variant and by picture
#define VARIANT_NAME_GROUP 0xe
#define PICTURE_NAME_GROUP 0x12

// return the row text or null if missing. supply a 256-byte buffer for
// values that need formatting
const char *save_summary_name_text(char *text, SaveSummary *summary);
const char *save_summary_value_text(char *text, SaveSummary *summary);
const char *save_summary_time_text(char *text, SaveSummary *summary);
// clamp summary->difficulty to DIFFICULTY_TOP before looking up the name
const char *save_summary_difficulty_text(char *text, SaveSummary *summary);
const char *save_summary_score_text(char *text, SaveSummary *summary);
// draw a row's text from its top left, narrowed to SAVE_ROW_WIDTH_MOST. it
// draws nothing while saves_text_shown is clear
void save_summary_value_draw(const char *text, short x, short y, float alpha,
                             int font);

// write time, in steps, into text as hours and minutes, at most 999 hours and
// 59 minutes. it returns text
WCHAR *play_time_text_wide(WCHAR *text, unsigned int time);

// return elapsed hours. cap the display at 999 hours and 59 minutes
inline unsigned short play_time_hours(unsigned short hours,
                                      unsigned short *minutes)
{
    if (hours > 999) {
        hours = 999;
        *minutes = 59;
    }
    return hours;
}

// return minutes, at most 59
inline unsigned short play_time_minutes(unsigned short minutes)
{
    if (minutes > 59) {
        minutes = 59;
    }
    return minutes;
}

#endif
