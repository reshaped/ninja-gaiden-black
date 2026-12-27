// the part drives: taken, set by their commands, stepped and freed

#include <stdlib.h>
#include <string.h>
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "object/command.h"
#include "object/part.h"
#include "object/state.h"
#include "stage/piece/flakes.h"
#include "unit/unit.h"

// a command of a part drive's list
struct PartDriveCommand {
    int op; // a PartDriveCommandOp
    int words[7];
};

#define PART_DRIVE_FACTOR(word)                                                \
    ((word) == PART_DRIVE_RANDOM_FIXED ? random_fraction() : FIXED_FLOAT(word))
#define PART_DRIVE_DIVISOR(command)                                            \
    (FIXED_FLOAT((command)->words[3]) *                                        \
         PART_DRIVE_FACTOR((command)->words[4]) +                              \
     FIXED_FLOAT((command)->words[5]))

// velocity formula for the SET_VELOCITY commands in PartDriveCommandOp
//
// @bug arithmetic: the zero check and the division can each draw a different
// random divisor. the second draw can still give zero
#define PART_DRIVE_VELOCITY(command)                                           \
    ((FIXED_FLOAT((command)->words[0]) *                                       \
          PART_DRIVE_FACTOR((command)->words[1]) +                             \
      FIXED_FLOAT((command)->words[2])) /                                      \
         (PART_DRIVE_DIVISOR(command) == 0.0F ? 1.0F                           \
                                              : PART_DRIVE_DIVISOR(command)) + \
     FIXED_FLOAT((command)->words[6]))

// sets one of drive's numbers for part
typedef void (*PartDriveHandler)(int index, PartDrive *drive,
                                 const PartDriveCommand *command, int part);

void part_drive_set_velocity_x(int index, PartDrive *drive,
                               const PartDriveCommand *command, int part);
void part_drive_set_velocity_y(int index, PartDrive *drive,
                               const PartDriveCommand *command, int part);
void part_drive_set_velocity_z(int index, PartDrive *drive,
                               const PartDriveCommand *command, int part);
void part_drive_set_turn_speed_x(int index, PartDrive *drive,
                                 const PartDriveCommand *command, int part);
void part_drive_set_turn_speed_y(int index, PartDrive *drive,
                                 const PartDriveCommand *command, int part);
void part_drive_set_turn_speed_z(int index, PartDrive *drive,
                                 const PartDriveCommand *command, int part);
void part_drive_set_acceleration_x(int index, PartDrive *drive,
                                   const PartDriveCommand *command, int part);
void part_drive_set_acceleration_y(int index, PartDrive *drive,
                                   const PartDriveCommand *command, int part);
void part_drive_set_acceleration_z(int index, PartDrive *drive,
                                   const PartDriveCommand *command, int part);
void part_drive_set_turn_acceleration_x(int index, PartDrive *drive,
                                        const PartDriveCommand *command,
                                        int part);
void part_drive_set_turn_acceleration_y(int index, PartDrive *drive,
                                        const PartDriveCommand *command,
                                        int part);
void part_drive_set_turn_acceleration_z(int index, PartDrive *drive,
                                        const PartDriveCommand *command,
                                        int part);
void part_drive_set_part_offset(int index, PartDrive *drive,
                                const PartDriveCommand *command, int part);

PartDriveHandler part_drive_handlers[PART_DRIVE_COMMANDS] = {
    part_drive_set_velocity_x,          part_drive_set_velocity_y,
    part_drive_set_velocity_z,          part_drive_set_turn_speed_x,
    part_drive_set_turn_speed_y,        part_drive_set_turn_speed_z,
    part_drive_set_acceleration_x,      part_drive_set_acceleration_y,
    part_drive_set_acceleration_z,      part_drive_set_turn_acceleration_x,
    part_drive_set_turn_acceleration_y, part_drive_set_turn_acceleration_z,
    part_drive_set_part_offset,         (PartDriveHandler)nothing,
};

int part_drive_picked; // index into part_drives

// on the move's first step, pick an unused drive. with none it loops forever
void part_drive_pick_free(int index)
{
    if (object_states[units[index].record].move_steps == 0) {
        int i;
        for (i = 0; i < PART_DRIVES; i++) {
            if (!part_drives[i].used) {
                break;
            }
        }
        if (i == PART_DRIVES) {
            for (;;) {
            }
        }
        part_drive_picked = i;
    }
}

