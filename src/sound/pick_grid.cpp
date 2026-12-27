#include <stdlib.h>
#include "file/block.h"
#include "file/loaded.h"
#include "file/rows.h"
#include "item/unit.h"
#include "sound/play.h"
#include "sound/table.h"
#include "unit/unit.h"

// rows always occupy GRID_COLUMNS entries even if fewer columns are active
struct SoundGrid {
    int sounds; // the offset of the sounds' numbers, row by row
    unsigned short rows;
    unsigned short columns;
};

SoundBank *kind_bank_on_unit(int family, int kind, int unit);

static inline SoundGrid *sound_grid(void)
{
    SoundTable *table = SOUND_TABLE;
    if (table->grid) {
        return (SoundGrid *)((char *)table + table->grid);
    }
    return 0;
}

static inline int *sound_grid_sounds(SoundGrid *grid)
{
    int *sounds = 0;
    int offset = grid->sounds;
    if (offset) {
        sounds = (int *)((char *)SOUND_TABLE + offset);
    }
    return sounds;
}

static inline SoundBank *unit_kind_bank(int unit, int family, int kind)
{
    SoundBank *bank = 0;
    if (family != UNIT_NO_FAMILY && family == units[unit].family &&
        kind == units[unit].kind) {
        bank = units[unit].sound_bank;
    }
    return bank;
}

int sound_pick_from_grid(int sound, int unit)
{
    if (sound != 0) {
        return -1;
    }
    SoundGrid *grid = sound_grid();
    int *sounds = sound_grid_sounds(sound_grid());
    int rows = grid->rows;
    int columns = grid->columns;
    if (rows == 0) {
        return -1;
    }
    int row = rand() % rows;
    if (rows != 1 && row == grid_picks[unit].row) {
        row = (row + 1) % rows;
    }
    if (columns == 0) {
        return -1;
    }
    int column = rand() % columns;
    if (rows == 1 && column == grid_picks[unit].column) {
        column = (column + 1) % columns;
    }
    char fresh[GRID_ROWS][GRID_COLUMNS];
    for (int i = 0; i < rows; i++) {
        for (int j = 0; j < columns; j++) {
            fresh[i][j] = 1;
        }
    }
    for (int i = 0; i < rows; i++) {
        for (int j = 0; j < columns; j++) {
            for (int k = 0; k < GRID_PICKS_RECENT; k++) {
                if (sounds[i * GRID_COLUMNS + j] == grid_picks_recent[k]) {
                    fresh[i][j] = 0;
                    break;
                }
            }
        }
    }
    if (!fresh[row][column]) {
        for (int i = 0; rows > i; i++) {
            int r = (row + i) % rows;
            int j;
            int c;
            for (j = 0; columns > j; j++) {
                c = (column + j) % columns;
                if (fresh[r][c]) {
                    break;
                }
            }
            if (columns > j) {
                row = r;
                column = c;
                break;
            }
        }
    }
    int pick = sounds[row * GRID_COLUMNS + column];
    grid_picks[unit].row = row;
    grid_picks[unit].column = column;
    grid_picks[unit].sound = pick;
    if (++grid_latest_pick >= GRID_PICKS_RECENT) {
        grid_latest_pick = 0;
    }
    grid_picks_recent[grid_latest_pick] = pick;
    return pick;
}

SoundBank *unit_sound_bank(int unit, int sound)
{
    int family;
    int kind;
    SoundBank *bank = 0;
    if (sound_number_split(sound, &family, &kind)) {
        // @hack redundant: the test of unit, which kind_bank_on_unit makes
        if (unit < UNITS) {
            bank = kind_bank_on_unit(family, kind, unit);
        }
        if (!bank && units[0].family == UNIT_CHARACTER) {
            bank = kind_bank_on_unit(family, kind, 0);
        }
        if (!bank) {
            bank = (SoundBank *)kind_file_address(units[0].stage, family, kind,
                                                  0, UNIT_ROW_SOUND_BANK);
        }
        if (!bank) {
            bank = (SoundBank *)kind_file_address(FILE_KEY_NONE, family, kind,
                                                  0, UNIT_ROW_SOUND_BANK);
        }
    }
    return bank;
}

// search the unit and its attachments for the first bank of this family and
// kind. return null for a miss or an index >= UNITS
SoundBank *kind_bank_on_unit(int family, int kind, int unit)
{
    SoundBank *bank = 0;
    if (unit < UNITS) {
        bank = unit_kind_bank(unit, family, kind);
        if (!bank) {
            unsigned char hanging[UNITS];
            // @hack redundant: the cast of the count to a byte
            int count = (unsigned char)units_on_carrier(unit, hanging);
            for (int i = 0; count > i; i++) {
                bank = unit_kind_bank(hanging[i], family, kind);
                if (bank) {
                    break;
                }
            }
        }
    }
    return bank;
}
