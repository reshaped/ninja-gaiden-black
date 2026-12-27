#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "effect/kinds.h"
#include "actor/actor.h"
#include "character/defeat.h"
#include "character/info.h"
#include "character/query.h"
#include "character/state.h"
#include "collision/mesh.h"
#include "effect/break.h"
#include "effect/effect.h"
#include "effect/request.h"
#include "file/pack.h"
#include "game/play.h"
#include "map/volume.h"
#include "math/angle.h"
#include "math/float_quotient.h"
#include "model/file.h"
#include "model/material_fade.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_command.h"
#include "render/graphics.h"
#include "scene/scene.h"
#include "screen/overlay.h"
#include "screen/screen.h"
#include "sound/play.h"
#include "sound/table.h"
#include "unit/fade.h"
#include "unit/kinds.h"
#include "unit/part.h"
#include "unit/routine.h"
#include "unit/unit.h"
#include "unit/routine/values.inc"

// RoutineHandlers.flags
#define ROUTINE_DEFEAT 0x1 // sets defeat_routine_started
// call stop before replacing a routine of the same kind. unused
#define ROUTINE_RESTART_STOPS 0x2
#define ROUTINE_STOPPABLE 0x4 // affected by unit_routines_stop

#define FADE_FACTOR_WHOLE 255.0F
// the spray surfaces share a handler but can select different sounds
#define SURFACE_SPRAY_0 0
#define SURFACE_SPRAY_4 4
#define SURFACE_FORCED 5
#define SURFACE_SPRAY_10 10
#define SURFACE_SPRAY_16 16
#define SURFACE_SPLASH 17
// defeated characters below this alpha make no surface sound
#define SOUND_ALPHA_LEAST 0.8F
// overlay zoom uses hundredths
#define HUNDREDTH 0.01F
// alpha lost per step when OVERLAY_END specifies zero steps
#define OVERLAY_END_DECREMENT 4
// higher values toggle visibility
#define NODE_FLAG_SHOWN 1
// minimum number of colorings required for a fade
#define BLENDS_COLORINGS_LEAST 2
#define ROUTINE_SOUNDS 12

// return UNIT_ROUTINE_FREE for immediate completion or UNIT_ROUTINE_STARTED for
// an ongoing routine
typedef char (*RoutineStart)(Unit *unit, short a, short b, short c);

struct RoutineHandlers {
    RoutineStart start;
    void (*stop)(Unit *unit);
    int (*run)(Unit *unit); // 0 once the routine is done
    char flags; // ROUTINE_ flags
};
struct PartUsedWalk {
    int skip; // part to skip, or -1 to include all parts
    Unit *unit;
    int value; // new part_used flag
    // active part count from unit_part_count
    int part_count;
};
// each selection indexes a range of swaps and a range of sprays
struct PartSelection {
    // also a part index. clear part_used here and on all descendants
    short key;
    short unk_2;
    short first_swap;
    short swap_count;
    short first_spray;
    short spray_count;
    char unk_c[4];
};
// MODEL_EXTRA_SELECTIONS stores selection_count entries, followed by swap_count
// PartSwaps and then the PartSprays
struct PartSelectionTable {
    short selection_count;
    short swap_count;
    char unk_4[12];
    PartSelection selections[1];
};
// draw the replacement part in place of the current one
struct PartSwap {
    short from;
    short to;
};
// part and side passed to unit_piece_throw
struct PartSpray {
    short part;
    char side;
    char unk_3;
};

char routine_spray_start(Unit *unit, short layout, short lift, short size);
char routine_fade_start(Unit *unit, short mode, short steps, short value);
char routine_fade_out_start(Unit *unit, short mode, short steps, short);
int routine_fade_steps_left(Unit *unit);
char routine_surface_sound_start(Unit *unit, short sound_id, short a, short b);
char routine_overlay_centred_start(Unit *unit, short frames, short scale,
                                   short);
char routine_overlay_on_unit_start(Unit *unit, short frames, short scale,
                                   short);
char routine_overlay_shifted_start(Unit *unit, short frames, short degrees,
                                   short distance);
