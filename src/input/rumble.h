// each port plays two rumble patterns at once. the background advances silently
// until the foreground ends or moves out of range
#ifndef INPUT_RUMBLE_H
#define INPUT_RUMBLE_H

#define RUMBLE_TASK 17

#define RUMBLE_KINDS 638
#define RUMBLE_NONE 0x243 // ends immediately

// lower numbers have higher foreground priority
#define RUMBLE_PRIORITY_HIGHEST 0
#define RUMBLE_BACKGROUND 0xff

#define RUMBLE_NO_OWNER (-1)

// cancel both requests on every port
void rumble_requests_reset(void);
// play kind on the player's port. other ports are ignored. kind must be below
// RUMBLE_KINDS. RUMBLE_BACKGROUND replaces the background. a foreground request
// replaces one of equal or lower priority. looping patterns continue until
// replaced, reset or cancelled.
//
// owner is a unit index for rumble_requests_cancel, or RUMBLE_NO_OWNER.
//
// pass null for full speed. otherwise position must remain valid throughout
// playback. motor speeds fall with distance and halve in MOVE_CLASS_ALOFT. a
// pattern without a falloff entry is silent if given a position
void rumble_request_set(unsigned char port, unsigned short kind,
                        unsigned char priority, char owner,
                        const float *position);
// reset and cancel ignore ports outside 0 to PAD_PORTS - 1
void rumble_requests_reset_port(unsigned char port);
// cancel requests from this owner on this port
void rumble_requests_cancel(unsigned char port, char owner);
// stop the motors without cancelling requests. playback resumes next step
void rumble_stop_all(void);

// advance both patterns and update motor speeds once per step. never returns.
//
// attract mode suspends playback. in regular and mission play, play_hold or
// play_menu_out can suspend it except on the results and chapter screens.
// outside mission play, tasks_hold_for_load can suspend the task with the
// motors running for up to GAMEPAD_RUMBLE_STEPS.
//
// patterns advance even with vibration off. progressive scan movies double the
// duration of each beat.
//
// two bugs affect playback. a constant speed times out after
// GAMEPAD_RUMBLE_STEPS. the background falls silent for one step when the
// foreground ends
void rumble_task(void);

#endif
