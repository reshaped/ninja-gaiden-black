#include "file/pointer_word.h"
#include "actor/actor.h"
#include "camera/rig.h"
#include "camera/view.h"
#include "character/keyed_record.h"
#include "character/state.h"
#include "character/strike.h"
#include "effect/request.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/file.h"
#include "object/command.h"
#include "object/part.h"
#include "object/state.h"
#include "sound/play.h"
#include "unit/unit.h"

#define POINT_SOUND_POINT_KEY 1
#define PART_RUMBLE_POINT_KEY 2
#define SOUND_FAR_POINTS 2
#define PLAYER_MOVE_RUMBLE_PRIORITY 7

void object_parts_setup_unused(int index);
void object_parts_setup_count(int index, const int *words);
void object_commands_run(int index, ObjectCommand *list);
void object_part_ops_run(int index, ObjectCommand *list);
void object_camera_shake_at_step(int index, unsigned int step, int shake);
void object_camera_shake_from_at_step(int index, unsigned int step, int shake,
                                      const float *origin);
void object_sound_at_step(int index, unsigned int step, int sound);
void object_sound_every(int index, int every, int phase, int sound);
void object_sound_far_at_step(int index, unsigned int step, int sound);
void object_channels_stop_at_step(int index, unsigned int step, int which);
void object_rumble_at_step(int index, unsigned int step, int rumble);
void object_rumble_background_at_step(int index, unsigned int step, int rumble);
void object_rumble_for_player_move_at_step(int index, unsigned int step);
void object_rumble_if_carrying_player_at_step(int index, unsigned int step,
                                              int rumble);
void object_point_sound_at_step(int index, unsigned int step, int sound,
                                const float *offset);
void object_part_rumble_at_step(int index, unsigned int step, int rumble,
                                int part);
void object_rumble_reset_at_step(int index, unsigned int step);
void object_rumble_cancel_at_step(int index, unsigned int step);
void object_part_rumble_background_at_step(int index, unsigned int step,
                                           int rumble, int part);
void object_actor_at_step(int index, unsigned int step, int script,
                          int argument);
void object_effect_at_step(int index, unsigned int step, int request, int data);

Vector sound_far_pivot = {
#include "object/command/sound_far_pivot.inc"
};

// the moving points that SETUP_COMMAND_SOUND_FAR sounds follow, one for each
// Unit.number below SOUND_FAR_POINTS. objects with the same number share one
Vector sound_far_points[SOUND_FAR_POINTS];

static void object_parts_setup_one_part(int index)
{
    ObjectState *state = &object_states[units[index].record];
    state->part_count = 1;
    state->parts[0].used = 1;
}

void object_commands_step(int index)
{
    ObjectState *state = &object_states[units[index].record];
    int *setup = state->setup;
    int kind = setup[0];
    if (state->move_steps == 0) {
        object_parts_reset(state, 0);
    }
    switch (kind) {
    case SETUP_ONE_PART:
        object_parts_setup_one_part(index);
        break;
    case SETUP_PART_COUNT:
        object_parts_setup_count(index, &setup[1]);
        break;
    case SETUP_PARTS_UNUSED:
        object_parts_setup_unused(index);
        break;
    case SETUP_COMMANDS: {
        char *section = model_file_section_1(units[index].file);
        if (section) {
            object_commands_run(index, (ObjectCommand *)(section + setup[1]));
        } else {
            object_commands_run(index,
                                WORD_AS_POINTER(ObjectCommand *, setup[1]));
        }
        break;
    }
    }
}

void object_parts_setup(int index)
{
    ObjectState *state = &object_states[units[index].record];
    int *setup = state->setup;
    int kind = setup[0];
    if (state->move_steps == 0) {
        object_parts_reset(state, 0);
    }
    switch (kind) {
    case SETUP_ONE_PART:
        object_parts_setup_one_part(index);
        break;
    case SETUP_PART_COUNT:
        object_parts_setup_count(index, &setup[1]);
        break;
    case SETUP_PARTS_UNUSED:
        object_parts_setup_unused(index);
        break;
    case SETUP_COMMANDS: {
        char *section = model_file_section_1(units[index].file);
        if (section) {
            object_part_ops_run(index, (ObjectCommand *)(section + setup[1]));
        } else {
            object_part_ops_run(index,
                                WORD_AS_POINTER(ObjectCommand *, setup[1]));
        }
        break;
    }
    }
}

