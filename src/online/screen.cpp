// online screen states and the page, button bar and notice for each

#include <winbase.h>
#include <xbox.h>
#include "file/pointer_word.h"
#include "file/block.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/mode.h"
#include "input/pad.h"
#include "menu/banner.h"
#include "menu/front_end.h"
#include "menu/level.h"
#include "menu/tween.h"
#include "online/live.h"
#include "online/logon_screen.h"
#include "online/rankings.h"
#include "online/screen.h"
#include "save/save_file.h"
#include "save/system_save.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "stage/piece/flakes.h"
#include "system/task.h"
#include "text/texts.h"
#include "ui/notice.h"

// the values of online_screen_state. nothing enters the others
#define ONLINE_SCREEN_FIRST 0
#define ONLINE_SCREEN_LOGON 1
#define ONLINE_SCREEN_RANKINGS 6
#define ONLINE_SCREEN_STATES 10

// online_screen_session values above SESSION_IDLE indicate a failure. wait for
// the player to acknowledge it before advancing the screen
#define SESSION_RUNNING 0
#define SESSION_IDLE 1
#define SESSION_LOST 2
#define SESSION_UNLINKED 3 // the link is down, or online_start failed

#define FADE_STEPS 20 // of the fade in, and of the fade out

// the texts of the bars and the notices, in ONLINE_TEXT_GROUP
#define USERS_BAR_TEXT_ID 2
#define NEW_ACCOUNT_BAR_TEXT_ID 3
#define NEW_ACCOUNT_NOTICE_TEXT_ID 4
#define PASSCODE_BAR_TEXT_ID 5
#define PASSCODE_WRONG_NOTICE_TEXT_ID 6
// the notices of a failure, by its ONLINE_STATUS_ kind. the kinds not here have
// FAILED_NOTICE_TEXT_ID
#define UPDATE_NOTICE_TEXT_ID 8
#define BUSY_NOTICE_TEXT_ID 9
#define DUPLICATE_LOGON_NOTICE_TEXT_ID 0xa
#define ACCOUNT_NOTICE_TEXT_ID 0xb
#define INVALID_USER_NOTICE_TEXT_ID 0xd
#define USER_HAS_MESSAGE_NOTICE_TEXT_ID 0xe
#define FAILED_NOTICE_TEXT_ID 7
#define READ_FAILED_NOTICE_TEXT_ID 0x1e
#define POST_FAILED_NOTICE_TEXT_ID 0x1f
#define CONNECT_TO_POST_NOTICE_TEXT_ID 0x23
#define OFFLINE_NOTICE_TEXT_ID 0x24
#define BOARDS_BAR_TEXT_ID 0x25

struct Date {
    unsigned short year;
    unsigned char month;
    unsigned char day;
    unsigned int number; // the date's digits, as 20040302
};
typedef void (*OnlineScreenHandler)(void);
// what a state runs. update runs each step, unless the session has failed
struct OnlineScreenHandlers {
    OnlineScreenHandler start;
    OnlineScreenHandler update;
    OnlineScreenHandler end;
};

void online_screen_step(void);
void online_screen_start(void);
void online_screen_state_run(void);
void online_status_respond(void);
void online_screen_first_update(void);
void online_screen_logon_start(void);
void online_screen_logon_update(void);
void logon_day_keep(void);
void online_screen_rankings_start(void);
void online_screen_rankings_update(void);
void online_screen_rankings_end(void);
void online_screen_offline_step(void);
void online_records_show(float alpha);
void online_logon_records_set(void);
void online_rankings_records_set(void);
void online_records_draw(float alpha);
void online_records_show_offline(void);

OnlineScreenHandlers online_screen_handlers[ONLINE_SCREEN_STATES] = {
    {nothing, online_screen_first_update, nothing},
    {online_screen_logon_start, online_screen_logon_update, nothing},
    {nothing, nothing, nothing},
    {nothing, nothing, nothing},
    {nothing, nothing, nothing},
    {nothing, nothing, nothing},
    {online_screen_rankings_start, online_screen_rankings_update,
     online_screen_rankings_end},
    {nothing, nothing, nothing},
    {nothing, nothing, nothing},
    {nothing, nothing, nothing},
};

