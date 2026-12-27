// save event state and placement commands between visits to a map
#ifndef MAP_MEMORY_H
#define MAP_MEMORY_H
#include "event/event.h"

struct MapPlacement;

// one slot per entry in the data file's map list. the list length goes
// unchecked. unlisted maps have no saved state
#define MAP_MEMORIES 36
#define MAP_MEMORY_PLACEMENTS 0x100

struct MapMemory {
    // command offsets in placement order
    int placement_commands[MAP_MEMORY_PLACEMENTS];
    // action, elapsed and held steps for kept_event, or -1. unused
    int event_steps[3];
    short kept_event; // an event's index, or EVENTS for none
    char used; // set once it holds a map's state
    char mark_box_list;
    char event_states[EVENTS]; // an EVENT_ each
};

// save and restore assume nine words per placement. a chapter test adds a
// tenth, shifting subsequent reads and writes past the section. neither stops
// at MAP_MEMORY_PLACEMENTS

// save events, mark_box_list and placements. reset kept_event
void map_memory_save(unsigned short map);
// record EVENT_TESTING for events with saved_testing. live states stay
// unchanged
void map_memory_mark_events(unsigned short map);
// resume a testing or running event in EVENT_TESTING
void map_memory_keep_event(unsigned short map, unsigned short event);
// restore events and mark_box_list if saved
void map_memory_restore_events(unsigned short map);
// restore saved command offsets. placements may be null
void map_memory_restore_placements(unsigned short map,
                                   MapPlacement *placements);

#endif