PartDriveCommand *part_drive_start(int first, int index, PartDriveCommand *list,
                                   int end, int drive_end)
{
    ObjectState *state = &object_states[units[index].record];
    // @bug memory: where first isn't below end, no part runs the list, and the
    // result stays null. the setup list's runner then steps on from null
    PartDriveCommand *result = 0;
    if (state->move_steps != 0) {
        PartDriveCommand *command = list;
        while (command->op != COMMANDS_END) {
            command++;
        }
        return command;
    }
    // @bug logic: setup runs twice on move entry and can allocate two drives
    // for the same state. part_drive_step updates only the first, twice on
    // entry. by the time the second gets a turn, it has missed its release
    // step. it can take over the next move's parts. if every drive leaks this
    // way, part_drive_pick_free loops forever
    part_drive_pick_free(index);
    part_drive_clear(&part_drives[part_drive_picked]);
    part_drives[part_drive_picked].owner = state;
    part_drives[part_drive_picked].end = drive_end;
    for (int part = first; part < end; part++) {
        PartDrive *drive = &part_drives[part_drive_picked];
        PartDriveCommand *command;
        for (command = list; command->op != COMMANDS_END; command++) {
            part_drive_handlers[command->op](index, drive, command, part);
        }
        result = command;
    }
    return result;
}

void part_drive_clear(PartDrive *drive)
{
    memset(drive, 0, sizeof(*drive));
    // @hack redundant: used and owner, which the memset cleared
    drive->used = 0;
    drive->owner = 0;
    for (int i = 0; i < PART_DRIVE_PARTS; i++) {
        drive->unk_0[i].w = 1.0F;
        drive->velocities[i].w = 1.0F;
    }
}

void part_drive_step(int index, int first, int end)
{
    ObjectState *state = &object_states[units[index].record];
    PartDrive *drive = 0;
    int i;
    for (i = 0; i < PART_DRIVES; i++) {
        if (state == part_drives[i].owner) {
            drive = &part_drives[i];
            break;
        }
    }
    if (i == PART_DRIVES) {
        for (;;) {
        }
    }
    drive->used = 1;
    matrix_push_base_inline();
    for (int j = first; j < end; j++) {
        ObjectPart *part = &state->parts[drive->part_offsets[j] + j];
        part->used = 1;
        part->entry = drive->part_offsets[j] + j;
        drive->velocities[j].x += drive->accelerations[j].x;
        drive->velocities[j].y += drive->accelerations[j].y;
        drive->velocities[j].z += drive->accelerations[j].z;
        drive->turn_speeds[j][0] += drive->turn_accelerations[j][0];
        drive->turn_speeds[j][1] += drive->turn_accelerations[j][1];
        drive->turn_speeds[j][2] += drive->turn_accelerations[j][2];
        part->position[3] = 1.0F;
        drive->velocities[j].w = 1.0F;
        floats3_add(part->position, part->position, &drive->velocities[j].x);
        matrix_copy_inline(&matrix_current, &part->matrix);
        float sine_x, cosine_x;
        sin_cos_single(ANGLE_RADIANS(drive->turn_speeds[j][0]), &sine_x,
                       &cosine_x);
        rows_rotate(&matrix_current.m[MATRIX_ROW_Y],
                    &matrix_current.m[MATRIX_ROW_Z], sine_x, cosine_x);
        float sine_y, cosine_y;
        sin_cos_single(ANGLE_RADIANS(drive->turn_speeds[j][1]), &sine_y,
                       &cosine_y);
        rows_rotate(&matrix_current.m[MATRIX_ROW_Z],
                    &matrix_current.m[MATRIX_ROW_X], sine_y, cosine_y);
        matrix_rotate_z(drive->turn_speeds[j][2]);
        matrix_copy_rotation(part->matrix.m, matrix_current.m);
        matrix_load_at(&part->matrix, part->position);
        // @bug logic: the unit receives the matrix and point at j, but the
        // drive moves and draws part j + part_offsets[j]
        matrix_copy_inline(&state->unit->matrices[UNIT_OWN_MATRICES + j],
                           &matrix_current);
        vector_copy(&state->unit->points[j], (Vector *)part->position);
    }
    matrix_stack_pop();
    if (drive->end - 1 == state->move_steps) {
        part_drive_clear(drive);
    }
}