signed char rankings_leaderboard_before;

signed char rankings_chosen_before; // nothing reads it

signed char rankings_cursor;

signed char rankings_cursor_before;

LD_LAUNCH_DASHBOARD dashboard_launch;

int logon_state;

int logon_state_back;

int logon_chosen;

int logon_cursor;

// the page, the bar and the notice have three records each. a step builds one
// in _built. its hand-over copies it to _shown, to be drawn, and counts it in
// _handed. _before keeps _shown for the next step
OnlineMessage online_notice_built;

OnlinePage online_page_shown;

OnlineMessage online_notice_shown;

int online_bar_handed;

OnlinePage online_page_before;

OnlineMessage online_bar_built;

OnlineMessage online_notice_before;

OnlinePage online_page_built;

int online_notice_handed;

OnlineMessage online_bar_shown;

int online_page_handed;

OnlineMessage online_bar_before;

char online_screen_state; // an ONLINE_SCREEN_ state

char online_screen_state_next;

unsigned char dat_d52903; // nothing writes it

unsigned char unread_d52904; // a copy of dat_d52903

unsigned char online_screen_session; // a SESSION_ value

char rankings_reopen;

// 1 when online_screen_start has read the system save. nothing reads it
unsigned char online_system_save_read;

unsigned char unread_d5290c;

int posted_emblem;

// the day a user was last logged on. nothing reads it
Date logon_day;

unsigned char online_screen_offline;

unsigned char online_screen_exit;

int unread_d52954; // cleared as the screen starts

// remaining fade steps. the offline screen uses online_screen_fade_out as a
// hold timer and leaves online_screen_fade_in unchanged
unsigned char online_screen_fade_in;

unsigned char online_screen_fade_out;

void online_screen_task(void)
{
    file_blocks_set_kept_in_range(
        (FileAddress)loaded_files[LOADED_PLAY_FILES].data,
        (FileAddress)loaded_files[LOADED_HEAP_HIGH].data, 0);
    load_queue_unload_range((FileAddress)loaded_files[LOADED_PLAY_FILES].data,
                            (FileAddress)loaded_files[LOADED_HEAP_HIGH].data);
    online_unload_start = (FileAddress)loaded_files[LOADED_PLAY_FILES].data;
    online_screen_start();
    online_screen_reset();
    online_page_built.cursor = 0;
    online_page_built.first = 0;
    online_page_built.flags = 0;
    for (;;) {
        if (online_screen_offline) {
            online_screen_offline_step();
        } else {
            online_screen_step();
        }
        task_leave(1);
    }
}

void online_screen_step(void)
{
    if (online_screen_fade_out) {
        online_records_draw(online_screen_fade_out * (1.0F / FADE_STEPS));
        if (--online_screen_fade_out == 0) {
            // @hack redundant: online_screen_offline is 0 here
            if (!online_screen_offline) {
                online_shut_down();
            }
            online_unload_start = 0;
            unread_d52951 = 0;
            online_screen_offline = 0;
            unread_d5290c = 0;
            online_choice = ONLINE_EXIT_BACK;
            online_level = ONLINE_LEVEL_NONE;
            menu_levels.levels[0].restore_item = 1;
        }
        return;
    }
    if (online_screen_fade_in) {
        online_screen_fade_in--;
    }
    float alpha = 1.0F - online_screen_fade_in * (1.0F / FADE_STEPS);
    online_screen_state_run();
    online_records_show(alpha);
}

#define ONLINE_BANNER_IMAGE 0x389
#define ONLINE_BANNER_INSET 0x73

