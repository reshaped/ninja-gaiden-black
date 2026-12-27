// the map task coordinates play, scenes and transitions. map.c shares the state
// declared here
#ifndef MAP_MAP_H
#define MAP_MAP_H

struct TaskListEntry;

#define MAP_NONE 0x200 // all valid map IDs are lower

// normal play requires a state below MAP_STATE_OVER. loading a scene or the
// other frame's map also leaves the state at MAP_STATE_NONE
#define MAP_STATE_NONE 0
#define MAP_STATE_STARTING 1 // loading map files
// lasts one step
#define MAP_STATE_STARTED 2
#define MAP_STATE_RUNNING 3
#define MAP_STATE_OVER 0x80 // game over
#define MAP_STATE_CLEARED 0x81

#define PLAY_TASKS_UNSTARTED 0
#define PLAY_TASKS_RUNNING 1
#define PLAY_TASKS_HELD 2 // paused by a load, scene or menu
#define PLAY_TASKS_3 3 // treated as held, never set

extern unsigned char map_state; // a MAP_STATE_
#ifdef __cplusplus
extern "C" {
#endif
extern unsigned short map_current; // the map being played, or MAP_NONE
// the scene to start at the next step, or SCENE_NONE (scene/scene.h)
extern unsigned short scene_pending;
// the map map_pending_step is to start, or MAP_NONE
extern unsigned short map_pending;
// allow the disconnected controller notice between steps of play and while a
// menu waits for input
extern unsigned char pad_notice_allowed_in_play;
#ifdef __cplusplus
}
#endif
// requested map for the next step. requests for the current map are ignored
extern unsigned short map_next;
// use STAGE_ID_NONE for the default starting stage
extern unsigned short map_next_stage;
// set while updating events, rooms or streaming
extern unsigned char map_updating;
// map_current at the last map_step_end, or MAP_NONE after play's reset
extern unsigned short map_seen;
// delay the chapter and install prompts until the last archive finishes
// copying. if there's nothing to copy, wait for the stages to load
extern unsigned char install_waiting;

#define PLAY_TASKS 10
#ifdef __cplusplus
// a null function terminates the list of tasks paused together
extern TaskListEntry play_tasks[PLAY_TASKS];
#endif
extern unsigned char play_hold; // a PLAY_TASKS_ state
// steps since map_change or reset. following a link preserves the count. skip
// paused steps when tasks are held or play_menu_out is set
extern int play_steps;

// start play and run the main loop. never returns
void map_task(void);
#ifdef NGB_ARM64
void map_task_loop(void);
#endif
// outside gameplay, including the title screen, start play tasks and keep them
// on hold while running map_pending_step. never returns
void map_pending_task(void);
// update rooms and streaming during scenes. otherwise update streaming, start
// the pending map and then the pending scene. requires a task
void map_pending_step(void);
// update the utility drive cache for the saved player, chapter or mission map.
// runs on a task. if any archives need copying, wait for the player to dismiss
// the install screen and read from the copies afterward
void install_sync(void);

#endif
