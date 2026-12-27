#include <dsound.h>
#include <stdlib.h>
#include "file/block.h"
#include "file/directory.h"
#include "file/loaded.h"
#include "file/rows.h"
#include "game/play.h"
#include "map/frame.h"
#include "map/map.h"
#include "math/vector.h"
#include "scene/list.h"
#include "sound/bank.h"
#include "sound/channel.h"
#include "sound/hooks.h"
#include "sound/play.h"
#include "sound/table.h"
#include "stage/stage.h"

// the numbers in a sound's row: its own, then stand-ins for surfaces 1 to 17
#define SURFACE_SOUNDS 18

struct SoundSurfaceTable {
    int entries; // the offset of its rows
    int count;
};

struct SoundVariantTable {
    int entries; // the offset of its SoundVariants
    int count;
};

struct SoundVariant {
    int numbers; // the offset of its variants' numbers
    int count;
    int sound;
};

static inline SoundSurfaceTable *sound_surface_table(void)
{
    SoundTable *table = SOUND_TABLE;
    if (table->surfaces) {
        return (SoundSurfaceTable *)((char *)table + table->surfaces);
    }
    return 0;
}

static inline int *sound_surface_row(int row)
{
    return (int *)((char *)SOUND_TABLE + (sound_surface_table()->entries +
                                          row * SURFACE_SOUNDS * sizeof(int)));
}

static inline SoundVariantTable *sound_variant_table(void)
{
    SoundTable *table = SOUND_TABLE;
    if (table->variants) {
        return (SoundVariantTable *)((char *)table + table->variants);
    }
    return 0;
}

static inline SoundVariant *sound_variant(int i)
{
    return (SoundVariant *)((char *)SOUND_TABLE +
                            (sound_variant_table()->entries +
                             i * sizeof(SoundVariant)));
}

static inline int *sound_variant_numbers(SoundVariant *variant)
{
    int *numbers = 0;
    int offset = variant->numbers;
    if (offset) {
        numbers = (int *)((char *)SOUND_TABLE + offset);
    }
    return numbers;
}

// @hack link: mix_bins_or_widened duplicates mix_bins_or from hooks.cpp, taking
// set as an int. one shared helper fits both uses, but the int holds the code
// of bank_sound_play in place
static inline DSMIXBINS *mix_bins_or_widened(int set, DSMIXBINS *fallback)
{
    if (!set) {
        return fallback;
    }
    return &sound_mix_bin_sets[set];
}

SoundBank *sound_bank_find(int sound, int unit)
{
    SoundBank *bank = 0;
    // @hack redundant: the chain's last test, sound < SOUND_STREAM, which
    // every number that reaches it passes
    if (sound < SOUND_BANK_NONE) {
        bank = (SoundBank *)common_bank;
    } else if (sound < SOUND_BANK_CHARACTER) {
        // a number of SOUND_BANK_NONE's range finds no bank
    } else if (sound < SOUND_BANK_STAGE) {
        bank = unit_sound_bank(unit, sound);
    } else if (sound < SOUND_BANK_MAP) {
        // @hack redundant: bank set to null again
        bank = 0;
        // @bug memory: with no stage, player_stage_index is STAGE_NONE, and
        // this reads past stages
        if (stages[player_stage_index].used &&
            SOUND_BANK_ID(sound) == stages[player_stage_index].id) {
            bank = stages[player_stage_index].bank;
        }
    } else if (sound < SOUND_BANK_SCENE) {
        unsigned short map = SOUND_BANK_ID(sound);
        // @hack redundant: bank set to null again
        bank = 0;
        if (map == map_current ||
            map_row_file(map, MAP_ROW_SOUND_BANK) ==
                map_row_file(map_current, MAP_ROW_SOUND_BANK)) {
            bank = (SoundBank *)map_file_of_kind_address(map_frame_current,
                                                         FILE_SOUND_BANK);
        }
    } else if (sound < SOUND_STREAM) {
        bank = scene_sound_bank();
    }
    return bank;
}

// fallback mix bins for a missing bank entry. channel_play ignores them
#define SOUND_MIX_BINS_NONE 0xff

int bank_sound_play(SoundBank *bank, int sound, int gain, int volume,
                    const Vector *position, int flags)
{
    int index = SOUND_INDEX(sound);
    int set;
    if (index >= bank->count) {
        set = SOUND_MIX_BINS_NONE;
    } else {
        SoundHeader *header =
            (SoundHeader *)((char *)bank +
                            (bank->offsets[index] & ~SOUND_HAS_EXTRA));
        set = header->mix_bins;
    }
    int channel = channel_find_free_and_stop_oldest();
    if (channel != -1) {
        SoundRequest request;
        request.channel = channel;
        request.bank = bank;
        request.sound = sound;
        request.gain = gain;
        request.volume = volume;
        request.position = position;
        request.play_flags = flags;
        request.filter = sound_filter_next;
        request.mix_bins = 0;
        if (position) {
            // @hack redundant: the fallback for set 0 is set 0 itself.
            // &sound_mix_bin_sets[set] gives the same pointer
            request.mix_bins = mix_bins_or_widened(set, &sound_mix_bin_sets[0]);
        }
        request.given = 0;
        channel_play(&request);
    }
    sound_filter_next = 0;
    return channel;
}

int sound_on_surface(int sound, int surface)
{
    int result = sound;
    for (int i = 0; sound_surface_table()->count > i; i++) {
        if (sound == sound_surface_row(i)[0]) {
            if (surface < SURFACE_SOUNDS) {
                result = sound_surface_row(i)[surface];
            }
            break;
        }
    }
    return result;
}

int sound_pick_variant(int sound)
{
    int result;
    int i;
    // @hack redundant: result set for a sound of 0. every path sets it again
    if (sound == 0) {
        result = 0;
    }
    for (i = 0; sound_variant_table()->count > i; i++) {
        SoundVariant *variant = sound_variant(i);
        if (sound == variant->sound) {
            int *numbers = sound_variant_numbers(sound_variant(i));
            int count = variant->count;
            if (count != 0) {
                result = numbers[rand() % count];
                break;
            }
        }
    }
    if (sound_variant_table()->count <= i) {
        result = sound;
    }
    return result;
}