// reread the system save, and start the session if the player has an emblem
void online_screen_start(void)
{
    online_screen_offline = 0;
    online_system_save_read =
        save_read(SAVE_FILE_TITLE, 0, &system_save, sizeof(system_save), 0, 0,
                  0) == SAVE_OK;
    if (system_save.emblem >= EMBLEMS) {
        online_screen_offline = 1;
    }
    if (!online_screen_offline) {
        BannerImages images = {ONLINE_BANNER_IMAGE, BANNER_BACK_IMAGE,
                               BANNER_BESIDE_IMAGE, BANNER_EDGE_IMAGE,
                               BANNER_INNER_EDGE_IMAGE};
        menu_banner_start(&images, ONLINE_BANNER_INSET);
        online_start();
    }
    music_play(FRONT_END_MUSIC);
    unread_d52954 = 0;
    online_screen_state_next = ONLINE_SCREEN_FIRST;
    online_screen_state = ONLINE_SCREEN_FIRST;
    rankings_reopen = 0;
    posted_emblem = 0;
    unread_d5290c = 0;
    online_screen_exit = 0;
    online_screen_fade_out = 0;
    // @hack redundant: online_screen_state_run stores the session again before
    // anything reads it
    online_screen_session = SESSION_LOST;
    online_screen_fade_in = FADE_STEPS;
}

// step the session, then run the state or answer the session's failure
void online_screen_state_run(void)
{
    online_step();
    int linked;
    if (!online_started) {
        goto unlinked;
    }
    if (!online_link) {
    unlinked:
        linked = 0;
    } else {
        linked = 1;
    }
    unsigned char session;
    switch (online_state_summary()) {
    case ONLINE_SUMMARY_READY:
    case ONLINE_SUMMARY_LOGON:
        // @bug logic: a lost link leaves online_status unchanged, reusing the
        // previous error message and response. after a duplicate logon the same
        // notice reappears and B does nothing
        session = linked ? SESSION_RUNNING : SESSION_UNLINKED;
        break;
    case ONLINE_SUMMARY_LOST:
        session = SESSION_LOST;
        break;
    default:
        session = SESSION_IDLE;
        break;
    }
    online_screen_session = session;
    online_screen_state_next = online_screen_state;
    if (session == SESSION_RUNNING || session == SESSION_IDLE) {
        online_screen_handlers[online_screen_state].update();
    } else {
        online_status_respond();
    }
    if (online_screen_state_next != online_screen_state) {
        online_screen_handlers[online_screen_state].end();
        online_screen_handlers[online_screen_state_next].start();
        online_screen_state = online_screen_state_next;
    }
    if (online_screen_exit) {
        online_screen_fade_out = FADE_STEPS;
        progress_state_fall(&menu_banner.progress.state);
    }
    unread_d52904 = dat_d52903;
}

// take the player's answer to a session lost or unlinked
void online_status_respond(void)
{
    // @hack spelling: each arm reads the pad itself. one read ahead of the arms
    // serves them all
    int pressed;
    switch (online_status_kind()) {
    case ONLINE_STATUS_BUSY:
        pressed = pads[player_pads[0]].pressed;
        if (pressed & (PAD_START | PAD_A)) {
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            online_logoff();
            online_screen_state_next = ONLINE_SCREEN_LOGON;
        } else if (pressed & (PAD_BACK | PAD_B)) {
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            // @hack redundant: online_logoff sets online_state again, here and
            // in each arm below
            online_state = online_state_back;
            online_logoff();
            online_screen_state_next = ONLINE_SCREEN_LOGON;
        }
        break;
    case ONLINE_STATUS_DUPLICATE_LOGON:
        pressed = pads[player_pads[0]].pressed;
        if (pressed & (PAD_START | PAD_A)) {
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            online_state = online_state_back;
            online_logoff();
            online_screen_state_next = ONLINE_SCREEN_LOGON;
        }
        break;
    case ONLINE_STATUS_INVALID_USER:
        pressed = pads[player_pads[0]].pressed;
        if (pressed & (PAD_START | PAD_A)) {
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            sound_system_stop();
            dashboard_launch.dwReason = XLD_LAUNCH_DASHBOARD_ACCOUNT_MANAGEMENT;
            dashboard_launch.dwContext = DASHBOARD_ACCOUNT_RECOVERY;
            dashboard_launch.dwParameter1 = 0;
            dashboard_launch.dwParameter2 = 0;
            XLaunchNewImageA(0, &dashboard_launch);
        } else if (pressed & (PAD_BACK | PAD_B)) {
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            online_state = online_state_back;
            online_logoff();
            online_screen_state_next = ONLINE_SCREEN_LOGON;
        }
        break;
    default:
        pressed = pads[player_pads[0]].pressed;
        if (pressed & (PAD_START | PAD_A)) {
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            sound_system_stop();
            dashboard_launch.dwReason =
                XLD_LAUNCH_DASHBOARD_NETWORK_CONFIGURATION;
            dashboard_launch.dwContext = DASHBOARD_NETWORK_TROUBLESHOOTER;
            dashboard_launch.dwParameter1 = 0;
            dashboard_launch.dwParameter2 = 0;
            XLaunchNewImageA(0, &dashboard_launch);
        } else if (pressed & (PAD_BACK | PAD_B)) {
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            online_state = online_state_back;
            online_logoff();
            online_screen_state_next = ONLINE_SCREEN_LOGON;
        }
        break;
    }
}

