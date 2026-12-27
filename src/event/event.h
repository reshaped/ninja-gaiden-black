// each map event tests conditions, runs action groups and repeats until spent
#ifndef EVENT_EVENT_H
#define EVENT_EVENT_H

#define EVENTS 0x380
#define EVENT_UNITS 64 // one selection flag per unit
#define EVENT_STAGES 5 // maximum stages per event
#define EVENT_STAGE_NONE 0xffff // free stage slot
#define EVENT_STEPS_NONE (-1) // stopped timer
#define EVENT_RUNS_ENDLESS (-1) // repeat indefinitely

// header words precede EVENT_CONDITIONS. each EVENT_AND or EVENT_OR
// combines the next condition group with the result so far. each
// EVENT_ACTIONS introduces a state word and an action group. EVENT_END
// terminates the event
#define EVENT_TESTS 0x82000001 // load the event as EVENT_TESTING
#define EVENT_RUNS 0x82000002 // then Event.runs
#define EVENT_RUNS_AT_DIFFICULTY 0x82000003 // difficulty and run count
#define EVENT_SAVED_TESTING 0x82000004 // set Event.saved_testing
#define EVENT_STAGE 0x82000005 // then a stage's id, to add to Event.stages
#define EVENT_CONDITIONS 0x82000006
#define EVENT_AND 0x82000007
#define EVENT_OR 0x82000008
#define EVENT_ACTIONS 0x82000056
#define EVENT_END 0x82000142

// the first word of each action group in the loaded map file holds its state
#define EVENT_GROUP_UNRUN 0
#define EVENT_GROUP_PENDING 1 // one or more actions need another step
#define EVENT_GROUP_DONE 2

// Event.state. an event loads idle unless its head has EVENT_TESTS
#define EVENT_IDLE 0 // until an action or a saved state changes it
#define EVENT_TESTING 1 // testing its conditions each step
#define EVENT_RUNNING 2 // running its actions each step
#define EVENT_SPENT 3 // its runs are over

#define CAPTION_TEXT_SLOT 4 // text_section_copy's slot for a caption

struct Event {
    int offset; // from map_file_base to its words, or 0 for no event
    unsigned int *conditions; // the first group of conditions
    unsigned int *actions; // the first group of actions, from its state
    // unpaused steps since the conditions passed. forcing EVENT_RUNNING
    // alone leaves this at EVENT_STEPS_NONE and timing actions wait
    unsigned int action_steps;
    // unpaused steps spent on matching stages, or EVENT_STEPS_NONE
    int spent_steps;
    // consecutive successes before CONDITION_HELD_STEPS
    unsigned int held_steps;
    // an empty list matches every stage. any free entry also matches a
    // player with no stage
    unsigned short stages[EVENT_STAGES];
    // the AI group CONDITION_COUNT_GROUP last set, or GROUP_NO_ID
    unsigned short count_group;
    unsigned char state; // EVENT_IDLE to EVENT_SPENT
    signed char runs; // how many runs spend it, or EVENT_RUNS_ENDLESS
    // set for map_memory_mark_events to save the event as EVENT_TESTING
    unsigned char saved_testing;
    // runs since idle or spent. endless counts wrap from 127 to -128
    signed char runs_done;
    // the final condition group supplies the action selection
    unsigned char selected[EVENT_UNITS];
};

extern Event events[EVENTS];
// a successful group with a pressed-button test consumes the player's presses
extern int event_pad_pressed;

// reset events and read the zero-terminated MAP_SECTION_EVENTS offsets.
// the list must be non-null and contain at most EVENTS entries
void events_load(const unsigned int *offsets);
// reset all action groups to EVENT_GROUP_UNRUN if present
void event_actions_reset(Event *event);
// skip while play_hold is PLAY_TASKS_HELD or PLAY_TASKS_3, or a play menu
// is open. otherwise run events in order until one activates a link.
// clear saved_game.shop_changed after the step
void events_run(void);

#endif