char routine_overlay_end_start(Unit *unit, short steps, short, short);
char routine_overlay_centre_start(Unit *unit, short x, short y, short);
char routine_overlay_alpha_start(Unit *unit, short alpha, short, short);
void routine_overlay_stop(Unit *unit);
int routine_overlay_running(Unit *unit);
bool routine_effect_start(Unit *unit, short id, short a, short b);
char routine_part_used_start(Unit *unit, short index, short value, short mode);
char routine_child_select_start(Unit *unit, short index, short current, short);
char routine_effect_80_start(Unit *unit, short a, short b, short);
char routine_defeat_effect_start(Unit *unit, short a, short b, short);
void routine_fade_stop(Unit *unit);
int routine_defeat_effect_running(Unit *unit);
char routine_selection_spray_start(Unit *unit, short key, short lift,
                                   short size);
int part_child_drawn(Unit *unit, int index);
char routine_nothing_start(Unit *unit, short, short, short);
char routine_tilts_start(Unit *unit, short mode, short steps, short spread);
char routine_node_flag_start(Unit *unit, short part, short value, short);
char routine_blends_start(Unit *unit, short coloring, short curve,
                          short frames);
int routine_blends_running(Unit *unit);
char routine_mesh_angles_start(Unit *unit, short index, short x, short y);
char routine_actor_start(Unit *unit, short id, short argument, short);

// equivalent to a null run handler
static int routine_no_run(Unit *unit)
{
    return 0;
}
static inline UnitRoutines *unit_routines_of(Unit *unit)
{
    return &unit_routines[unit - units];
}
static inline bool routine_drives_overlay(const UnitRoutine *routine)
{
    return routine->kind == UNIT_ROUTINE_OVERLAY_CENTRED ||
           routine->kind == UNIT_ROUTINE_OVERLAY_SHIFTED ||
           routine->kind == UNIT_ROUTINE_OVERLAY_ON_UNIT;
}
// null if the file has no selections
static inline PartSelectionTable *part_selection_table(Pack *file)
{
    Pack *extras = pack_child(file, MODEL_SECTION_EXTRAS);
    if (!extras) {
        return 0;
    }
    return (PartSelectionTable *)pack_child(extras, MODEL_EXTRA_SELECTIONS);
}
// null if the model has no color sets
//
// @hack spelling: expand model_file_color_sets_inline here
static inline Pack *model_color_sets(Model *model)
{
    ModelFile *file = model->file;
    if (file->pack.count <= MODEL_SECTION_EXTRAS) {
        return 0;
    }
    Pack *extras = pack_child_at(&file->pack, MODEL_SECTION_EXTRAS);
    if (extras && extras->count > MODEL_EXTRA_COLOR_SETS) {
        return pack_child_at(extras, MODEL_EXTRA_COLOR_SETS);
    }
    return 0;
}