void online_screen_first_update(void)
{
    online_screen_state_next = ONLINE_SCREEN_LOGON;
}

void online_screen_logon_start(void)
{
    logon_state_back = LOGON_CHOOSING;
    logon_state = LOGON_CHOOSING;
    logon_chosen = 0;
    logon_cursor = 0;
}

void online_screen_logon_update(void)
{
    if (!online_screen_fade_in && logon_screen_step()) {
        logon_day_keep();
        online_screen_state_next = ONLINE_SCREEN_RANKINGS;
    }
}

void logon_day_keep(void)
{
    SYSTEMTIME now;
    GetSystemTime(&now);
    logon_day.year = now.wYear;
    logon_day.month = now.wMonth;
    logon_day.day = now.wDay;
    logon_day.number =
        (logon_day.year * 100 + logon_day.month) * 100 + logon_day.day;
}

void online_screen_rankings_start(void)
{
    rankings_open();
}

void online_screen_rankings_update(void)
{
    int going = 1;
    if (!rankings_step()) {
        going = 0;
    }
    rankings_cursor_before = rankings_cursor;
    rankings_leaderboard_before = rankings_leaderboard;
    rankings_chosen_before = rankings_chosen;
    if (!going) {
        online_screen_state_next = ONLINE_SCREEN_LOGON;
        online_logoff();
    }
}

void online_screen_rankings_end(void)
{
    rankings_request_free();
}

// a refused load reuses the message for a missing gamertag
#define GAMERTAG_NOT_FOUND_TEXT_ID 0x21

void online_load_refused_notice_start(void)
{
    notice_start(TEXT_ID(ONLINE_TEXT_GROUP, GAMERTAG_NOT_FOUND_TEXT_ID));
}

void online_screen_offline_step(void)
{
    if (online_screen_fade_out) {
        online_records_draw(1.0F);
        if (--online_screen_fade_out == 0) {
            // @hack redundant: online_screen_offline is 1 here
            if (!online_screen_offline) {
                online_shut_down();
            }
            online_unload_start = 0;
            unread_d52951 = 0;
            online_screen_offline = 0;
            unread_d5290c = 0;
            online_choice = online_screen_exit;
            online_level = ONLINE_LEVEL_NONE;
            menu_levels.levels[0].restore_item = 1;
        }
        return;
    }
    if (pads[player_pads[0]].pressed & (PAD_START | PAD_A)) {
        bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
        online_screen_exit = ONLINE_EXIT_OPTIONS;
    }
    if (pads[player_pads[0]].pressed & (PAD_BACK | PAD_B)) {
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        online_screen_exit = ONLINE_EXIT_BACK;
    }
    online_records_show_offline();
    if (online_screen_exit) {
        online_screen_fade_out = FADE_STEPS;
    }
}

void online_page_hand_over(const OnlinePage *page)
{
    online_page_handed++;
    OnlinePage *shown = &online_page_shown;
    *shown = *page;
}

void online_bar_hand_over(const OnlineMessage *bar)
{
    online_bar_handed++;
    OnlineMessage *shown = &online_bar_shown;
    *shown = *bar;
}