void object_parts_setup_unused(int index)
{
    ObjectState *state = &object_states[units[index].record];
    state->part_count = 1;
    for (int i = 0; i < UNIT_PARTS; i++) {
        state->parts[i].used = 0;
    }
}

void object_parts_setup_count(int index, const int *words)
{
    int count = *words;
    ObjectState *state = &object_states[units[index].record];
    state->part_count = count;
    for (int i = 0; i < count; i++) {
        state->parts[i].used = 1;
        state->parts[i].entry = i;
    }
}

static void object_channels_stop_own_at_step(int index, unsigned int step)
{
    if (object_states[units[index].record].move_steps == step) {
        channels_stop_unit(index);
    }
}

// @hack link: the empty SETUP_COMMAND_NOTHING call keeps
// object_channels_stop_at_step out of line
static inline void command_nothing(void)
{
}

void object_commands_run(int index, ObjectCommand *list)
{
    ObjectState *state = &object_states[units[index].record];
    CommandCursor command;
    command_cursor_read(&command, list);
    while (command.op != COMMANDS_END) {
        switch (command.op) {
        case SETUP_COMMAND_PART_COMMANDS:
            list = part_commands_run(index, command.next, command.first);
            break;
        case SETUP_COMMAND_PART_STEP:
            part_step_run(index, (PartStep *)command.words, list->words[1]);
            break;
        case SETUP_COMMAND_PART_DRIVE_START: {
            int end = list->words[1];
            int drive_end = list->words[2];
            list = (ObjectCommand *)part_drive_start(
                command.first, index, (PartDriveCommand *)command.next, end,
                drive_end);
            break;
        }
        case SETUP_COMMAND_PART_DRIVE_STEP:
            part_drive_step(index, command.first, list->words[1]);
            break;
        case SETUP_COMMAND_PARTS_PLACE:
            object_parts_place(index,
                               WORD_AS_POINTER(const Vector *, command.first));
            break;
        case SETUP_COMMAND_PARTS_PLACE_TRACKED:
            object_parts_place_tracked(
                index, WORD_AS_POINTER(const Vector *, command.first),
                WORD_AS_POINTER(PartTrack **, list->words[1]));
            break;
        case SETUP_COMMAND_MOTION:
            object_play_motion(index, command.first);
            break;
        case SETUP_COMMAND_PARTS_PLACE_AT:
            object_parts_place_at(
                index, WORD_AS_POINTER(const Vector *, command.first),
                WORD_AS_POINTER(PartTrack **, list->words[1]), list->words[2]);
            break;
        case SETUP_COMMAND_PART_COUNT:
            state->part_count = command.first;
            break;
        case SETUP_COMMAND_HIDE:
            state->shown = 0;
            break;
        case SETUP_COMMAND_SHOW:
            state->shown = 1;
            break;
        case SETUP_COMMAND_CAMERA_SHAKE:
            object_camera_shake_at_step(index, command.first, list->words[1]);
            break;
        case SETUP_COMMAND_CAMERA_SHAKE_FROM: {
            int shake = list->words[1];
            char *origin = WORD_AS_POINTER(char *, list->words[2]);
            char *section = model_file_section_1(units[index].file);
            if (section) {
                origin = section + list->words[2];
            }
            object_camera_shake_from_at_step(index, command.first, shake,
                                             (const float *)origin);
            break;
        }
        case SETUP_COMMAND_SOUND:
            object_sound_at_step(index, command.first, list->words[1]);
            break;
        case SETUP_COMMAND_SOUND_EVERY:
            object_sound_every(index, command.first, list->words[1],
                               list->words[2]);
            break;
        case SETUP_COMMAND_SOUND_FAR:
            object_sound_far_at_step(index, command.first, list->words[1]);
            break;
        case SETUP_COMMAND_CHANNELS_STOP:
            object_channels_stop_at_step(index, command.first, list->words[1]);
            break;
        case SETUP_COMMAND_CHANNELS_STOP_OWN:
            object_channels_stop_own_at_step(index, command.first);
            break;
        case SETUP_COMMAND_NOTHING:
            command_nothing();
            break;
        case SETUP_COMMAND_RUMBLE:
            object_rumble_at_step(index, command.first, list->words[1]);
            break;
        case SETUP_COMMAND_RUMBLE_BACKGROUND:
            object_rumble_background_at_step(index, command.first,
                                             list->words[1]);
            break;
        case SETUP_COMMAND_RUMBLE_PLAYER_MOVE:
            object_rumble_for_player_move_at_step(index, command.first);
            break;
        case SETUP_COMMAND_RUMBLE_CARRYING_PLAYER:
            object_rumble_if_carrying_player_at_step(index, command.first,
                                                     list->words[1]);
            break;
        case SETUP_COMMAND_POINT_SOUND: {
            int sound = list->words[1];
            char *offset = WORD_AS_POINTER(char *, list->words[2]);
            char *section = (char *)model_file_section(units[index].file, 1);
            if (section) {
                offset = section + list->words[2];
            }
            object_point_sound_at_step(index, command.first, sound,
                                       (const float *)offset);
            break;
        }
        case SETUP_COMMAND_PART_RUMBLE:
            object_part_rumble_at_step(index, command.first, list->words[1],
                                       list->words[2]);
            break;
        case SETUP_COMMAND_RUMBLE_RESET:
            object_rumble_reset_at_step(index, command.first);
            break;
        case SETUP_COMMAND_RUMBLE_CANCEL:
            object_rumble_cancel_at_step(index, command.first);
            break;
        case SETUP_COMMAND_PART_RUMBLE_BACKGROUND:
            object_part_rumble_background_at_step(
                index, command.first, list->words[1], list->words[2]);
            break;
        case SETUP_COMMAND_ACTOR:
            object_actor_at_step(index, command.first, list->words[1],
                                 list->words[2]);
            break;
        case SETUP_COMMAND_EFFECT:
            object_effect_at_step(index, command.first, list->words[1],
                                  list->words[2]);
            break;
        }
        list++;
        command_cursor_read(&command, list);
    }
}