// indexed by UnitRoutineKind. a null run handler ends the routine on the first
// update
RoutineHandlers routine_handlers[UNIT_ROUTINE_KINDS] = {
    {NULL, NULL, NULL, ROUTINE_NO_KIND_FLAGS},
    {routine_spray_start, NULL, unit_is_used_by_effects, ROUTINE_SPRAY_FLAGS},
    {routine_fade_start, routine_fade_stop, routine_fade_steps_left,
     ROUTINE_FADE_FLAGS},
    {routine_fade_out_start, routine_fade_stop, routine_fade_steps_left,
     ROUTINE_FADE_OUT_FLAGS},
    {routine_surface_sound_start, NULL, NULL, ROUTINE_SURFACE_SOUND_FLAGS},
    {routine_overlay_centred_start, routine_overlay_stop,
     routine_overlay_running, ROUTINE_OVERLAY_CENTRED_FLAGS},
    {routine_overlay_shifted_start, routine_overlay_stop,
     routine_overlay_running, ROUTINE_OVERLAY_SHIFTED_FLAGS},
    {routine_overlay_end_start, NULL, routine_overlay_running,
     ROUTINE_OVERLAY_END_FLAGS},
    {routine_overlay_centre_start, NULL, routine_overlay_running,
     ROUTINE_OVERLAY_CENTRE_FLAGS},
    {routine_overlay_alpha_start, NULL, routine_overlay_running,
     ROUTINE_OVERLAY_ALPHA_FLAGS},
    // @hack type: cast routine_effect_start instead of declaring it to return
    // char
    {(RoutineStart)routine_effect_start, NULL, NULL, ROUTINE_EFFECT_FLAGS},
    {routine_overlay_on_unit_start, routine_overlay_stop,
     routine_overlay_running, ROUTINE_OVERLAY_ON_UNIT_FLAGS},
    {routine_part_used_start, NULL, NULL, ROUTINE_PART_USED_FLAGS},
    {routine_child_select_start, NULL, NULL, ROUTINE_CHILD_SELECT_FLAGS},
    {routine_effect_80_start, NULL, routine_no_run, ROUTINE_EFFECT_80_FLAGS},
    {routine_defeat_effect_start, routine_fade_stop,
     routine_defeat_effect_running, ROUTINE_DEFEAT_EFFECT_FLAGS},
    {routine_selection_spray_start, NULL, NULL, ROUTINE_SELECTION_SPRAY_FLAGS},
    {routine_nothing_start, NULL, routine_no_run, ROUTINE_NOTHING_FLAGS},
    {routine_tilts_start, NULL, unit_node_tilts_steps_left,
     ROUTINE_TILTS_FLAGS},
    {routine_node_flag_start, NULL, NULL, ROUTINE_NODE_FLAG_FLAGS},
    {routine_blends_start, NULL, routine_blends_running, ROUTINE_BLENDS_FLAGS},
    {routine_mesh_angles_start, NULL, NULL, ROUTINE_MESH_ANGLES_FLAGS},
    {routine_actor_start, NULL, NULL, ROUTINE_ACTOR_FLAGS},
};

// indexed by sound_id. 0 is silent
int routine_sounds[ROUTINE_SOUNDS] = {
#include "unit/routine/routine_sounds.inc"
};

UnitRoutines unit_routines[UNITS];

void unit_routines_reset(void)
{
    // @hack spelling: advance a pointer and clear each field instead of using
    // memset on unit_routines
    UnitRoutines *routines = unit_routines;
    for (int i = 0; i < UNITS; i++, routines++) {
        routines->count = 0;
        routines->defeat_routine_started = 0;
        memset(routines->routines, 0, sizeof(routines->routines));
    }
}

void unit_routines_run(Unit *unit)
{
    UnitRoutines *routines = unit_routines_of(unit);
    UnitRoutine *routine = routines->routines;
    for (int left = routines->count; left; left--) {
        while (routine->state == UNIT_ROUTINE_FREE) {
            routine++;
        }
        RoutineHandlers *handlers = &routine_handlers[routine->kind];
        if (routine->state == UNIT_ROUTINE_STARTED) {
            routine->state = UNIT_ROUTINE_RUNNING;
        }
        if (routine->state == UNIT_ROUTINE_RUNNING) {
            if (!handlers->run || !handlers->run(unit)) {
                routine->state = UNIT_ROUTINE_ENDED;
            }
        }
        if (routine->state == UNIT_ROUTINE_ENDED) {
            routines->count--;
            routine->kind = 0;
            routine->state = UNIT_ROUTINE_FREE;
        }
        routine++;
    }
}

void unit_routine_start(short index, short kind, short a, short b, short c)
{
    Unit *unit = &units[index];
    UnitRoutines *routines = unit_routines_of(unit);
    RoutineHandlers *handlers = &routine_handlers[kind];
    UnitRoutine *routine;
    // @bug logic: a free slot ends the search even when a later slot contains
    // this kind of routine. the new copy runs alongside the old one
    // @bug memory: duplicates can fill every slot without the requested kind.
    // the unbounded search then reads and writes the next unit's routine table
    for (routine = routines->routines; routine->state; routine++) {
        if (routine->kind == kind) {
            if (handlers->stop && (handlers->flags & ROUTINE_RESTART_STOPS)) {
                handlers->stop(unit);
            }
            routines->count--;
            break;
        }
    }
    routine->state = handlers->start(unit, a, b, c);
    if (routine->state != UNIT_ROUTINE_FREE) {
        routine->kind = kind;
        routines->defeat_routine_started |= handlers->flags & ROUTINE_DEFEAT;
        routines->count++;
    }
}