void online_notice_hand_over(const OnlineMessage *notice)
{
    online_notice_handed++;
    OnlineMessage *shown = &online_notice_shown;
    *shown = *notice;
}

// build and draw the current screen. a lost session or link keeps the previous
// bar and overlays an error notice
void online_records_show(float alpha)
{
    online_page_handed = 0;
    online_bar_handed = 0;
    online_notice_handed = 0;
    switch (online_screen_state) {
    case ONLINE_SCREEN_LOGON:
        online_logon_records_set();
        break;
    case ONLINE_SCREEN_RANKINGS:
        online_rankings_records_set();
        break;
    }
    if (online_screen_session > SESSION_IDLE) {
        switch (online_status_kind()) {
        case ONLINE_STATUS_BUSY:
            online_notice_built.text_id = BUSY_NOTICE_TEXT_ID;
            break;
        case ONLINE_STATUS_DUPLICATE_LOGON:
            online_notice_built.text_id = DUPLICATE_LOGON_NOTICE_TEXT_ID;
            break;
        case ONLINE_STATUS_INVALID_USER:
            online_notice_built.text_id = INVALID_USER_NOTICE_TEXT_ID;
            break;
        default:
            online_notice_built.text_id = FAILED_NOTICE_TEXT_ID;
            break;
        }
        online_bar_hand_over(&online_bar_before);
        online_notice_hand_over(&online_notice_built);
    }
    online_bar_shown.page_cursor = online_page_shown.cursor;
    online_bar_shown.page_first = online_page_shown.first;
    if (online_page_handed) {
        online_page_draw(&online_page_shown, alpha);
    }
    if (online_bar_handed) {
        online_bar_draw(&online_bar_shown, alpha);
    }
    if (online_notice_handed) {
        online_notice_draw(&online_notice_shown);
    }
    online_page_before = online_page_shown;
    online_bar_before = online_bar_shown;
    online_notice_before = online_notice_shown;
}

