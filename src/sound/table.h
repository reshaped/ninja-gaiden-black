// load the sound table before looking up tracks, streams, substitutions or hit
// sounds. offsets are relative to the start of the table. zero means no entry
#ifndef SOUND_TABLE_H
#define SOUND_TABLE_H

#include <dsound.h>

#include "file/loaded.h"
#include "sound/play.h"

// the file at LOADED_SOUND_TABLE (file/loaded.h)
#define SOUND_TABLE ((SoundTable *)loaded_files[LOADED_SOUND_TABLE].data)

// how a SoundPick or a KindSound picks from its sound
#define SOUND_PICK_ITSELF 0
#define SOUND_PICK_GRID 1 // by sound_pick_from_grid
#define SOUND_PICK_VARIANT 2 // by sound_pick_variant

#define KIND_SOUND_ANY 0xffff // any owner, including none
// paired with KIND_SOUND_ANY to end the entry list
#define KIND_SOUNDS_END_VALUE 0x1c
// terminator for the list of KindSoundList records
#define KIND_SOUNDS_END 0xffff

// KindSound.match: which weapons a KindSound answers
#define KIND_SOUND_BY_CATEGORY 0 // those whose item category is value
#define KIND_SOUND_BY_KIND 1 // compare the weapon's item kind to value
// accept any weapon. unit_weapon_sound_play ignores this mode
#define KIND_SOUND_ALWAYS 0x80

#define SOUND_CLASS_NONE 0xff // the class of a move that has none

// unknown SoundMix.level_kind values use SOUND_MIX_EFFECTS_LEVEL
#define SOUND_MIX_MUSIC_LEVEL 0
#define SOUND_MIX_EFFECTS_LEVEL 1
// stream_sound_level for a stream sound, but effects_level for a music
#define SOUND_MIX_STREAM_LEVEL 2

// table-relative offsets. weapon is the striker's item kind or ITEM_HAND for
// other strikers. characters use their first equipped item. each one-byte class
// groups kinds, weapons or moves
struct SoundTable {
    int music; // a SoundList
    int stream_sounds; // a SoundList
    int music_mixes; // a SoundMix for each music
    int stream_sound_mixes; // a SoundMix for each stream sound
    char unk_10[0x20];
    int surfaces; // for sound_on_surface
    int grid; // for sound_pick_from_grid
    int variants; // for sound_pick_variant
    int kind_sounds; // KindSoundLists, ended by one of KIND_SOUNDS_END
    // two SoundPickTables followed by two arrays of list offsets. striker lists
    // use victim class as the index. victim lists use striker class
    int picks_by_weapon; // the striker's weapon
    int picks_by_struck_weapon; // the weapon of a character struck
    int picks_by_striker_class;
    int picks_by_kind_class; // the class of the kind struck
    // three arrays of classes: of each unit kind, of each weapon, and of each
    // move of a striker
    int kind_classes;
    int weapon_classes;
    int move_classes;
    int filters; // the filters that SoundExtra.filter indexes (sound/bank.h)
};

struct SoundList {
    // the offset of an array of offsets, one for each sound's file name
    int entries;
    int count;
};

struct SoundMix {
    unsigned char percent; // its volume, as a percent of its level
    unsigned char level_kind; // a SOUND_MIX_ level
    // an index in sound_mix_bin_sets (sound/hooks.h), or 0 for the default
    unsigned char mix_bins;
};

struct SoundPickTable {
    // the offset of an array of offsets, one for each weapon's list of picks
    int entries;
    unsigned int count;
};

struct SoundPick {
    unsigned short mode; // a SOUND_PICK_
    int sound;
};

// a sound for the blows of some owners and weapons. the blow's owner must be a
// character of kind. for KIND_SOUND_ANY it can be any unit, or none. match and
// value say which weapons
struct KindSound {
    unsigned short kind;
    unsigned short match; // a KIND_SOUND_BY_ or KIND_SOUND_ALWAYS
    unsigned short value;
    unsigned short mode; // a SOUND_PICK_
    int sound;
};

// the sounds of blows on a unit kind
struct KindSoundList {
    unsigned short kind;
    unsigned short table; // a HIT_SOUNDS_ (sound/play.h)
    int sounds; // the offset of its KindSounds
};