void unit_routines_stop(Unit *unit)
{
    UnitRoutines *routines = unit_routines_of(unit);
    UnitRoutine *routine = routines->routines;
    for (int left = routines->count; left; left--) {
        while (routine->state == UNIT_ROUTINE_FREE) {
            routine++;
        }
        RoutineHandlers *handlers = &routine_handlers[routine->kind];
        if (handlers->flags & ROUTINE_STOPPABLE) {
            if (handlers->stop) {
                handlers->stop(unit);
            }
            routine->state = UNIT_ROUTINE_ENDED;
        }
        routine++;
    }
}

int unit_routines_finished(Unit *unit)
{
    int index = unit - units;
    UnitRoutines *routines = &unit_routines[index];
    return routines->count == 0 && routines->defeat_routine_started &&
           unit_held_effect_done[index];
}

// hide part nodes at the head of the list and scatter the pieces. the list
// needs at least one node after the parts
char routine_spray_start(Unit *unit, short layout, short lift, short size)
{
    Model *model = unit->model;
    ModelNode *node = model->nodes.first;
    int end = model_file_info(model->file)->part_count;
    for (; node->mesh_index < end; node = node->first_of_next_mesh) {
        node->shown = 0;
    }
    if (unit->family == UNIT_CHARACTER && unit->record < CHARACTERS) {
        CharacterState *state = &character_states[unit->record];
        if (state->defeat == DEFEAT_NONE || state->defeat == DEFEAT_BEGUN) {
            state->defeat = DEFEAT_TIMED;
            state->defeat_deadline = state->defeat_steps;
        }
    }
    unit_break_into_pieces(unit, layout, lift, size);
    unit->casts_shadow = 0;
    return UNIT_ROUTINE_STARTED;
}

char routine_fade_start(Unit *unit, short mode, short steps, short value)
{
    unit_fade_start(unit, mode, FLOAT_QUOTIENT(value, FADE_FACTOR_WHOLE),
                    UNIT_FADE_ROUTINE, steps);
    return UNIT_ROUTINE_STARTED;
}

char routine_fade_out_start(Unit *unit, short mode, short steps, short)
{
    unit_fade_start(unit, mode, 0.0F, UNIT_FADE_ROUTINE, steps);
    unit_defeat_end_in(unit, steps);
    return UNIT_ROUTINE_STARTED;
}

int routine_fade_steps_left(Unit *unit)
{
    return unit_fade_steps_left(unit, UNIT_FADE_ROUTINE);
}