// build the logon's page, bar and notice
void online_logon_records_set(void)
{
    online_page_built.flags = 0;
    online_bar_built.caption_shown = 1;
    switch (online_state) {
    case ONLINE_IDLE:
        switch (logon_state) {
        case LOGON_KEPT_ASKING:
            online_page_built.kind = ONLINE_PAGE_BLANK;
            online_bar_built.page_kind = ONLINE_PAGE_BLANK;
            online_page_built.first = 0;
            online_page_built.cursor = 0;
            online_bar_built.text_id = 0;
            online_notice_built.text_id = CONNECT_TO_POST_NOTICE_TEXT_ID;
            online_page_hand_over(&online_page_built);
            online_bar_hand_over(&online_bar_built);
            online_notice_hand_over(&online_notice_built);
            return;
        case LOGON_NEW_ACCOUNT:
            online_page_built.rows = 0;
            online_page_built.kind = ONLINE_PAGE_USERS;
            online_bar_built.page_kind = ONLINE_PAGE_USERS;
            online_notice_built.text_id = NEW_ACCOUNT_NOTICE_TEXT_ID;
            online_page_hand_over(&online_page_built);
            online_notice_hand_over(&online_notice_built);
            return;
        case LOGON_PASSCODE:
            online_page_built.kind = ONLINE_PAGE_PASSCODE;
            online_page_built.chosen = logon_chosen;
            online_page_built.cursor = logon_passcode_count;
            online_page_built.rows = XONLINE_PASSCODE_LENGTH;
            online_bar_built.page_kind = ONLINE_PAGE_PASSCODE;
            online_bar_built.text_id = PASSCODE_BAR_TEXT_ID;
            online_page_hand_over(&online_page_built);
            online_bar_hand_over(&online_bar_built);
            return;
        case LOGON_PASSCODE_WRONG:
            online_page_built.kind = ONLINE_PAGE_BLANK;
            online_page_built.chosen = logon_chosen;
            online_page_built.cursor = logon_passcode_count;
            online_page_built.rows = XONLINE_PASSCODE_LENGTH;
            online_bar_built.page_kind = ONLINE_PAGE_PASSCODE;
            online_bar_built.text_id = 0;
            online_bar_built.caption_shown = 0;
            online_notice_built.text_id = PASSCODE_WRONG_NOTICE_TEXT_ID;
            online_page_hand_over(&online_page_built);
            online_bar_hand_over(&online_bar_built);
            online_notice_hand_over(&online_notice_built);
            return;
        default:
            // past the first page, the cursor stays on the last row shown
            online_page_built.kind = ONLINE_PAGE_USERS;
            // @hack redundant: online_user_count + 1 already covers an empty
            // user list
            online_page_built.rows = SHORT_VALUE(
                unsigned int, online_user_count ? online_user_count + 1 : 1);
            online_page_built.cursor = logon_cursor;
            // @hack type: the cursor compared unsigned
            online_page_built.first =
                (unsigned int)logon_cursor >= USERS_PAGE_ROWS
                    ? logon_cursor - (USERS_PAGE_ROWS - 1)
                    : 0;
            online_bar_built.page_kind = ONLINE_PAGE_USERS;
            online_bar_built.text_id = logon_cursor == online_user_count
                                           ? NEW_ACCOUNT_BAR_TEXT_ID
                                           : USERS_BAR_TEXT_ID;
            online_page_hand_over(&online_page_built);
            online_bar_hand_over(&online_bar_built);
            return;
        }
    case ONLINE_LOGGING_ON:
    case ONLINE_SERVICES:
    case ONLINE_LOGGED_ON:
        online_page_built.kind = ONLINE_PAGE_PASSCODE;
        online_page_built.chosen = logon_chosen;
        online_page_built.flags = ONLINE_PAGE_BUSY;
        online_page_built.cursor = XONLINE_PASSCODE_LENGTH;
        online_page_built.rows = XONLINE_PASSCODE_LENGTH;
        online_bar_built.page_kind = ONLINE_PAGE_PASSCODE;
        online_bar_built.caption_shown = 0;
        online_bar_built.text_id = 0;
        online_page_hand_over(&online_page_built);
        online_bar_hand_over(&online_bar_built);
        return;
    case ONLINE_LOGON_FAILED:
    case ONLINE_USER_RESULT:
        online_bar_built.caption_shown = 0;
        if (online_screen_session != SESSION_UNLINKED) {
            // @hack spelling: every arm spells out the whole page setup. the
            // arms could choose only the page kind and notice, then share one
            // copy of the rest
            switch (online_status_kind()) {
            case ONLINE_STATUS_UPDATE:
                online_page_built.kind = ONLINE_PAGE_BLANK;
                online_page_built.chosen = logon_chosen;
                online_page_built.cursor = logon_passcode_count;
                online_page_built.rows = XONLINE_PASSCODE_LENGTH;
                online_bar_built.page_kind = ONLINE_PAGE_PASSCODE;
                online_bar_built.text_id = 0;
                online_notice_built.text_id = UPDATE_NOTICE_TEXT_ID;
                online_page_hand_over(&online_page_built);
                online_bar_hand_over(&online_bar_built);
                online_notice_hand_over(&online_notice_built);
                return;
            case ONLINE_STATUS_BUSY:
                online_page_built.kind = ONLINE_PAGE_BLANK;
                online_page_built.chosen = logon_chosen;
                online_page_built.cursor = logon_passcode_count;
                online_page_built.rows = XONLINE_PASSCODE_LENGTH;
                online_bar_built.page_kind = ONLINE_PAGE_PASSCODE;
                online_bar_built.text_id = 0;
                online_notice_built.text_id = BUSY_NOTICE_TEXT_ID;
                online_page_hand_over(&online_page_built);
                online_bar_hand_over(&online_bar_built);
                online_notice_hand_over(&online_notice_built);
                return;
            case ONLINE_STATUS_DUPLICATE_LOGON:
                online_page_built.kind = ONLINE_PAGE_BLANK;
                online_page_built.chosen = logon_chosen;
                online_page_built.cursor = logon_passcode_count;
                online_page_built.rows = XONLINE_PASSCODE_LENGTH;
                online_bar_built.page_kind = ONLINE_PAGE_PASSCODE;
                online_bar_built.text_id = 0;
                online_notice_built.text_id = DUPLICATE_LOGON_NOTICE_TEXT_ID;
                online_page_hand_over(&online_page_built);
                online_bar_hand_over(&online_bar_built);
                online_notice_hand_over(&online_notice_built);
                return;
            case ONLINE_STATUS_INVALID_USER:
                online_page_built.kind = ONLINE_PAGE_BLANK;
                online_page_built.chosen = logon_chosen;
                online_page_built.cursor = logon_passcode_count;
                online_page_built.rows = XONLINE_PASSCODE_LENGTH;
                online_bar_built.page_kind = ONLINE_PAGE_PASSCODE;
                online_bar_built.text_id = 0;
                online_notice_built.text_id = INVALID_USER_NOTICE_TEXT_ID;
                online_page_hand_over(&online_page_built);
                online_bar_hand_over(&online_bar_built);
                online_notice_hand_over(&online_notice_built);
                return;
            case ONLINE_STATUS_ACCOUNT:
                online_page_built.kind = ONLINE_PAGE_PASSCODE;
                online_page_built.chosen = logon_chosen;
                online_page_built.cursor = logon_passcode_count;
                online_page_built.rows = XONLINE_PASSCODE_LENGTH;
                online_bar_built.page_kind = ONLINE_PAGE_PASSCODE;
                online_bar_built.text_id = 0;
                online_notice_built.text_id = ACCOUNT_NOTICE_TEXT_ID;
                online_page_hand_over(&online_page_built);
                online_bar_hand_over(&online_bar_built);
                online_notice_hand_over(&online_notice_built);
                return;
            case ONLINE_STATUS_MESSAGE:
                online_page_built.kind = ONLINE_PAGE_PASSCODE;
                online_page_built.chosen = logon_chosen;
                online_page_built.cursor = logon_passcode_count;
                online_page_built.rows = XONLINE_PASSCODE_LENGTH;
                online_bar_built.page_kind = ONLINE_PAGE_PASSCODE;
                online_bar_built.text_id = 0;
                online_notice_built.text_id = USER_HAS_MESSAGE_NOTICE_TEXT_ID;
                online_page_hand_over(&online_page_built);
                online_bar_hand_over(&online_bar_built);
                online_notice_hand_over(&online_notice_built);
                return;
            default:
                online_page_built.kind = ONLINE_PAGE_BLANK;
                online_page_built.chosen = logon_chosen;
                online_page_built.cursor = logon_passcode_count;
                online_page_built.rows = XONLINE_PASSCODE_LENGTH;
                online_bar_built.page_kind = ONLINE_PAGE_PASSCODE;
                online_bar_built.text_id = 0;
                online_notice_built.text_id = FAILED_NOTICE_TEXT_ID;
                online_page_hand_over(&online_page_built);
                online_bar_hand_over(&online_bar_built);
                online_notice_hand_over(&online_notice_built);
                return;
            }
        }
        // online_records_show adds the bar and the notice
        online_page_hand_over(&online_page_before);
        return;
    case ONLINE_READY:
        online_bar_built.caption_shown = 0;
        return;
    }
}

