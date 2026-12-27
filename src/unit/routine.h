// routines run alongside a unit's move. frame_task advances only character
// routines, so an ongoing routine on an object or item never finishes
#ifndef UNIT_ROUTINE_H
#define UNIT_ROUTINE_H

#include "unit/unit.h"

// parts affected by UNIT_ROUTINE_PART_USED
#define PART_USED_PART 0
#define PART_USED_TREE 1 // part and descendants
#define PART_USED_BELOW 2 // descendants only

#define TILTS_FALL 0 // ease toward zero
#define TILTS_RISE 1 // ease toward the target
#define TILTS_REVERSE 2 // reverse direction

// in a cutscene or without a resting surface, a second spray parameter at or
// above this threshold forces surface 5. subtract the threshold in that case
#define SURFACE_SOUND_FORCED 100

// arguments a, b and c to unit_routine_start depend on the routine kind
enum UnitRoutineKind {
    // layout, lift and size (effect/break.h). ends a character's defeat
    // immediately
    UNIT_ROUTINE_SPRAY = 1,
    // UNIT_FADE_ mode, steps, factor in 255ths
    UNIT_ROUTINE_FADE,
    // UNIT_FADE_ mode and steps. defeat ends with the fade
    UNIT_ROUTINE_FADE_OUT,
    // sound index and two spray parameters. index 0 is silent. only CHAR_RYU
    // can raise spray. suppress it if the first spray parameter is negative or
    // any foe other than CHAR_BAT is present
    UNIT_ROUTINE_SURFACE_SOUND,
    // duration in frames and scale in hundredths. zoom about screen center
    UNIT_ROUTINE_OVERLAY_CENTRED,
    // frames, degrees counterclockwise from screen right and distance in pixels
    UNIT_ROUTINE_OVERLAY_SHIFTED,
    // fade duration in steps. requires an overlay routine on this unit
    UNIT_ROUTINE_OVERLAY_END,
    UNIT_ROUTINE_OVERLAY_CENTRE, // zoom center in pixels (x, y)
    UNIT_ROUTINE_OVERLAY_ALPHA,
    // effect ID and two parameters. the second parameter doubles as the on
    // flag. 1 holds the slot until the next update
    UNIT_ROUTINE_EFFECT,
    // duration in frames and scale in hundredths. zoom about the unit
    UNIT_ROUTINE_OVERLAY_ON_UNIT,
    UNIT_ROUTINE_PART_USED, // part, value and PART_USED_ mode
    // part and selected mesh. show the selected mesh and hide the other choices
    // among the part and its MESH_COMMAND_SHOW children
    UNIT_ROUTINE_CHILD_SELECT,
    // two effect parameters. a zero first parameter omits both
    UNIT_ROUTINE_EFFECT_80,
    // two parameters for EFFECT_DEFEAT. starts the defeat sequence
    UNIT_ROUTINE_DEFEAT_EFFECT,
    // key, lift and size. replace the visible source part and throw the
    // selected spray parts. the key must exist if the model has selections
    UNIT_ROUTINE_SELECTION_SPRAY,
    UNIT_ROUTINE_NOTHING,
    // mode, steps and spread. TILTS_REVERSE requires nonzero steps. other modes
    // require nonzero spread
    UNIT_ROUTINE_TILTS,
    // part and visibility. 0 hides, 1 shows, higher values toggle
    UNIT_ROUTINE_NODE_FLAG,
    // coloring, curve and frames. each color set needs a ColorSetSize
    // (model/material_fade.h)
    UNIT_ROUTINE_BLENDS,
    // part and MESH_COMMAND_SPIN angles. MESH_SPIN_Y, _X and _Z pack a single
    // angle with x in the low half and y in the high half
    UNIT_ROUTINE_MESH_ANGLES,
    UNIT_ROUTINE_ACTOR, // actor id and argument
    UNIT_ROUTINE_KINDS
};

#define UNIT_ROUTINE_FREE 0
#define UNIT_ROUTINE_STARTED 1 // not run yet
#define UNIT_ROUTINE_RUNNING 2
#define UNIT_ROUTINE_ENDED 3 // freed on the next update

#define UNIT_ROUTINES 23

struct UnitRoutine {
    unsigned char kind; // a UnitRoutineKind
    char state;
};

struct UnitRoutines {
    unsigned char count; // occupied slots
    // set once the unit starts UNIT_ROUTINE_SPRAY, UNIT_ROUTINE_FADE_OUT or
    // UNIT_ROUTINE_DEFEAT_EFFECT
    char defeat_routine_started;
    UnitRoutine routines[UNIT_ROUTINES];
};

extern UnitRoutines unit_routines[UNITS];

// free every unit's routines
void unit_routines_reset(void);
// replace a routine of the same kind unless a free slot comes first. in that
// case both routines run
void unit_routine_start(short index, short kind, short a, short b, short c);
// advance active routines and free completed ones
void unit_routines_run(Unit *unit);
// stop UNIT_ROUTINE_FADE and overlay zooms and shifts. other routines continue
void unit_routines_stop(Unit *unit);
// defeat finishes once a defeat routine has started, no routine is running and
// unit_held_effect_done is set
int unit_routines_finished(Unit *unit);

#endif
