// after-image commands from the motion of a unit and the script of its item,
// and the fade curves of the after-images

#include <math.h>
#include <string.h>
#include "effect/afterimage.h"
#include "math/angle.h"
#include "model/file.h"
#include "model/model.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// which after-images unit_afterimage_slot indexes
#define AFTERIMAGE_KIND_FROZEN 2
#define AFTERIMAGE_KIND_POSED 3

// last AFTERIMAGE_KIND_ started on each unit
unsigned char unit_afterimage_kind[UNITS];

// by unit, 1 once AFTERIMAGE_PART_START has run, even with no free slot
unsigned char unit_part_afterimage_started[UNITS];

void afterimages_reset(void)
{
    memset(unit_afterimage_slot, AFTERIMAGE_NONE, sizeof(unit_afterimage_slot));
    memset(unit_afterimage_kind, 0, sizeof(unit_afterimage_kind));
    memset(unit_part_afterimage_started, 0,
           sizeof(unit_part_afterimage_started));
    part_afterimages_reset();
    unit_afterimages_reset();
}

// the count and each_step of the three FU_SYURI items' posed after-image
#define FU_SYURI_PLACES 4
#define FU_SYURI_EACH_STEP 5 // all nonzero values enable recording

void afterimage_command(unsigned char index, unsigned short command,
                        unsigned short value, unsigned short a,
                        unsigned short b)
{
    Unit *unit = &units[index];
    switch (command) {
    case AFTERIMAGE_PART_START:
        // @hack spelling: each arm sets unit_part_afterimage_started. one
        // assignment could follow the if
        if (value != AFTERIMAGE_EVERY_PART) {
            part_afterimage_start(unit, b, a, value);
            unit_part_afterimage_started[index] = 1;
        } else {
            int parts = model_file_info(unit->model->file)->part_count;
            for (int i = 0; i < parts; i++) {
                part_afterimage_start(unit, b, a, i);
            }
            unit_part_afterimage_started[index] = 1;
        }
        break;
    case AFTERIMAGE_PART_FADE:
        if (value != AFTERIMAGE_EVERY_PART) {
            part_afterimage_fade(unit, value, a);
        } else {
            int parts = model_file_info(unit->model->file)->part_count;
            for (int i = 0; i < parts; i++) {
                part_afterimage_fade(unit, i, a);
            }
        }
        break;
    case AFTERIMAGE_PART_SKIP_FADE:
        if (value != AFTERIMAGE_EVERY_PART) {
            part_afterimage_skip_fade(unit, value);
        } else {
            int parts = model_file_info(unit->model->file)->part_count;
            for (int i = 0; i < parts; i++) {
                part_afterimage_skip_fade(unit, i);
            }
        }
        break;
    case AFTERIMAGE_PART_SET_EASE:
        if (value != AFTERIMAGE_EVERY_PART) {
            part_afterimage_set_ease(unit, value, a, b);
        } else {
            int parts = model_file_info(unit->model->file)->part_count;
            for (int i = 0; i < parts; i++) {
                part_afterimage_set_ease(unit, i, a, b);
            }
        }
        break;
    case AFTERIMAGE_FROZEN_START: {
        unsigned char slot = frozen_afterimage_start(unit, value, a, b);
        unit_afterimage_slot[index] = slot;
        if (slot != AFTERIMAGE_NONE) {
            unit_afterimage_kind[index] = AFTERIMAGE_KIND_FROZEN;
        }
        break;
    }
    case AFTERIMAGE_FROZEN_RECORD:
        frozen_afterimage_record(unit);
        break;
    case AFTERIMAGE_FROZEN_SKIP_FADE:
        frozen_afterimage_skip_fade(unit);
        break;
    case AFTERIMAGE_FROZEN_FADE:
        frozen_afterimage_fade(unit, value);
        break;
    case AFTERIMAGE_FROZEN_SET_EASE:
        frozen_afterimage_set_ease(unit, value, a);
        break;
    case AFTERIMAGE_POSED_START: {
        unsigned char slot;
        if ((unit->kind == ITEM_FU_SYURI || unit->kind == ITEM_FU_SYU2 ||
             unit->kind == ITEM_E_FU_SYU) &&
            unit->family == UNIT_ITEM) {
            slot = posed_afterimage_start(unit, FU_SYURI_PLACES,
                                          FU_SYURI_EACH_STEP,
                                          AFTERIMAGE_RECORD_THROUGH_FADE);
        } else {
            slot = posed_afterimage_start(unit, value, a, b);
        }
        unit_afterimage_slot[index] = slot;
        if (slot != AFTERIMAGE_NONE) {
            unit_afterimage_kind[index] = AFTERIMAGE_KIND_POSED;
        }
        break;
    }
    case AFTERIMAGE_POSED_RECORD:
        posed_afterimage_record(unit);
        break;
    case AFTERIMAGE_POSED_SKIP_FADE:
        posed_afterimage_skip_fade(unit);
        break;
    case AFTERIMAGE_POSED_FADE:
        posed_afterimage_fade(unit, value);
        break;
    case AFTERIMAGE_POSED_SET_EASE:
        posed_afterimage_set_ease(unit, value, a);
        break;
    }
}

void afterimages_queue(Unit *unit, int mesh, int part)
{
    int index = unit - units;
    unsigned char slot = unit_afterimage_slot[index];
    if (system_state.unk_f4) {
        return;
    }
    switch (unit_part_afterimage_started[index]) {
    case 1:
        part_afterimage_queue(part, unit, mesh);
        break;
    }
    if (slot != AFTERIMAGE_NONE) {
        switch (unit_afterimage_kind[index]) {
        case AFTERIMAGE_KIND_FROZEN:
            frozen_afterimage_queue(part, slot, unit, mesh);
            break;
        case AFTERIMAGE_KIND_POSED:
            posed_afterimage_queue(unit, mesh, part, slot);
            break;
        }
    }
}

float afterimage_ease(int ease, int reverse, int total, int step)
{
    float t = (float)step / (float)total;
    switch (ease) {
    case AFTERIMAGE_EASE_SINE_OUT:
        t = sin(t * QUARTER_TURN_RADIANS);
        break;
    case AFTERIMAGE_EASE_SINE_IN:
        t = sin(t * QUARTER_TURN_RADIANS - QUARTER_TURN_RADIANS) + 1.0F;
        break;
    case AFTERIMAGE_EASE_SQUARE:
        t *= t;
        break;
    case AFTERIMAGE_EASE_ABS:
        t = sqrt(t * t);
        break;
    case AFTERIMAGE_EASE_FOURTH:
        t *= t;
        t *= t;
        break;
    case AFTERIMAGE_EASE_SIXTH:
        t = t * t * t;
        t *= t;
        break;
    case AFTERIMAGE_EASE_EIGHTH:
        t *= t;
        t *= t;
        t *= t;
        break;
    }
    if (reverse) {
        t = 1.0F - t;
    }
    return t;
}
