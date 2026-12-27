// the logon screen: the player chooses one of the console's users, enters the
// user's passcode, and answers a logon that fails
#ifndef ONLINE_LOGON_SCREEN_H
#define ONLINE_LOGON_SCREEN_H

#include <xbox.h>
#include "online/live.h"

// the values of logon_state
#define LOGON_CHOOSING 0
// asks whether to leave for the dashboard, which makes the account
#define LOGON_NEW_ACCOUNT 1
// asks whether to log on the user last logged on. nothing enters it
#define LOGON_KEPT_ASKING 2
#define LOGON_PASSCODE 3
#define LOGON_PASSCODE_WRONG 4
// waits for the logon, or for the player to answer its failure
#define LOGON_WAITING 5

// what online_state_summary returns
#define ONLINE_SUMMARY_READY 0 // ONLINE_READY, or a request's state
#define ONLINE_SUMMARY_LOGON 1 // the logon runs, or has failed
#define ONLINE_SUMMARY_IDLE 2
#define ONLINE_SUMMARY_LOST 3

// the user last logged on, kept as online_state reaches ONLINE_READY
extern OnlineIdentity online_identity;
extern int logon_state;
// the state that backing out goes to. it is always LOGON_CHOOSING
extern int logon_state_back;
// the user chosen, an index of online_users. it is online_user_count while the
// line for a new account is chosen
extern int logon_chosen;
extern int logon_cursor; // the users page's copy of logon_chosen
// number of presses entered, 0 to 3. a restart leaves these presses in the next
// passcode
extern unsigned char logon_passcode_count;

// the dwContext of XLD_LAUNCH_DASHBOARD_NETWORK_CONFIGURATION
#define DASHBOARD_NETWORK_TROUBLESHOOTER 1
// the dwContext of XLD_LAUNCH_DASHBOARD_ACCOUNT_MANAGEMENT
#define DASHBOARD_ACCOUNT_MESSAGES 3
#define DASHBOARD_ACCOUNT_RECOVERY 4

// the launch data for a reboot into the dashboard, from the logon screen or the
// online screen
extern LD_LAUNCH_DASHBOARD dashboard_launch;

// take a step of the logon screen, with the pad of player_pads[0]. call
// online_step first. it returns 1 at ONLINE_READY, once a user is logged on,
// and 0 until then. when the player backs out of the choice of a user,
// online_screen_exit becomes ONLINE_EXIT_BACK
int logon_screen_step(void);
// the ONLINE_SUMMARY_ of online_state
int online_state_summary(void);

#endif
