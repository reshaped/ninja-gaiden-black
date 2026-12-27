#include <dsound.h>
#ifdef NGB_ARM64
#include <stdexcept>
#include "file/directory.h"
#include "pack_bindings.h"
#endif
#include "camera/view.h"
#include "file/loaded.h"
#include "file/read.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "sound/bank.h"
#include "sound/hooks.h"
#include "sound/play.h"
#include "sound/table.h"
#include "system/task.h"

// the volume pairs of sound_mix_bin_sets, by the set's index
DSMIXBINVOLUMEPAIR sound_mix_bins_0_pairs[8] = {
#include "sound/hooks/sound_mix_bins_0_pairs.inc"
};

DSMIXBINVOLUMEPAIR sound_mix_bins_1_pairs[8] = {
#include "sound/hooks/sound_mix_bins_1_pairs.inc"
};

DSMIXBINVOLUMEPAIR sound_mix_bins_2_pairs[4] = {
#include "sound/hooks/sound_mix_bins_2_pairs.inc"
};

DSMIXBINVOLUMEPAIR sound_mix_bins_3_pairs[2] = {
#include "sound/hooks/sound_mix_bins_3_pairs.inc"
};

DSMIXBINVOLUMEPAIR sound_mix_bins_4_pairs[8] = {
#include "sound/hooks/sound_mix_bins_4_pairs.inc"
};

DSMIXBINS sound_mix_bin_sets[SOUND_MIX_BIN_SETS] = {
#include "sound/hooks/sound_mix_bin_sets.inc"
};

char common_bank[COMMON_BANK_SIZE];

SoundNameHook music_name_hook = 0;

SoundVolumeHook sound_volume_hook = 0;

SoundPlaceHook music_places_hook = 0;

SoundPlaceHook stream_places_hook = 0;

ChannelFreedHook channel_freed_hook = 0;

SoundMixBinsHook sound_mix_bins_hook = 0;

SoundCountHook music_count_hook = 0;

SoundCountHook stream_sound_count_hook = 0;

// @hack link: mix_bins_or duplicates mix_bins_or_widened from table.cpp, with a
// byte for set. one helper can replace the pair, but the byte holds the code of
// sound_mix_bins in place
inline DSMIXBINS *mix_bins_or(unsigned char set, DSMIXBINS *fallback)
{
    if (!set) {
        return fallback;
    }
    return &sound_mix_bin_sets[set];
}

int sound_pick(int sound, int mode, int unit)
{
    int pick = SOUND_NONE;
    switch (mode) {
    case SOUND_PICK_ITSELF:
        pick = sound;
        break;
    case SOUND_PICK_GRID:
        pick = sound_pick_from_grid(sound, unit);
        break;
    case SOUND_PICK_VARIANT:
        pick = sound_pick_variant(sound);
        break;
    }
    return pick;
}

SoundPick *sound_picks_by_weapon(int weapon)
{
    SoundTable *table = SOUND_TABLE;
    int *offsets =
        (int *)((char *)table + sound_pick_table_by_weapon()->entries);
    int offset = offsets[weapon];
    SoundPick *picks = 0;
    if (offset) {
        picks = (SoundPick *)((char *)table + offset);
    }
    return picks;
}

SoundPick *sound_picks_by_struck_weapon(int weapon)
{
    SoundTable *table = SOUND_TABLE;
    int *offsets =
        (int *)((char *)table + sound_pick_table_by_struck_weapon()->entries);
    int offset = offsets[weapon];
    SoundPick *picks = 0;
    if (offset) {
        picks = (SoundPick *)((char *)table + offset);
    }
    return picks;
}

SoundPick *sound_picks_by_kind_class(int kind_class)
{
    int offset = sound_pick_lists_by_kind_class()[kind_class];
    SoundPick *picks = 0;
    if (offset) {
        picks = (SoundPick *)((char *)SOUND_TABLE + offset);
    }
    return picks;
}

unsigned char sound_kind_class(int kind)
{
    return sound_kind_classes()[kind];
}

unsigned char sound_weapon_class(int weapon)
{
    return sound_weapon_classes()[weapon];
}

int music_count(void)
{
    return music_list()->count;
}

int stream_sound_count(void)
{
    return stream_sound_list()->count;
}

unsigned char stream_sound_percent(int sound)
{
    SoundMix *mixes = stream_sound_mixes();
    if ((unsigned int)sound >= SOUND_STREAM) {
        sound -= SOUND_STREAM;
    }
    return mixes[sound].percent;
}

unsigned char stream_sound_level_kind(int sound)
{
    SoundMix *mixes = stream_sound_mixes();
    if ((unsigned int)sound >= SOUND_STREAM) {
        sound -= SOUND_STREAM;
    }
    return mixes[sound].level_kind;
}

void channel_use_clear(int channel)
{
    channel_uses[channel].paused = 0;
    channel_uses[channel].sound = 0;
    channel_uses[channel].unit = CHANNEL_FREE_UNIT;
    channel_uses[channel].position = 0;
}

DSMIXBINS *sound_mix_bins(int kind, int sound)
{
    DSMIXBINS *bins = &sound_mix_bin_sets[SOUND_MIX_BINS_STREAM];
    if (kind == SOUND_KIND_MUSIC) {
        return mix_bins_or(music_mixes()[sound].mix_bins,
                           &sound_mix_bin_sets[SOUND_MIX_BINS_MUSIC]);
    }
    if (kind == SOUND_KIND_STREAM) {
        bins = mix_bins_or(stream_sound_mix_bins_index(sound),
                           &sound_mix_bin_sets[SOUND_MIX_BINS_STREAM]);
    }
    return bins;
}

// how far past camera.view_near the listener's eye stands, back along the third
// row of camera_matrices.view
#define LISTENER_PAST_NEAR 5.0F

void sound_listener_matrix_set(void)
{
    __declspec(align(16)) Matrix view;
    Vector eye;
    matrix_copy_inline(&matrix_current, &camera_matrices.view);
    matrix_translate_xyz_z_first(0.0F, 0.0F,
                                 -(camera.view_near + LISTENER_PAST_NEAR));
    eye.x = matrix_current.m[12];
    eye.y = matrix_current.m[13];
    eye.z = matrix_current.m[14];
    // nothing reads the inverse, which the copy below replaces
    matrix_invert_rigid();
    matrix_look_at(&view, &eye, &camera.target, camera.roll);
    matrix_copy_inline(&matrix_current, &view);
}

void common_bank_load(void)
{
#ifdef NGB_ARM64
    unsigned int size =
        loaded_directory->directory->files[COMMON_BANK_FILE].size;
    if (size > sizeof common_bank) {
        throw std::runtime_error("common sound bank exceeds its buffer");
    }
#endif
    read_queue_add(common_bank, COMMON_BANK_FILE);
    while (read_queue_status_inline(COMMON_BANK_FILE)) {
        task_leave(1);
    }
#ifdef NGB_ARM64
    ngb::validate_sound_bank(common_bank, size);
#endif
}