// prefer the resting face during play. in a scene or without a resting
// face, b can force a spray surface. otherwise compare the stored stage
// and object hits, preferring the object on a tie
char routine_surface_sound_start(Unit *unit, short sound_id, short a, short b)
{
    CharacterInfo *info = &character_infos[unit->record];
    unsigned char volume = volumes_kind_at(unit->position, 0, 0, 0, 0);
    unsigned short surface = MESH_KIND_NOT_GROUND;
    bool effect = true;
    if (unit->family != UNIT_CHARACTER) {
        return UNIT_ROUTINE_FREE;
    }
    if (!info->health_total && SOUND_ALPHA_LEAST > unit_faded_alpha(unit)) {
        return UNIT_ROUTINE_FREE;
    }
    if (volume == VOLUME_WATER || volume == VOLUME_SPLASH) {
        return UNIT_ROUTINE_FREE;
    }
    unsigned short found;
    if (scene_current == SCENE_NONE && unit_rest_face_get(&found, unit)) {
        surface = SURFACE_MESH_KIND_OF(found);
    } else if (b >= SURFACE_SOUND_FORCED) {
        surface = SURFACE_FORCED;
        b -= SURFACE_SOUND_FORCED;
    } else {
        unsigned short *ground = 0;
        if (info->stage_met) {
            if (!info->unit_met || info->unit_distance > info->stage_distance) {
                ground = &info->stage_face;
            } else {
                ground = &info->unit_face;
            }
        } else if (info->unit_met) {
            ground = &info->unit_face;
        }
        if (ground) {
            surface = SURFACE_MESH_KIND_OF(*ground);
        }
    }
    if (a < 0 || unit->kind != CHAR_RYU) {
        effect = false;
    } else {
        // @hack spelling: advance other alongside i instead of using &units[i]
        Unit *other = units;
        for (int i = 0; i < UNITS; i++, other++) {
            if (other->family == UNIT_CHARACTER &&
                character_infos[other->record].side == SIDE_FOE &&
                other->kind != CHAR_BAT) {
                effect = false;
                break;
            }
        }
    }
    switch (surface) {
    case SURFACE_SPRAY_0:
    case SURFACE_SPRAY_4:
    case SURFACE_FORCED:
    case SURFACE_SPRAY_10:
    case SURFACE_SPRAY_16:
        if (effect) {
            int values[2];
            values[0] = a;
            values[1] = b;
            effect_request(EFFECT_SURFACE_SPRAY, unit, values, 1);
        }
        break;
    case SURFACE_SPLASH:
        if (effect) {
            int values[2];
            values[0] = a;
            values[1] = b;
            effect_request(EFFECT_SURFACE_SPLASH, unit, values, 1);
        }
        break;
    case MESH_KIND_NOT_GROUND:
    case MESH_KIND_SIGHT_ONLY:
    case MESH_KIND_SIGHT_AND_FOES:
        return UNIT_ROUTINE_FREE;
    }
    if (sound_id) {
        int sound = sound_pick_variant(routine_sounds[sound_id]);
        sound_start(sound_on_surface(sound, surface), unit - units, 0,
                    &unit->positions[0]);
    }
    return UNIT_ROUTINE_STARTED;
}

// zoom both axes around the screen center. scale is in hundredths
char routine_overlay_centred_start(Unit *unit, short frames, short scale, short)
{
    ScreenOverlayParams params;
    params.version = SCREEN_OVERLAY_PARAMS_VERSION;
    params.frames = frames;
    params.curve = EASE_LINE;
    params.alpha = SCREEN_OVERLAY_START_ALPHA;
    params.fade_delay = 0;
    // @hack redundant: SCREEN_OVERLAY_PARAMS_VERSION ignores the blend
    params.blend = 0;
    screen_overlay_start(SCREEN_OVERLAY_PLACE_ZOOMED_POINT, &params);
    float scaled = scale * HUNDREDTH;
    screen_overlay.zoom_x = scaled;
    screen_overlay.zoom_y = scaled;
    screen_overlay.zoom_point_x = present_parameters.BackBufferWidth / 2;
    screen_overlay.zoom_point_y = present_parameters.BackBufferHeight / 2;
    return UNIT_ROUTINE_STARTED;
}

char routine_overlay_on_unit_start(Unit *unit, short frames, short scale, short)
{
    EffectOverlayOnUnitRequest overlay;
    overlay.frames = frames;
    overlay.scale = scale * HUNDREDTH;
    effect_request(EFFECT_OVERLAY_ON_UNIT, unit, &overlay, 1);
    return UNIT_ROUTINE_STARTED;
}

// shift by distance pixels. degrees run counterclockwise from screen right
char routine_overlay_shifted_start(Unit *unit, short frames, short degrees,
                                   short distance)
{
    ScreenOverlayParams params;
    params.version = SCREEN_OVERLAY_PARAMS_VERSION;
    params.frames = frames;
    params.curve = EASE_LINE;
    params.alpha = SCREEN_OVERLAY_START_ALPHA;
    params.fade_delay = 0;
    // @hack redundant: SCREEN_OVERLAY_PARAMS_VERSION ignores the blend
    params.blend = 0;
    screen_overlay_start(SCREEN_OVERLAY_PLACE_SHIFTED, &params);
    // @hack spelling: parentheses around degrees * TURN_RADIANS leave the
    // evaluation order unchanged
    screen_overlay.shift_angle =
        (degrees * TURN_RADIANS) * (1.0F / TURN_DEGREES);
    screen_overlay.shift_distance = distance;
    return UNIT_ROUTINE_STARTED;
}