// build the rankings' page and bar, and the notice of a request that failed
void online_rankings_records_set(void)
{
    online_bar_built.caption_shown = 1;
    switch (rankings_screen) {
    case RANKINGS_CHOOSING:
        online_page_built.flags = 0;
        online_page_built.cursor = rankings_cursor;
        online_page_built.rows = rankings_choice_rows;
        // keep the cursor one row above the bottom. the board list is too short
        // to reach this branch
        if (rankings_cursor >= BOARDS_PAGE_ROWS - 1) {
            online_page_built.first = rankings_cursor - (BOARDS_PAGE_ROWS - 2);
            if (online_page_built.rows - online_page_built.first <
                BOARDS_PAGE_ROWS) {
                // @hack type: rows is compared in 64 bits. rows <
                // BOARDS_PAGE_ROWS could replace that comparison
                if ((int)((__int64)(unsigned __int64)online_page_built.rows -
                          BOARDS_PAGE_ROWS) < 0) {
                    online_page_built.first = 0;
                } else {
                    online_page_built.first =
                        online_page_built.rows - BOARDS_PAGE_ROWS;
                }
            }
        } else {
            online_page_built.first = 0;
        }
        online_page_built.kind = ONLINE_PAGE_BOARDS;
        online_bar_built.page_kind = ONLINE_PAGE_BOARDS;
        online_page_hand_over(&online_page_built);
        online_bar_built.text_id = BOARDS_BAR_TEXT_ID;
        online_bar_hand_over(&online_bar_built);
        break;
    case RANKINGS_PAGING:
        if (rankings_purpose_pending == 0 &&
            rankings_purpose != RANKINGS_FOR_POST &&
            rankings_status == RANKINGS_STATUS_READ) {
            online_page_built.rows = rankings_returned;
            online_page_built.flags = 0;
        } else {
            online_page_built.rows = 0;
            online_page_built.flags = ONLINE_PAGE_BUSY;
        }
        online_page_built.first = 0;
        online_page_built.kind = ONLINE_PAGE_RANKS;
        online_page_hand_over(&online_page_built);
        break;
    }
    switch (online_state) {
    case ONLINE_READY:
    case ONLINE_ROWS_READING:
    case ONLINE_STATS_READING:
    case ONLINE_ROWS_READ:
    case ONLINE_POSTING:
    case ONLINE_POSTED:
        return;
    case ONLINE_ROWS_FAILED:
    case ONLINE_STATS_FAILED:
        if (online_status_kind() == ONLINE_STATUS_NO_ROW) {
            return;
        }
        online_notice_built.text_id = READ_FAILED_NOTICE_TEXT_ID;
        online_notice_hand_over(&online_notice_built);
        return;
    case ONLINE_POST_FAILED:
        online_notice_built.text_id = POST_FAILED_NOTICE_TEXT_ID;
        online_notice_hand_over(&online_notice_built);
        return;
    default:
        online_notice_built.text_id = READ_FAILED_NOTICE_TEXT_ID;
        online_notice_hand_over(&online_notice_built);
        return;
    }
}

