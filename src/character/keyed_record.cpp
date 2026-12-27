#include "character/decision_block.h"
#include "character/file.h"
#include "character/keyed_record.h"
#include "character/move.h"
#include "character/state.h"
#include "save/saved_game.h"
#include "unit/unit.h"

int unit_keyed_struck_word(int *word, unsigned short index, int move,
                           int item_class);

KeyedRecord *unit_keyed_record(Unit *unit, int kind, int move, int key,
                               int value, int id)
{
    KeyedRecord *record = (KeyedRecord *)unit_section(unit, UNIT_KEYED_RECORDS);
    if (!record) {
        return 0;
    }
    int found = 0;
    for (; record->kind != KEYED_END; record++) {
        if (kind != record->kind) {
            continue;
        }
        if (record->tests & KEYED_LEVEL) {
            switch (record->id_or_mode) {
            case KEYED_LEVEL_AT_LEAST:
                if (saved_game.difficulty < record->level) {
                    continue;
                }
                break;
            case KEYED_LEVEL_BELOW:
                if (saved_game.difficulty >= record->level) {
                    continue;
                }
                break;
            default:
                if (saved_game.difficulty != record->level) {
                    continue;
                }
                break;
            }
        }
        switch (record->tests & KEYED_KEY_MASK) {
        case KEYED_KEY_ANY:
            break;
        case KEYED_KEY_MOVE:
            if (move != record->key) {
                continue;
            }
            break;
        case KEYED_KEY_MOVE_LISTED:
            if (!unit_move_listed(unit, move, record->key)) {
                continue;
            }
            break;
        case KEYED_KEY_KEY:
            if (key != record->key) {
                continue;
            }
            break;
        // @hack redundant: all four values of KEYED_KEY_MASK already have cases
        default:
            continue;
        }
        // @hack spelling: keep separate cases for the two encodings of value
        // equality instead of sharing one body
        switch (record->tests & KEYED_VALUE_MASK) {
        case KEYED_VALUE_EQUAL:
            if (value == record->value_key) {
                break;
            }
            continue;
        case KEYED_VALUE_PLUS_ONE:
            if (!record->value_key) {
                break;
            }
            if (value == record->value_key - 1) {
                break;
            }
            continue;
        case KEYED_VALUE_EQUAL_40:
            if (value == record->value_key) {
                break;
            }
            continue;
        }
        if ((record->tests & KEYED_ID) && id != record->id_or_mode) {
            continue;
        }
        found = 1;
        break;
    }
    if (!found) {
        record = 0;
    }
    return record;
}

int player_keyed_rumble(int which, int move, int key)
{
    int rumble = RUMBLE_NONE;
    if (!character_at(0)) {
        return RUMBLE_NONE;
    }
    KeyedRecord *record =
        unit_keyed_record(&units[0], KEYED_PLAYER_RUMBLE, move, key, 0, 0);
    if (record) {
        switch (which) {
        case PLAYER_RUMBLE_HIT:
        case PLAYER_RUMBLE_HIT_ALT:
            rumble = record->word;
            break;
        case PLAYER_RUMBLE_CLASH:
        case PLAYER_RUMBLE_CLASH_ALT:
            rumble = record->second_word;
            break;
        }
    }
    return rumble;
}

float unit_keyed_struck_rate(unsigned short index, int move)
{
    float rate = 0.0F;
    Unit *unit = character_in_range(index);
    if (!unit) {
        return 0.0F;
    }
    KeyedRecord *record =
        unit_keyed_record(unit, KEYED_STRUCK_RATE, move, 0, 0, 0);
    if (record) {
        rate = record->rate;
    }
    return rate;
}

int unit_struck_owner_word(int *word, Unit *unit)
{
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    return unit_keyed_struck_word(word, state->decision.struck_owner,
                                  state->decision.struck_move,
                                  state->decision.struck_item_class);
}

int unit_keyed_struck_word(int *word, unsigned short index, int move,
                           int item_class)
{
    int found = 0;
    Unit *unit = character_in_range(index);
    if (!unit) {
        return 0;
    }
    KeyedRecord *record =
        unit_keyed_record(unit, KEYED_STRUCK_WORD, move, 0, item_class, 0);
    if (record) {
        if (word) {
            *word = record->word;
        }
        found = 1;
    }
    return found;
}

int unit_keyed_loss(int *level, unsigned short index, float *scale, int move,
                    int chains_ended)
{
    int found = 0;
    Unit *unit = character_in_range(index);
    if (!unit) {
        return 0;
    }
    KeyedRecord *record =
        unit_keyed_record(unit, KEYED_LOSS, move, 0, chains_ended, 0);
    if (record) {
        if (level) {
            *level = record->word;
        }
        if (scale) {
            *scale = record->rate;
        }
        found = 1;
    }
    return found;
}

int unit_has_keyed_stance(unsigned short index, int move)
{
    int found = 0;
    Unit *unit = character_in_range(index);
    if (!unit) {
        return 0;
    }
    if (unit_keyed_record(unit, KEYED_STANCE, move, 0, 0, 0)) {
        found = 1;
    }
    return found;
}

int unit_keyed_hit_cooldown(unsigned short index, int move)
{
    int word = 0;
    Unit *unit = character_in_range(index);
    if (!unit) {
        return 0;
    }
    KeyedRecord *record = unit_keyed_record(unit, KEYED_GUARD, move, 0, 0, 0);
    if (record) {
        word = record->word;
    }
    return word;
}