// end this unit's first overlay routine and fade the visible screen overlay.
// nonpositive steps use OVERLAY_END_DECREMENT per step
char routine_overlay_end_start(Unit *unit, short steps, short, short)
{
    UnitRoutines *routines = unit_routines_of(unit);
    UnitRoutine *routine = routines->routines;
    for (int left = routines->count; left; left--, routine++) {
        while (routine->state == UNIT_ROUTINE_FREE) {
            routine++;
        }
        if (routine_drives_overlay(routine)) {
            if (screen_flags & SCREEN_OVERLAID) {
                if (steps > 0) {
                    screen_overlay_fade_out(steps);
                } else {
                    screen_overlay.phase = SCREEN_OVERLAY_FADING;
                    screen_overlay.hold = 0;
                    screen_overlay.decrement = OVERLAY_END_DECREMENT;
                }
            }
            routine->state = UNIT_ROUTINE_ENDED;
            return UNIT_ROUTINE_FREE;
        }
    }
    return UNIT_ROUTINE_FREE;
}

char routine_overlay_centre_start(Unit *unit, short x, short y, short)
{
    screen_overlay.zoom_point_x = x;
    screen_overlay.zoom_point_y = y;
    return UNIT_ROUTINE_FREE;
}

char routine_overlay_alpha_start(Unit *unit, short alpha, short, short)
{
    screen_overlay.alpha = alpha;
    return UNIT_ROUTINE_FREE;
}

// end the first overlay routine and stop any visible overlay
void routine_overlay_stop(Unit *unit)
{
    UnitRoutines *routines = unit_routines_of(unit);
    UnitRoutine *routine = routines->routines;
    for (int left = routines->count; left; left--, routine++) {
        while (routine->state == UNIT_ROUTINE_FREE) {
            routine++;
        }
        if (routine_drives_overlay(routine)) {
            if (screen_flags & SCREEN_OVERLAID) {
                screen_overlay_reset();
            }
            routine->state = UNIT_ROUTINE_ENDED;
            return;
        }
    }
}

// true while the unit controls a visible overlay
int routine_overlay_running(Unit *unit)
{
    UnitRoutines *routines = unit_routines_of(unit);
    UnitRoutine *routine = routines->routines;
    for (int left = routines->count; left; left--, routine++) {
        while (routine->state == UNIT_ROUTINE_FREE) {
            routine++;
        }
        if (routine_drives_overlay(routine)) {
            return (screen_flags & SCREEN_OVERLAID) != 0;
        }
    }
    return 0;
}

// b serves as both the second effect parameter and the switch. a value of 1
// holds the routine slot until the next update
bool routine_effect_start(Unit *unit, short id, short a, short b)
{
    short values[2];
    values[0] = a;
    values[1] = b;
    effect_request(id, unit, values, b);
    return b == 1;
}

void part_used_visit(int part, void *context)
{
    PartUsedWalk *walk = (PartUsedWalk *)context;
    if (walk->skip < 0 || part != walk->skip) {
        walk->unit->part_used[part] = walk->value;
    }
}

int part_is_in_play(int part, void *context)
{
    return part < ((PartUsedWalk *)context)->part_count;
}

char routine_part_used_start(Unit *unit, short index, short value, short mode)
{
    int count = unit_part_count(unit);
    if (!count) {
        return UNIT_ROUTINE_FREE;
    }
    if (mode > PART_USED_PART) {
        PartUsedWalk walk;
        walk.skip = mode == PART_USED_BELOW ? index : -1;
        walk.unit = unit;
        walk.value = value;
        walk.part_count = count;
        model_file_tree_walk(unit->model->file, index, part_used_visit,
                             part_is_in_play, &walk);
    } else {
        unit->part_used[index] = value;
    }
    return UNIT_ROUTINE_FREE;
}

