#include <dsound.h>
#include <math.h>
#include "character/query.h"
#include "file/loaded.h"
#include "item/table.h"
#include "math/float_quotient.h"
#include "math/float_word.h"
#include "save/system_save.h"
#include "sound/bank.h"
#include "sound/channel.h"
#include "sound/hooks.h"
#include "sound/play.h"
#include "sound/table.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// a filter of the sound table, as sound_filter_describe reads it
struct SoundFilter {
    int unk_0;
    int unk_4;
    float frequency; // in hertz
    int cut; // in thousandths of a decibel
    float frequency_second; // in hertz
    int coefficient_3;
    int quality; // the Q coefficient, in thousandths
};

int sound_level(int kind, int sound);
int sound_percent(int kind, int sound);
void sound_filter_describe(DSFILTERDESC *filter, const SoundFilter *source);

static inline SoundFilter *sound_filters(void)
{
    SoundTable *table = SOUND_TABLE;
    if (table->filters) {
        return (SoundFilter *)((char *)table + table->filters);
    }
    return 0;
}

#define FILTER_RATE 48000.0F // the sample rate, in hertz

// clamp the coefficient to -8 below the lower frequency and 0 above the upper
// frequency. both bounds are in hertz
#define FILTER_FREQUENCY_LOWEST 30.0F
#define FILTER_FREQUENCY_HIGHEST 8000.0F

#define LN_2 0.6931

// low 16 bits of log2(2 * sin(pi * frequency / FILTER_RATE)) in units of 1/4096
static inline int filter_frequency_coefficient(float frequency)
{
    if (FILTER_FREQUENCY_LOWEST > frequency) {
        return 0x8000;
    }
    if (frequency > FILTER_FREQUENCY_HIGHEST) {
        return 0;
    }
    return (int)(log(2.0F * sin((FLOAT_QUOTIENT(frequency, FILTER_RATE)) *
                                3.1415927F)) *
                 (4096.0 / LN_2)) &
           0xffff;
}

// the filter that sound_filter_select or channels_filter_set last made
DSFILTERDESC sound_filter;

int sound_number_split(int sound, int *family, int *kind)
{
    int split = 0;
    *family = UNIT_NO_FAMILY;
    *kind = 0;
    if (sound >= SOUND_BANK_CHARACTER && sound < SOUND_BANK_STAGE) {
        split = 1;
        *kind = (sound >> 8) & 0xffff;
        // @hack link: the last arm tests a condition that can't fail
        // instead of using else. the test keeps sound_number_split out of
        // line at its calls
        if (sound < SOUND_BANK_OBJECT) {
            *family = UNIT_CHARACTER;
        } else if (sound < SOUND_BANK_ITEM) {
            *family = UNIT_OBJECT;
        } else if (SOUND_BANK_OBJECT <= sound) {
            *family = UNIT_ITEM;
        }
    }
    return split;
}

// search both tables for the first entry matching owner and weapon. play at the
// victim and return the sound or SOUND_NONE. a missing or non-character owner
// can only match KIND_SOUND_ANY
int unit_kind_sound_play(Unit *owner, Unit *unit, unsigned short weapon)
{
    int sound = SOUND_NONE;
    KindSoundList *list = kind_sound_lists();
    int more = 1;
    unsigned short owner_family = UNIT_NO_FAMILY;
    unsigned short owner_kind = SOUND_NO_KIND;
    if (owner) {
        owner_family = owner->family;
        owner_kind = owner->kind;
    }
    int index = unit - units;
    int i = 0;
    while (more) {
        if (list->kind == KIND_SOUNDS_END) {
            more = 0;
        }
        if (unit->kind == list->kind) {
            KindSound *entry = kind_sounds_at(kind_sound_lists()[i].sounds);
            while (!(entry->kind == KIND_SOUND_ANY &&
                     entry->value == KIND_SOUNDS_END_VALUE)) {
                if (owner_family == UNIT_CHARACTER &&
                        owner_kind == entry->kind ||
                    entry->kind == KIND_SOUND_ANY) {
                    if (entry->match == KIND_SOUND_BY_CATEGORY &&
                            entry->value == item_category(weapon) ||
                        entry->match == KIND_SOUND_BY_KIND &&
                            entry->value == weapon) {
                        switch (entry->mode) {
                        case SOUND_PICK_ITSELF:
                            sound = entry->sound;
                            break;
                        case SOUND_PICK_GRID:
                            sound = sound_pick_from_grid(entry->sound, index);
                            break;
                        case SOUND_PICK_VARIANT:
                            sound = sound_pick_variant(entry->sound);
                            break;
                        }
                        more = 0;
                        break;
                    }
                }
                entry++;
            }
        }
        list++;
        i++;
    }
    if (sound != SOUND_NONE) {
        sound_start(sound, index, 0, &units[index].positions[0]);
    }
    return sound;
}