void object_part_ops_run(int index, ObjectCommand *list)
{
    ObjectState *state = &object_states[units[index].record];
    CommandCursor command;
    command_cursor_read(&command, list);
    while (command.op != COMMANDS_END) {
        switch (command.op) {
        case SETUP_COMMAND_PART_COMMANDS:
            list = part_commands_run(index, command.next, command.first);
            break;
        case SETUP_COMMAND_PART_STEP:
            part_step_run(index, (PartStep *)command.words, list->words[1]);
            break;
        case SETUP_COMMAND_PART_DRIVE_START: {
            int end = list->words[1];
            list = (ObjectCommand *)part_drive_start(
                command.first, index, (PartDriveCommand *)command.next, end,
                list->words[2]);
            break;
        }
        case SETUP_COMMAND_PART_DRIVE_STEP:
            part_drive_step(index, command.first, list->words[1]);
            break;
        case SETUP_COMMAND_PARTS_PLACE:
            object_parts_place(index,
                               WORD_AS_POINTER(const Vector *, command.first));
            break;
        case SETUP_COMMAND_PARTS_PLACE_TRACKED:
            object_parts_place_tracked(
                index, WORD_AS_POINTER(const Vector *, command.first),
                WORD_AS_POINTER(PartTrack **, list->words[1]));
            break;
        case SETUP_COMMAND_MOTION:
            object_play_motion(index, command.first);
            break;
        case SETUP_COMMAND_PARTS_PLACE_AT:
            object_parts_place_at(
                index, WORD_AS_POINTER(const Vector *, command.first),
                WORD_AS_POINTER(PartTrack **, list->words[1]), list->words[2]);
            break;
        case SETUP_COMMAND_PART_COUNT:
            state->part_count = command.first;
            break;
        case SETUP_COMMAND_HIDE:
            state->shown = 0;
            break;
        case SETUP_COMMAND_SHOW:
            state->shown = 1;
            break;
        }
        list++;
        command_cursor_read(&command, list);
    }
}

