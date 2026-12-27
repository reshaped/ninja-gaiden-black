// the snapshot of play that SCENE_COMMAND_SNAPSHOT takes and puts back: the
// units, the stages, the events and the map
#ifndef SCENE_SNAPSHOT_H
#define SCENE_SNAPSHOT_H
#include "event/event.h"
#include "map/stream.h"

struct EventSnapshot {
    unsigned int action_steps;
    int spent_steps;
    int held_steps;
    signed char runs_done;
    unsigned char state;
    char pad_e[2];
};

extern EventSnapshot snapshot_events[EVENTS];

// script_stages (map/stream.h) as the snapshot took it
extern unsigned short snapshot_script_stages[AREA_STAGES];

// take the snapshot, in place of the last. it also finishes the item units, as
// ITEM_FINISH_UNKEPT_AND_EQUIP says (item/unit.h), and frees every row choice
// (file/rows.h)
void play_snapshot_save(void);
// remove all units and restore the snapshot. call from a task because this can
// wait for loads. player_state_restore(false) handles saved health, points,
// slot items and colour separately (save/player_state.h). on return, map_state
// is MAP_STATE_STARTED.
//
// restoring consumes the saved units. a second restore creates none.
// row_choices_save marks every saved row choice free, so none survive. if
// neither frame holds the saved map, a bug loads sections from the wrong map
void play_snapshot_restore(void);

#endif
