#include "event/event.h"
#include "game/world.h"
#include "map/data.h"
#include "map/file.h"
#include "map/memory.h"
#include "map/placement.h"
#include "map/play.h"
#include "save/saved_game.h"

void map_memory_save(unsigned short map)
{
    unsigned short place = data_map_index(map);
    if (place == MAP_NONE) {
        return;
    }
    MapMemory *memory = &saved_game.map_memories[place];
    memory->mark_box_list = mark_box_list;
    for (int i = 0; i < EVENTS; i++) {
        memory->event_states[i] = events[i].state;
    }
    memory->kept_event = EVENTS;
    memory->event_steps[0] = -1;
    memory->event_steps[1] = -1;
    memory->event_steps[2] = -1;
    MapPlacement *placements =
        (MapPlacement *)map_sections[MAP_SECTION_PLACEMENTS];
    int *word = &placements[0].commands;
    memory->placement_commands[0] = *word++;
    // @bug memory: nothing stops the copy at MAP_MEMORY_PLACEMENTS. a map of
    // more placements writes over event_steps and the fields after it, and
    // map_memory_restore_events then gives back placement words as events
    for (int i = 1; *word != PLACEMENT_TEST_END; i++) {
        // @bug memory: a placement that tests the chapter is ten words, not
        // nine. the walk is out of step after one, misses
        // PLACEMENT_TEST_END and runs on past the section
        word += PLACEMENT_HEAD_WORDS + PLACEMENT_BOX_WORDS;
        memory->placement_commands[i] = *word++;
    }
    memory->used = 1;
}

void map_memory_mark_events(unsigned short map)
{
    unsigned short place = data_map_index(map);
    if (place == MAP_NONE) {
        return;
    }
    MapMemory *memory = &saved_game.map_memories[place];
    for (int i = 0; i < EVENTS; i++) {
        if (events[i].saved_testing) {
            memory->event_states[i] = EVENT_TESTING;
        }
    }
}

void map_memory_keep_event(unsigned short map, unsigned short event)
{
    unsigned short place = data_map_index(map);
    if (place == MAP_NONE || event >= EVENTS) {
        return;
    }
    MapMemory *memory = &saved_game.map_memories[place];
    if (events[event].state == EVENT_RUNNING) {
        memory->kept_event = event;
        memory->event_steps[0] = events[event].action_steps;
        memory->event_steps[1] = events[event].spent_steps;
        memory->event_steps[2] = events[event].held_steps;
    } else {
        memory->kept_event = EVENTS;
        memory->event_steps[0] = -1;
        memory->event_steps[1] = -1;
        memory->event_steps[2] = -1;
    }
    if (events[event].state == EVENT_TESTING ||
        events[event].state == EVENT_RUNNING) {
        memory->event_states[event] = EVENT_TESTING;
    }
}

void map_memory_restore_events(unsigned short map)
{
    if (map >= MAP_NONE) {
        return;
    }
    unsigned short place = data_map_index(map);
    if (place == MAP_NONE) {
        return;
    }
    MapMemory *memory = &saved_game.map_memories[place];
    if (!memory->used) {
        return;
    }
    mark_box_list = memory->mark_box_list;
    for (int i = 0; i < EVENTS; i++) {
        events[i].state = memory->event_states[i];
    }
    memory->kept_event = EVENTS;
    memory->event_steps[0] = -1;
    memory->event_steps[1] = -1;
    memory->event_steps[2] = -1;
}

void map_memory_restore_placements(unsigned short map, MapPlacement *placements)
{
    if (!placements || map >= MAP_NONE) {
        return;
    }
    unsigned short place = data_map_index(map);
    if (place == MAP_NONE) {
        return;
    }
    MapMemory *memory = &saved_game.map_memories[place];
    if (!memory->used) {
        return;
    }
    int *word = &placements[0].commands;
    *word++ = memory->placement_commands[0];
    // @bug memory: nothing stops the read at MAP_MEMORY_PLACEMENTS either.
    // placements past it take event_steps and the fields after it as offsets
    for (int i = 1; *word != PLACEMENT_TEST_END; i++) {
        // @bug memory: as in map_memory_save, the walk is out of step after a
        // placement that tests the chapter. it then writes past the section,
        // into the rest of the map file
        word += PLACEMENT_HEAD_WORDS + PLACEMENT_BOX_WORDS;
        *word++ = memory->placement_commands[i];
    }
}
