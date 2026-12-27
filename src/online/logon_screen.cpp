// the logon screen's steps, and online_logoff of online/live.h

#include <xbox.h>
#include <xinput.h>
#include <xonline.h>
#include "input/pad.h"
#include "menu/level.h"
#include "online/live.h"
#include "online/logon_screen.h"
#include "online/screen.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "online/logon_screen/values.inc"

void logon_user_keep(void);

extern const unsigned short title_update_data = TITLE_UPDATE_DATA;

// logon_cursor as the last step left it
int logon_cursor_before;

// each a copy of logon_chosen that nothing reads
int logon_passcode_user;
int logon_passcode_wrong_user;
int logon_waiting_user;
int logon_status_user;

unsigned char logon_passcode_count;

XUID logon_xuid_kept; // the user last logged on, for LOGON_KEPT_ASKING

// the presses entered so far, each one PAD_ button
unsigned int passcode_entered[XONLINE_PASSCODE_LENGTH];

unsigned char passcode_entered_count;

OnlineIdentity online_identity;

// move *chosen over the users and the line for a new account after them. a user
// without a passcode is logged on at once. it returns the next logon_state
int logon_user_choose(unsigned char port, int *chosen)
{
    DWORD insertions;
    DWORD removals;
    if (XGetDeviceChanges(XDEVICE_TYPE_MEMORY_UNIT, &insertions, &removals)) {
        XOnlineGetUsers(online_users, &online_user_count);
    }
    int count = online_user_count;
    int repeated = pads[port].repeated;
    int down = 0;
    int up = 0;
    if ((repeated & PAD_UP) || (repeated & PAD_LEFT_STICK_UP)) {
        up = 1;
    } else if ((repeated & PAD_DOWN) || (repeated & PAD_LEFT_STICK_DOWN)) {
        down = 1;
    }
    int at = *chosen - up + down;
    if (at > count) {
        at = count;
    } else {
        at = at < 0 ? 0 : at;
    }
    *chosen = at;
    if ((up || down) && at != logon_cursor_before) {
        bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
    }
    int pressed = pads[port].pressed;
    // @hack spelling: three returns each store logon_cursor. one store after an
    // else if covers them
    if (pressed & (PAD_START | PAD_A)) {
        int next;
        if (*chosen == count) {
            next = LOGON_NEW_ACCOUNT;
        } else if (online_user_passcode_matches(*chosen, 0)) {
            online_logon(*chosen, port);
            next = LOGON_WAITING;
        } else {
            next = LOGON_PASSCODE;
        }
        bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
        logon_cursor = *chosen;
        return next;
    }
    if (pressed & PAD_B) {
        online_screen_exit = ONLINE_EXIT_BACK;
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        logon_cursor = *chosen;
        return LOGON_CHOOSING;
    }
    logon_cursor = *chosen;
    return LOGON_CHOOSING;
}

// ask to log on the user kept. one no longer in online_users makes *chosen -1,
// and A or START then goes to LOGON_PASSCODE
int logon_kept_ask(unsigned char port, int *chosen)
{
    DWORD insertions;
    DWORD removals;
    int next = LOGON_KEPT_ASKING;
    if (XGetDeviceChanges(XDEVICE_TYPE_MEMORY_UNIT, &insertions, &removals)) {
        XOnlineGetUsers(online_users, &online_user_count);
    }
    *chosen = online_user_find(&logon_xuid_kept);
    int pressed = pads[port].pressed;
    if (pressed & (PAD_START | PAD_A)) {
        if (online_user_passcode_matches(*chosen, 0)) {
            online_logon(*chosen, port);
            next = LOGON_WAITING;
        } else {
            next = LOGON_PASSCODE;
        }
        bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
    } else if (pressed & PAD_B) {
        online_screen_exit = ONLINE_EXIT_BACK;
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
    }
    logon_cursor = *chosen;
    return next;
}

int logon_new_account(unsigned char port)
{
    if (pads[port].pressed & (PAD_START | PAD_A)) {
        bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
        sound_system_stop();
        dashboard_launch.dwReason = XLD_LAUNCH_DASHBOARD_NEW_ACCOUNT_SIGNUP;
        dashboard_launch.dwContext = 0;
        dashboard_launch.dwParameter1 = 0;
        dashboard_launch.dwParameter2 = 0;
        XLaunchNewImageA(0, &dashboard_launch);
    }
    if (pads[port].pressed & (PAD_BACK | PAD_B)) {
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        return LOGON_CHOOSING;
    }
    return LOGON_NEW_ACCOUNT;
}