// show only the selected mesh among the part and its MESH_COMMAND_SHOW children
// outside the part range. all candidates need a model node
char routine_child_select_start(Unit *unit, short index, short current, short)
{
    int count = unit_part_count(unit);
    if (count) {
        Model *model = unit->model;
        PartTreeEntry *entry = model_tree_entry_inline(model, index);
        for (int i = 0; i < entry->child_count; i++) {
            int part = entry->children[i];
            if (part >= count) {
                if (model_mesh(model, part)->kind == MESH_KIND_COMMAND) {
                    ModelNode *node = model_node_first(model, part);
                    if (node->mesh->command.kind == MESH_COMMAND_SHOW) {
                        node->shown = part == current;
                    }
                }
            }
        }
        model_node_first(model, index)->shown = index == current;
    }
    return UNIT_ROUTINE_FREE;
}

char routine_effect_80_start(Unit *unit, short a, short b, short)
{
    if (!a) {
        effect_request(EFFECT_CHARACTER_VARIANT, unit, 0, 1);
        return UNIT_ROUTINE_STARTED;
    }
    short values[2];
    values[0] = a;
    values[1] = b;
    effect_request(EFFECT_CHARACTER_VARIANT, unit, values, 1);
    return UNIT_ROUTINE_STARTED;
}

char routine_defeat_effect_start(Unit *unit, short a, short b, short)
{
    short values[2];
    values[0] = a;
    values[1] = b;
    effect_request(EFFECT_DEFEAT, unit, values, 1);
    // @hack redundant: the null check always passes because unit_routine_start
    // supplies &units[index]
    if (unit && unit->family == UNIT_CHARACTER && unit->record < CHARACTERS) {
        CharacterState *state = &character_states[unit->record];
        if (state->defeat == DEFEAT_NONE) {
            state->defeat = DEFEAT_BEGUN;
        }
    }
    return UNIT_ROUTINE_STARTED;
}

void routine_fade_stop(Unit *unit)
{
    if (!world_paused) {
        unit_fade_stop(unit, UNIT_FADE_ROUTINE);
    }
}

int routine_defeat_effect_running(Unit *unit)
{
    return unit_fade_steps_left(unit, UNIT_FADE_ROUTINE) ||
           !unit_held_effect_done[unit - units];
}

// find the swap whose source part is visible and show its replacement. show and
// throw the selected spray parts. each part needs a model node
char routine_selection_spray_start(Unit *unit, short key, short lift,
                                   short size)
{
    PartSelectionTable *table = part_selection_table(&unit->model->file->pack);
    if (!table) {
        return UNIT_ROUTINE_FREE;
    }
    PartSelection *selection = table->selections;
    int remaining = table->selection_count;
    while (remaining && selection->key != key) {
        remaining--;
        selection++;
    }
    // @bug memory: a missing key leaves selection pointing into the swap table.
    // the first swaps are then read as its key, offsets and counts, so both
    // loops below can run outside the table
    PartSwap *swaps = (PartSwap *)(table->selections + table->selection_count);
    PartSwap *swap = swaps + selection->first_swap;
    short part = swap->from;
    int drawn = part_child_drawn(unit, part);
    int left = selection->swap_count;
    for (; left; --left, ++swap) {
        if (drawn == swap->from) {
            routine_child_select_start(unit, part, swap->to, 0);
            break;
        }
    }
    if (!left) {
        return UNIT_ROUTINE_FREE;
    }
    routine_part_used_start(unit, selection->key, 0, PART_USED_TREE);
    // @hack spelling: recompute the spray address from the selections instead
    // of using swaps + table->swap_count
    PartSpray *spray =
        (PartSpray *)((PartSwap *)(table->selections + table->selection_count) +
                      table->swap_count) +
        selection->first_spray;
    for (int count = selection->spray_count; count; --count, ++spray) {
        ModelNode *node = model_node_first(unit->model, spray->part);
        node->shown = 1;
        ModelNode *parts[2] = {node, 0};
        unit_piece_throw(parts, size, unit, BREAK_NO_LAYOUT, spray->side, lift);
    }
    return UNIT_ROUTINE_FREE;
}