// each of these returns a part of the table, or null if it has none
inline SoundList *music_list(void)
{
    SoundTable *table = SOUND_TABLE;
    if (table->music) {
        return (SoundList *)((char *)table + table->music);
    }
    return 0;
}
inline SoundList *stream_sound_list(void)
{
    SoundTable *table = SOUND_TABLE;
    if (table->stream_sounds) {
        return (SoundList *)((char *)table + table->stream_sounds);
    }
    return 0;
}
inline SoundMix *music_mixes(void)
{
    SoundTable *table = SOUND_TABLE;
    if (table->music_mixes) {
        return (SoundMix *)((char *)table + table->music_mixes);
    }
    return 0;
}
inline SoundMix *stream_sound_mixes(void)
{
    SoundTable *table = SOUND_TABLE;
    if (table->stream_sound_mixes) {
        return (SoundMix *)((char *)table + table->stream_sound_mixes);
    }
    return 0;
}
inline KindSoundList *kind_sound_lists(void)
{
    SoundTable *table = SOUND_TABLE;
    KindSoundList *lists;
    if (table->kind_sounds) {
        lists = (KindSoundList *)((char *)table + table->kind_sounds);
    } else {
        lists = 0;
    }
    return lists;
}
inline KindSound *kind_sounds_at(int offset)
{
    KindSound *sounds = 0;
    if (offset) {
        sounds = (KindSound *)((char *)SOUND_TABLE + offset);
    }
    return sounds;
}
inline unsigned char *sound_table_bytes(SoundTable *table, int offset)
{
    if (offset) {
        return (unsigned char *)table + offset;
    }
    return 0;
}
inline SoundPickTable *sound_pick_table_by_weapon(void)
{
    SoundTable *table = SOUND_TABLE;
    if (table->picks_by_weapon) {
        return (SoundPickTable *)((char *)table + table->picks_by_weapon);
    }
    return 0;
}
inline SoundPickTable *sound_pick_table_by_struck_weapon(void)
{
    SoundTable *table = SOUND_TABLE;
    if (table->picks_by_struck_weapon) {
        return (SoundPickTable *)((char *)table +
                                  table->picks_by_struck_weapon);
    }
    return 0;
}
inline int *sound_pick_lists_by_kind_class(void)
{
    SoundTable *table = SOUND_TABLE;
    if (table->picks_by_kind_class) {
        return (int *)((char *)table + table->picks_by_kind_class);
    }
    return 0;
}
inline unsigned char *sound_kind_classes(void)
{
    SoundTable *table = SOUND_TABLE;
    if (table->kind_classes) {
        return (unsigned char *)table + table->kind_classes;
    }
    return 0;
}
inline unsigned char *sound_weapon_classes(void)
{
    SoundTable *table = SOUND_TABLE;
    if (table->weapon_classes) {
        return (unsigned char *)table + table->weapon_classes;
    }
    return 0;
}
inline unsigned char *sound_move_classes(void)
{
    SoundTable *table = SOUND_TABLE;
    if (table->move_classes) {
        return (unsigned char *)table + table->move_classes;
    }
    return 0;
}

// the name of music's file, or null. music must be in the list
inline const char *music_name_unchecked(int music)
{
    SoundTable *table = SOUND_TABLE;
    int *offsets = (int *)((char *)table + music_list()->entries);
    int offset = offsets[music];
    if (offset) {
        return (char *)table + offset;
    }
    return 0;
}

// a stream sound's mix_bins. sound must be listed, and may have SOUND_STREAM
inline unsigned char stream_sound_mix_bins_index(int sound)
{
    SoundMix *mixes = stream_sound_mixes();
    if ((unsigned int)sound >= SOUND_STREAM) {
        sound -= SOUND_STREAM;
    }
    return mixes[sound].mix_bins;
}

// how many sounds are in music_list, and in stream_sound_list
int music_count(void);
int stream_sound_count(void);
// return a filename or null. indices above the count fall back to entry zero.
// an index equal to the count reads past the array
const char *music_name(int music);
const char *stream_sound_name(int sound);
// give the partition that a sound is read from, and its file there. a stream
// sound can't have SOUND_STREAM
void music_places(int music, int *partition, int *file);
void stream_places(int sound, int *partition, int *file);
// return a stream sound's SoundMix.percent, or its SoundMix.level_kind. sound
// must be in the list, and may have SOUND_STREAM
unsigned char stream_sound_percent(int sound);
unsigned char stream_sound_level_kind(int sound);

// the sound that stands in for sound on surface, or sound itself if the table
// has none. surface must be 0 or more
int sound_on_surface(int sound, int surface);
// one of sound's variants at random, or sound itself if it has none
int sound_pick_variant(int sound);
// the sound that a SOUND_PICK_ mode picks from sound for unit, or SOUND_NONE
// for any other mode
int sound_pick(int sound, int mode, int unit);
// a list of picks, or null. weapon must be below its table's count
SoundPick *sound_picks_by_weapon(int weapon);
SoundPick *sound_picks_by_struck_weapon(int weapon);
SoundPick *sound_picks_by_kind_class(int kind_class);
unsigned char sound_kind_class(int kind);
unsigned char sound_weapon_class(int weapon);

#endif