// buttons accepted on the entry screen. a stored passcode can also contain
// black or white
#define PASSCODE_BUTTONS                                                       \
    (PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT | PAD_X | PAD_Y |                \
     PAD_LEFT_TRIGGER | PAD_RIGHT_TRIGGER)
#define PASSCODE_PRESS_SOUND 5

int logon_passcode_enter(unsigned char port, int user)
{
    int next = LOGON_PASSCODE;
    int pressed = pads[port].pressed;
    // @bug logic: nothing zeroes passcode_entered_count as the logon screen
    // starts. a restart of the game in the middle of a passcode can leave
    // presses counted. the next passcode is then tried with them in its first
    // places
    if (pressed & (PAD_BACK | PAD_B)) {
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        if (!passcode_entered_count) {
            next = logon_state_back;
        } else {
            passcode_entered_count--;
        }
    } else {
        // two buttons pressed in one step count as none
        unsigned int button = pressed & PASSCODE_BUTTONS;
        switch (button) {
        case PAD_UP:
        case PAD_DOWN:
        case PAD_LEFT:
        case PAD_RIGHT:
        case PAD_X:
        case PAD_Y:
        case PAD_LEFT_TRIGGER:
        case PAD_RIGHT_TRIGGER:
            passcode_entered[passcode_entered_count++] = button;
            bank_sound_start(PASSCODE_PRESS_SOUND, SOUND_NO_UNIT);
            break;
        }
        if (passcode_entered_count == XONLINE_PASSCODE_LENGTH) {
            if (online_user_passcode_matches(user, passcode_entered)) {
                online_logon(user, port);
                next = LOGON_WAITING;
            } else {
                next = LOGON_PASSCODE_WRONG;
            }
            passcode_entered_count = 0;
        }
    }
    logon_passcode_count = passcode_entered_count;
    logon_passcode_user = user;
    return next;
}

int logon_passcode_wrong(unsigned char port, int user)
{
    logon_passcode_wrong_user = user;
    if (pads[port].pressed & (PAD_BACK | PAD_B)) {
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        return LOGON_PASSCODE;
    }
    return LOGON_PASSCODE_WRONG;
}

// what the update is told. nothing here reads it
#define TITLE_UPDATE_CONTEXT 2

// handle the response to a failed logon or an individual user result. backing
// out of a user result continues logon because online_state_back is
// ONLINE_SERVICES
int logon_status_respond(unsigned char port, int user)
{
    int next = LOGON_WAITING;
    logon_status_user = user;
    int pressed;
    switch (online_status_kind()) {
    case ONLINE_STATUS_UPDATE:
        pressed = pads[port].pressed;
        if (pressed & (PAD_START | PAD_A)) {
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            sound_system_stop();
            online_title_update(TITLE_UPDATE_CONTEXT, &title_update_data,
                                sizeof(title_update_data));
        } else if (pressed & (PAD_BACK | PAD_B)) {
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            online_state = online_state_back;
            next = logon_state_back;
        }
        break;
    case ONLINE_STATUS_BUSY:
        pressed = pads[port].pressed;
        if (pressed & (PAD_START | PAD_A)) {
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            online_logon(user, port);
        } else if (pressed & (PAD_BACK | PAD_B)) {
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            online_state = online_state_back;
            next = logon_state_back;
        }
        break;
    case ONLINE_STATUS_DUPLICATE_LOGON:
        pressed = pads[port].pressed;
        if (pressed & (PAD_START | PAD_A)) {
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            online_state = online_state_back;
            next = logon_state_back;
        }
        break;
    case ONLINE_STATUS_ACCOUNT:
        pressed = pads[port].pressed;
        if (pressed & (PAD_START | PAD_A)) {
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            sound_system_stop();
            dashboard_launch.dwReason = XLD_LAUNCH_DASHBOARD_ACCOUNT_MANAGEMENT;
            dashboard_launch.dwContext = DASHBOARD_ACCOUNT_MESSAGES;
            dashboard_launch.dwParameter1 = 0;
            dashboard_launch.dwParameter2 = 0;
            XLaunchNewImageA(0, &dashboard_launch);
        }
        break;
    case ONLINE_STATUS_MESSAGE:
        pressed = pads[port].pressed;
        if (pressed & (PAD_START | PAD_A)) {
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            sound_system_stop();
            dashboard_launch.dwReason = XLD_LAUNCH_DASHBOARD_ACCOUNT_MANAGEMENT;
            dashboard_launch.dwContext = DASHBOARD_ACCOUNT_MESSAGES;
            dashboard_launch.dwParameter1 = 0;
            dashboard_launch.dwParameter2 = 0;
            XLaunchNewImageA(0, &dashboard_launch);
        } else if (pressed & (PAD_BACK | PAD_B)) {
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            online_state = online_state_back;
            next = logon_state_back;
        }
        break;
    case ONLINE_STATUS_INVALID_USER:
        pressed = pads[port].pressed;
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
            next = logon_state_back;
        }
        break;
    case ONLINE_STATUS_LOGON_BACK:
        pressed = pads[port].pressed;
        if (pressed & (PAD_START | PAD_A)) {
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            online_state = online_state_back;
            next = logon_state_back;
        }
        break;
    default:
        pressed = pads[port].pressed;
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
            next = logon_state_back;
        }
        break;
    }
    return next;
}