void part_drive_set_velocity_x(int index, PartDrive *drive,
                               const PartDriveCommand *command, int part)
{
    drive->velocities[part].x = PART_DRIVE_VELOCITY(command);
}

void part_drive_set_velocity_y(int index, PartDrive *drive,
                               const PartDriveCommand *command, int part)
{
    drive->velocities[part].y = PART_DRIVE_VELOCITY(command);
}

void part_drive_set_velocity_z(int index, PartDrive *drive,
                               const PartDriveCommand *command, int part)
{
    drive->velocities[part].z = PART_DRIVE_VELOCITY(command);
}

static inline int part_drive_turn_speed(const PartDriveCommand *command)
{
    int value = command->words[0];
    if (value == PART_DRIVE_RANDOM) {
        value = rand();
    }
    int range = command->words[1];
    if (range == 0) {
        range = 1;
    }
    return (value % range + command->words[2]) & (ANGLE_TURN - 1);
}

void part_drive_set_turn_speed_x(int index, PartDrive *drive,
                                 const PartDriveCommand *command, int part)
{
    drive->turn_speeds[part][0] = part_drive_turn_speed(command);
}

void part_drive_set_turn_speed_y(int index, PartDrive *drive,
                                 const PartDriveCommand *command, int part)
{
    drive->turn_speeds[part][1] = part_drive_turn_speed(command);
}

void part_drive_set_turn_speed_z(int index, PartDrive *drive,
                                 const PartDriveCommand *command, int part)
{
    drive->turn_speeds[part][2] = part_drive_turn_speed(command);
}

void part_drive_set_acceleration_x(int index, PartDrive *drive,
                                   const PartDriveCommand *command, int part)
{
    drive->accelerations[part].x = FIXED_FLOAT(command->words[0]);
}

void part_drive_set_acceleration_y(int index, PartDrive *drive,
                                   const PartDriveCommand *command, int part)
{
    drive->accelerations[part].y = FIXED_FLOAT(command->words[0]);
}

void part_drive_set_acceleration_z(int index, PartDrive *drive,
                                   const PartDriveCommand *command, int part)
{
    drive->accelerations[part].z = FIXED_FLOAT(command->words[0]);
}

void part_drive_set_turn_acceleration_x(int index, PartDrive *drive,
                                        const PartDriveCommand *command,
                                        int part)
{
    drive->turn_accelerations[part][0] = command->words[0];
}

void part_drive_set_turn_acceleration_y(int index, PartDrive *drive,
                                        const PartDriveCommand *command,
                                        int part)
{
    drive->turn_accelerations[part][1] = command->words[0];
}

void part_drive_set_turn_acceleration_z(int index, PartDrive *drive,
                                        const PartDriveCommand *command,
                                        int part)
{
    drive->turn_accelerations[part][2] = command->words[0];
}

void part_drive_set_part_offset(int index, PartDrive *drive,
                                const PartDriveCommand *command, int part)
{
    drive->part_offsets[part] = command->words[0];
}

#define SET_VELOCITY_STEPS 120.0F

void part_drive_set_velocities(Unit *unit, const Vector *from, const Vector *to)
{
    PartDrive *drive = 0;
    ObjectState *state = &object_states[unit->record];
    unsigned int i;
    for (i = 0; i < PART_DRIVES; i++) {
        if (state == part_drives[i].owner) {
            drive = &part_drives[i];
            break;
        }
    }
    if (i == PART_DRIVES) {
        return;
    }
    const Vector *start = from;
    const Vector *goal = to;
    for (int j = 0; j < PART_DRIVE_SET_VELOCITIES_PARTS; j++, start++, goal++) {
        Vector velocity;
        vector_subtract(&velocity, goal, start);
        velocity.y = 0.0F;
        vector_scale(&velocity, &velocity, 1.0F / SET_VELOCITY_STEPS);
        drive->velocities[j].x = velocity.x;
        drive->velocities[j].z = velocity.z;
    }
}