void object_parts_reset(ObjectState *state, int positions)
{
    state->part_count = 0;
    for (int i = 0; i < UNIT_PARTS; i++) {
        ObjectPart *part = &state->parts[i];
        matrix_copy_inline(&part->matrix, &matrix_base);
        part->used = 0;
        part->entry = 0;
        part->z_bias = 0;
    }
    if (positions) {
        for (int i = 0; i < UNIT_PARTS; i++) {
            ObjectPart *part = &state->parts[i];
            part->position[0] = 0.0F;
            part->position[1] = 0.0F;
            part->position[2] = 0.0F;
            part->position[3] = 1.0F;
        }
    }
}

void object_camera_shake_at_step(int index, unsigned int step, int shake)
{
    if (object_states[units[index].record].move_steps == step) {
        camera_rig_shake(camera_system.current, shake);
    }
}

void object_camera_shake_from_at_step(int index, unsigned int step, int shake,
                                      const float *origin)
{
    if (object_states[units[index].record].move_steps == step) {
        camera_rig_shake_at(camera_system.current, shake, origin);
    }
}

void object_sound_at_step(int index, unsigned int step, int sound)
{
    if (object_states[units[index].record].move_steps == step) {
        sound_start(sound, index, 0, &units[index].positions[0]);
    }
}

void object_sound_every(int index, int every, int phase, int sound)
{
    if (every &&
        ((int)object_states[units[index].record].clock - phase) % every == 0) {
        sound_start(sound, index, 0, &units[index].positions[0]);
    }
}

void object_sound_far_at_step(int index, unsigned int step, int sound)
{
    ObjectState *state = &object_states[units[index].record];
    unsigned char number = units[index].number;
    if (number < SOUND_FAR_POINTS) {
        Vector *point = &sound_far_points[number];
        // keep the bearing from camera to object. set the distance to
        // camera-to-pivot plus twice the pivot-to-object distance
        if (sound_far_pivot.y >= camera.position.y) {
            float distance =
                vector_distance(&units[index].positions[0], &sound_far_pivot) *
                    2.0F +
                vector_distance(&sound_far_pivot, &camera.position);
            Vector way;
            vector_subtract(&way, &units[index].positions[0], &camera.position);
            vector_set_length(&way, &way, distance);
            vector_add(point, &camera.position, &way);
        } else {
            vector_copy3(point, &units[index].positions[0]);
        }
        if (state->move_steps == step) {
            sound_start(sound, index, 0, point);
        }
    } else if (state->move_steps == step) {
        sound_start(sound, index, 0, &units[index].positions[0]);
    }
}

void object_channels_stop_at_step(int index, unsigned int step, int which)
{
    if (object_states[units[index].record].move_steps == step) {
        channels_stop(which);
    }
}

void object_rumble_at_step(int index, unsigned int step, int rumble)
{
    if (object_states[units[index].record].move_steps == step) {
        rumble_request_set(player_pads[0], rumble, RUMBLE_PRIORITY_HIGHEST,
                           RUMBLE_NO_OWNER, 0);
    }
}

void object_rumble_background_at_step(int index, unsigned int step, int rumble)
{
    if (object_states[units[index].record].move_steps == step) {
        rumble_request_set(player_pads[0], rumble, RUMBLE_BACKGROUND,
                           RUMBLE_NO_OWNER, 0);
    }
}