int logon_screen_step(void)
{
    // nothing reads it
    static int online_state_before = online_state;
    int result = 0;
    switch (online_state) {
    case ONLINE_IDLE:
        switch (logon_state) {
        case LOGON_NEW_ACCOUNT:
            logon_state = logon_new_account(player_pads[0]);
            break;
        case LOGON_KEPT_ASKING:
            logon_state = logon_kept_ask(player_pads[0], &logon_chosen);
            break;
        case LOGON_PASSCODE:
            logon_state = logon_passcode_enter(player_pads[0], logon_chosen);
            break;
        case LOGON_PASSCODE_WRONG:
            logon_state = logon_passcode_wrong(player_pads[0], logon_chosen);
            break;
        default:
            logon_state = logon_user_choose(player_pads[0], &logon_chosen);
            break;
        }
        break;
    case ONLINE_LOGGING_ON:
    case ONLINE_SERVICES:
    case ONLINE_LOGGED_ON:
        logon_waiting_user = logon_chosen;
        logon_state = LOGON_WAITING;
        break;
    case ONLINE_LOGON_FAILED:
    case ONLINE_USER_RESULT:
        logon_state = logon_status_respond(player_pads[0], logon_chosen);
        break;
    case ONLINE_READY:
        result = 1;
        logon_user_keep();
        break;
    }
    online_state_before = online_state;
    logon_cursor_before = logon_cursor;
    return result;
}

int online_state_summary(void)
{
    int result = ONLINE_SUMMARY_READY;
    switch (online_state) {
    case ONLINE_IDLE:
        result = ONLINE_SUMMARY_IDLE;
        break;
    case ONLINE_LOGGING_ON:
    case ONLINE_LOGON_FAILED:
    case ONLINE_USER_RESULT:
    case ONLINE_SERVICES:
    case ONLINE_LOGGED_ON:
        result = ONLINE_SUMMARY_LOGON;
        break;
    case ONLINE_LOST:
        result = ONLINE_SUMMARY_LOST;
        break;
    }
    return result;
}

void online_logoff(void)
{
    // @bug memory: a request's task stays open in stats_task when the session
    // is lost or unlinked during the request. the first request after the next
    // logon writes over the handle, and that task is never closed
    if (logon_task) {
        XOnlineTaskClose(logon_task);
        logon_task = 0;
    }
    online_logged_on = 0;
    online_state = ONLINE_IDLE;
    logon_users = 0;
    unread_447bb0 = -1;
}

void logon_user_keep(void)
{
    XONLINE_USER *user = online_logon_user();
    online_identity.xuid.qwUserID = user->xuid.qwUserID;
    logon_xuid_kept.qwUserID = online_identity.xuid.qwUserID;
    online_identity.xuid.dwUserFlags = user->xuid.dwUserFlags;
    logon_xuid_kept.dwUserFlags = online_identity.xuid.dwUserFlags;
    const char *name = online_logon_user_name();
    char *out = online_identity.name;
    for (int i = 0; i < XONLINE_GAMERTAG_SIZE; ++i, ++out) {
        *out = name[out - online_identity.name];
    }
    online_identity.name[XONLINE_GAMERTAG_SIZE - 1] = 0;
}