// redraw the last page and bar during the exit fade
void online_records_draw(float alpha)
{
    online_bar_shown.page_cursor = online_page_shown.cursor;
    online_bar_shown.page_first = online_page_shown.first;
    if (online_page_handed) {
        online_page_draw(&online_page_shown, alpha);
    }
    if (online_bar_handed) {
        online_bar_draw(&online_bar_shown, alpha);
    }
    if (online_notice_handed) {
        online_notice_draw(&online_notice_shown);
    }
}

void online_records_show_offline(void)
{
    online_page_handed = 0;
    online_bar_handed = 0;
    online_notice_handed = 0;
    online_page_built.kind = ONLINE_PAGE_BLANK;
    online_page_built.flags = 0;
    online_page_built.first = 0;
    online_page_built.cursor = 0;
    online_bar_built.page_kind = ONLINE_PAGE_BLANK;
    online_page_hand_over(&online_page_built);
    online_bar_built.text_id = 0;
    online_bar_built.caption_shown = 0;
    online_bar_hand_over(&online_bar_built);
    online_notice_built.text_id = OFFLINE_NOTICE_TEXT_ID;
    online_notice_hand_over(&online_notice_built);
    online_bar_shown.page_cursor = online_page_shown.cursor;
    online_bar_shown.page_first = online_page_shown.first;
    if (online_page_handed) {
        online_page_draw(&online_page_shown, 1.0F);
    }
    if (online_bar_handed) {
        online_bar_draw(&online_bar_shown, 1.0F);
    }
    if (online_notice_handed) {
        online_notice_draw(&online_notice_shown);
    }
    online_page_before = online_page_shown;
    online_bar_before = online_bar_shown;
    online_notice_before = online_notice_shown;
}