// the partitions that streams read from. the file of a sound there is one less
// than its number
#define MUSIC_PARTITION 0
#define STREAM_SOUND_PARTITION 0x7f

void music_places(int music, int *partition, int *file)
{
    *partition = MUSIC_PARTITION;
    *file = music - 1;
}

void stream_places(int sound, int *partition, int *file)
{
    *partition = STREAM_SOUND_PARTITION;
    *file = sound - 1;
}

const char *music_name(int music)
{
    SoundTable *table = SOUND_TABLE;
    // @bug memory: music == music_list()->count skips the fallback and reads an
    // offset past the list
    if (music > music_list()->count || music < 0) {
        music = 0;
    }
    // @hack spelling: byte arithmetic from entries finds the offset. indexing
    // an array of offsets with music reaches the same slot
    int offset =
        *(int *)((char *)table + (music_list()->entries + music * sizeof(int)));
    const char *name = 0;
    if (offset) {
        name = (char *)table + offset;
    }
    return name;
}

const char *stream_sound_name(int sound)
{
    SoundTable *table = SOUND_TABLE;
    // @bug memory: sound == stream_sound_list()->count skips the fallback and
    // reads an offset past the list
    if (sound > stream_sound_list()->count || sound < 0) {
        sound = 0;
    }
    // @hack spelling: the code sums the offset address from entries by hand.
    // indexing an offset array with sound reaches the same slot
    int offset = *(int *)((char *)table +
                          (stream_sound_list()->entries + sound * sizeof(int)));
    const char *name = 0;
    if (offset) {
        name = (char *)table + offset;
    }
    return name;
}

int sound_volume(int kind, int sound, int *terms)
{
    int level = sound_level(kind, sound);
    int percent = sound_percent(kind, sound);
    int volume = percent * level * 100 / (100 * 100);
    if (terms) {
        *terms++ = level;
        *terms++ = 100;
        *terms++ = percent;
        *terms = volume;
    }
    return volume;
}

int sound_level(int kind, int sound)
{
    int level = 100;
    if (kind == SOUND_KIND_MUSIC) {
        if (sound < music_list()->count && sound >= 0) {
            if (music_mixes()[sound].level_kind != SOUND_MIX_MUSIC_LEVEL) {
                level = effects_level;
            } else {
                level = music_level;
            }
        }
    } else if (kind == SOUND_KIND_STREAM) {
        // @bug memory: SOUND_STREAM makes the signed number negative, so the
        // bounds check always passes. an invalid stream index reads past the
        // mix table
        if (sound < stream_sound_list()->count) {
            unsigned char level_kind = stream_sound_level_kind(sound);
            if (level_kind == SOUND_MIX_STREAM_LEVEL) {
                level = stream_sound_level;
            } else if (level_kind != SOUND_MIX_MUSIC_LEVEL) {
                level = effects_level;
            } else {
                level = music_level;
            }
        }
    } else {
        // @hack redundant: every range from SOUND_BANK_NONE on gets
        // effects_level, yet the code tests each one. one plain else can
        // take them all
        if (sound < SOUND_BANK_NONE) {
            level = common_bank_level;
        } else if (sound < SOUND_BANK_CHARACTER) {
            level = effects_level;
        } else if (sound < SOUND_BANK_STAGE) {
            level = effects_level;
        } else if (sound < SOUND_BANK_MAP) {
            level = effects_level;
        } else if (sound < SOUND_BANK_SCENE) {
            level = effects_level;
        } else if (sound < SOUND_STREAM) {
            level = effects_level;
        }
    }
    return level;
}