void object_rumble_for_player_move_at_step(int index, unsigned int step)
{
    if (object_states[units[index].record].move_steps == step &&
        character_at(0)) {
        player_move_rumble(PLAYER_RUMBLE_HIT, PLAYER_MOVE_RUMBLE_PRIORITY);
    }
}

void object_rumble_if_carrying_player_at_step(int index, unsigned int step,
                                              int rumble)
{
    if (object_states[units[index].record].move_steps == step &&
        index == units[0].carrier) {
        rumble_request_set(player_pads[0], rumble, RUMBLE_PRIORITY_HIGHEST,
                           RUMBLE_NO_OWNER, 0);
    }
}

void object_point_sound_at_step(int index, unsigned int step, int sound,
                                const float *offset)
{
    ObjectState *state = &object_states[units[index].record];
    Unit *unit = &units[index];
    if (state->move_steps == step) {
        ObjectPoint *point =
            object_point_take_for_key(state, POINT_SOUND_POINT_KEY);
        if (point) {
            point->part = OBJECT_POINT_NO_PART;
            floats3_copy(point->offset, offset);
            matrix_push(0);
            matrix_load_at(unit->matrices, unit->position);
            matrix_current_transform_point(point->point, point->offset);
            matrix_pop(1);
            sound_start(sound, index, 0, (Vector *)point->point);
        }
    }
}

void object_part_rumble_at_step(int index, unsigned int step, int rumble,
                                int part)
{
    ObjectState *state = &object_states[units[index].record];
    Unit *unit = &units[index];
    if (state->move_steps == step) {
        ObjectPoint *point =
            object_point_take_for_key(state, PART_RUMBLE_POINT_KEY);
        if (point) {
            point->part = part;
            floats3_copy(point->offset, &vector_zero.x);
            matrix_push(0);
            matrix_load_at(unit->matrices, unit->position);
            // for a missing part, object_state_step corrects the point to the
            // object's origin before the rumble reads it
            matrix_product(&matrix_current,
                           &unit->matrices[UNIT_OWN_MATRICES + point->part],
                           &matrix_current);
            matrix_current_transform_point(point->point, point->offset);
            matrix_pop(1);
            rumble_request_set(player_pads[0], rumble, RUMBLE_PRIORITY_HIGHEST,
                               index, point->point);
        }
    }
}

void object_rumble_reset_at_step(int index, unsigned int step)
{
    if (object_states[units[index].record].move_steps == step) {
        rumble_requests_reset_port(player_pads[0]);
    }
}

void object_rumble_cancel_at_step(int index, unsigned int step)
{
    if (object_states[units[index].record].move_steps == step) {
        rumble_requests_cancel(player_pads[0], index);
    }
}

void object_part_rumble_background_at_step(int index, unsigned int step,
                                           int rumble, int part)
{
    ObjectState *state = &object_states[units[index].record];
    Unit *unit = &units[index];
    if (state->move_steps == step) {
        ObjectPoint *point =
            object_point_take_for_key(state, PART_RUMBLE_POINT_KEY);
        if (point) {
            point->part = part;
            floats3_copy(point->offset, &vector_zero.x);
            matrix_push(0);
            matrix_load_at(unit->matrices, unit->position);
            matrix_product(&matrix_current,
                           &unit->matrices[UNIT_OWN_MATRICES + point->part],
                           &matrix_current);
            matrix_current_transform_point(point->point, point->offset);
            matrix_pop(1);
            rumble_request_set(player_pads[0], rumble, RUMBLE_BACKGROUND, index,
                               point->point);
        }
    }
}

void object_actor_at_step(int index, unsigned int step, int script,
                          int argument)
{
    if (object_states[units[index].record].move_steps == step) {
        actor_take(&units[index], script, argument, 0, 0);
    }
}

void object_effect_at_step(int index, unsigned int step, int request, int data)
{
    if (object_states[units[index].record].move_steps == step) {
        effect_request(request, &units[index], &data, 1);
    }
}