// return the visible part or MESH_COMMAND_SHOW child, or -1 if none. every
// candidate needs a model node
int part_child_drawn(Unit *unit, int index)
{
    Model *model = unit->model;
    if (model_node_first(model, index)->shown) {
        return index;
    }
    PartTreeEntry *entry = model_tree_entry_inline(model, index);
    int least = unit_part_count(unit);
    for (int i = 0; i < entry->child_count; i++) {
        int part = entry->children[i];
        if (part < least) {
            continue;
        }
        if (model_mesh(model, part)->kind != MESH_KIND_COMMAND) {
            continue;
        }
        ModelNode *node = model_node_first(model, part);
        if (node->mesh->command.kind == MESH_COMMAND_SHOW && node->shown) {
            return part;
        }
    }
    return -1;
}

char routine_nothing_start(Unit *unit, short, short, short)
{
    return UNIT_ROUTINE_FREE;
}

// duration is random in [steps - spread, steps + spread), or [2 - steps, 2 +
// steps) for TILTS_REVERSE. negative durations move tilts away from their
// targets
char routine_tilts_start(Unit *unit, short mode, short steps, short spread)
{
    switch (mode) {
    case TILTS_FALL:
    case TILTS_RISE: {
        // @hack spelling: copy spread to range instead of using it directly
        int range = spread;
        // @bug arithmetic: zero spread causes a divide fault
        unit_node_tilts_each(unit,
                             mode ? node_tilt_rise_once : node_tilt_fall_once,
                             rand() % (range * 2) - range + steps);
        break;
    }
    case TILTS_REVERSE:
        // @hack spelling: add mode instead of its known value 2
        // @bug arithmetic: zero steps cause a divide fault
        unit_node_tilts_each(unit, node_tilt_reverse_bouncing,
                             rand() % (steps * 2) - steps + mode);
        break;
    }
    return UNIT_ROUTINE_FREE;
}

// requires a model node for this part
char routine_node_flag_start(Unit *unit, short part, short value, short)
{
    Model *model = unit->model;
    if (part < model_file_info(model->file)->mesh_count) {
        ModelNode *node = model_node_first(model, part);
        node->shown = value > NODE_FLAG_SHOWN ? !node->shown : value;
    }
    return UNIT_ROUTINE_FREE;
}

// fade each set with at least BLENDS_COLORINGS_LEAST colorings. every such set
// must contain the requested coloring
char routine_blends_start(Unit *unit, short coloring, short curve, short frames)
{
    Model *model = unit->model;
    // @bug memory: either color set lookup can return null. both pointers are
    // dereferenced unchecked
    Pack *sets = model_color_sets(model);
    unsigned int count = sets->count;
    ColorSetSize *sizes = color_set_sizes(sets);
    for (unsigned int i = 0; i < count; i++) {
        if (sizes[i].coloring_count >= BLENDS_COLORINGS_LEAST) {
            material_fade_start(model, i, coloring, curve, frames);
        }
    }
    return UNIT_ROUTINE_STARTED;
}

// stay active while the model has a qualifying color set and fade time left
int routine_blends_running(Unit *unit)
{
    Model *model = unit->model;
    // @bug memory: missing color sets or sizes cause the same null dereferences
    // as in routine_blends_start
    Pack *sets = model_color_sets(model);
    unsigned int count = sets->count;
    ColorSetSize *sizes = color_set_sizes(sets);
    for (unsigned int i = 0; i < count; i++) {
        if (sizes[i].coloring_count >= BLENDS_COLORINGS_LEAST &&
            // @hack type: casting frames left to a signed short treats 0x8000
            // or more as expired
            (short)material_fade_frames_left(model) > 0) {
            return 1;
        }
    }
    return 0;
}

char routine_mesh_angles_start(Unit *unit, short index, short x, short y)
{
    MeshCommand *command = &model_mesh(unit->model, index)->command;
    // MESH_SPIN_Y, _X and _Z share the first two angle slots as a single angle,
    // with x in the low half and y in the high half
    if (command->kind == MESH_COMMAND_SPIN &&
        command->variant > MESH_SPIN_X_FAST_B) {
        command->angles[0] = x;
        command->angles[1] = y;
    }
    return UNIT_ROUTINE_FREE;
}

char routine_actor_start(Unit *unit, short id, short argument, short)
{
    actor_take(unit, id, argument, 0, 0);
    return UNIT_ROUTINE_FREE;
}