int sound_percent(int kind, int sound)
{
    unsigned char percent = 100;
    if (kind == SOUND_KIND_MUSIC) {
        if (sound < music_list()->count && sound >= 0) {
            percent = music_mixes()[sound].percent;
        }
    } else if (kind == SOUND_KIND_STREAM) {
        // @bug memory: a SOUND_STREAM number passes this, as in sound_level
        if (sound < stream_sound_list()->count) {
            percent = stream_sound_percent(sound);
        }
    }
    return percent;
}

void sound_filter_select(SoundBank *bank, int sound)
{
    if (sound_filter_next) {
        return;
    }
    if (!channels_filtered) {
        return;
    }
    SoundExtra *extra = sound_extra(bank, sound);
    if (!extra) {
        return;
    }
    if (!extra->filter) {
        return;
    }
    sound_filter_describe(&sound_filter, &sound_filters()[extra->filter]);
    sound_filter_next = &sound_filter;
}

void channels_filter_set(int set)
{
    for (int i = 0; i < SOUND_CHANNELS; i++) {
        ChannelUse *use = &channel_uses[i];
        if (!use->sound || use->unit == CHANNEL_FREE_UNIT) {
            continue;
        }
        // @hack redundant: sound_extra already applies SOUND_INDEX
        SoundExtra *extra = sound_extra(use->bank, SOUND_INDEX(use->sound));
        if (!extra || !extra->filter) {
            continue;
        }
        if (set) {
            sound_filter_describe(&sound_filter,
                                  &sound_filters()[extra->filter]);
        } else {
            channel_filter_default(i, &sound_filter);
        }
        channel_filter_set(&sound_filter, i);
    }
}

// the most a filter cuts, in decibels
#define FILTER_CUT_MOST 22.5F

// convert cut from thousandths to whole decibels with integer division. update
// the coefficients without changing the filter mode
void sound_filter_describe(DSFILTERDESC *filter, const SoundFilter *source)
{
    filter->adwCoefficients[0] =
        filter_frequency_coefficient(source->frequency);
    float cut = source->cut / 1000;
    if (cut > FILTER_CUT_MOST) {
        cut = FILTER_CUT_MOST;
    }
    unsigned int gain =
        FLOAT_WORD(pow(10.0, FLOAT_QUOTIENT(cut, -20.0)) * FILTER_GAIN_ONE);
    if (gain > 0xffff) {
        gain = 0xffff;
    }
    filter->adwCoefficients[1] = gain;
    filter->adwCoefficients[2] =
        filter_frequency_coefficient(source->frequency_second);
    filter->adwCoefficients[3] = source->coefficient_3 >= 0
                                     ? source->coefficient_3
                                     : 0xc000 - source->coefficient_3;
    filter->dwQCoefficient = source->quality / 1000;
}

int unit_weapon_sound_play(int unit, int sound)
{
    int played = 0;
    Unit *striker = &units[unit];
    Unit *owner = &units[unit];
    unit_blow_striker_and_owner(&units[unit], &striker, &owner);
    int owner_index = SOUND_NO_UNIT;
    if (owner) {
        owner_index = owner - units;
    }
    unsigned short kind = SOUND_BANK_ID(sound);
    if (striker) {
        bool play = false;
        if (sound >= SOUND_BANK_OBJECT && sound < SOUND_BANK_STAGE) {
            if (striker->kind != kind) {
                play = true;
            }
        } else if (sound >= SOUND_BANK_CHARACTER && sound < SOUND_BANK_OBJECT) {
            if (units[unit].kind != kind &&
                !(owner && units[owner_index].kind == kind &&
                  striker->kind == ITEM_HAND)) {
                play = true;
            }
        } else {
            play = true;
        }
        if (play) {
            unit_kind_sound_play(owner, &units[unit], striker->kind);
            played = 1;
        }
    }
    return played;
}
