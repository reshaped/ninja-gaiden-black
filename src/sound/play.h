// music and sound playback by ID, with optional positioning at a unit
#ifndef SOUND_PLAY_H
#define SOUND_PLAY_H

#include "math/vector.h"
#include "sound/bank.h"
#include "sound/channel.h"
#include "sound/hooks.h"
#include "sound/stream.h"
#include "unit/unit.h"

#define SOUND_NONE (-1)
// set the high bit on a sound table index to select a stream
#define SOUND_STREAM 0x80000000
// bank sounds use the low byte as an index, bits 8-23 for the bank id and bits
// 24-25 for SOUND_CUT_BY_HIT and SOUND_KEPT

// each range ends at the next. sounds below SOUND_BANK_NONE use common_bank and
// have no bank id
#define SOUND_BANK_NONE 0x10000000 // finds no bank
// unit sounds use the family range and the unit kind as the bank id
#define SOUND_BANK_CHARACTER 0x20000000
#define SOUND_BANK_OBJECT 0x30000000
#define SOUND_BANK_ITEM 0x40000000
// bank id is the player's stage
#define SOUND_BANK_STAGE 0x50000000
// use map_current or another map with the same third file in MapFileRow
#define SOUND_BANK_MAP 0x60000000
#define SOUND_BANK_SCENE 0x70000000 // the scene's bank. there is no id

#define BANK_SOUND_NUMBER(range, id, index) ((range) | (id) << 8 | (index))
#define SOUND_BANK_ID(sound) ((unsigned short)((sound) >> 8))

#define SOUND_CUT_BY_HIT 0x01000000 // channels_stop_unit_hits stops it
#define SOUND_KEPT 0x02000000 // CHANNELS_UNKEPT leaves it playing

#define SOUND_NO_UNIT UNITS // unattached sound
#define SOUND_NO_KIND 0xffff // no attached unit

// stop, pause, resume and fade all accept CHANNELS_ALL. only stop accepts the
// other two selectors
#define CHANNELS_ALL 0xf6
#define CHANNELS_UNKEPT 0xf7 // skip SOUND_KEPT
#define CHANNELS_FADE_KEPT 0xf8 // fade SOUND_KEPT sounds out
#define KEPT_FADE_FRAMES 10

#define CHANNEL_FREE_UNIT (-1) // a free channel's ChannelUse.unit
#define MUSIC_NONE (-1)

#define MUSIC_FADE_IN_DEFAULT_FRAMES 60

#define REVERB_DEFAULT 19
#define REVERB_PRESETS 25

#define GRID_ROWS 4
#define GRID_COLUMNS 4
#define GRID_PICKS_RECENT 5 // the draws that grid_picks_recent keeps
// sentinel values before a unit's first grid pick
#define GRID_PLACE_NONE 0xff
#define GRID_SOUND_NONE 0xffff

#define HIT_SOUNDS_STRUCK 0
// ACTION_SILENT_PARRY skips the parry sound
#define HIT_SOUNDS_PARRIED 1

// snapshot of sound_volume at playback start. never read back
struct SoundTerms {
    unsigned char level;
    unsigned char scale;
    unsigned char percent;
    unsigned char volume;
};

struct ChannelUse {
    int paused; // 1 from channels_pause until channels_resume
    int sound; // 0 for a free channel
    int unit; // unit index, SOUND_NO_UNIT or CHANNEL_FREE_UNIT
    SoundTerms terms;
    SoundBank *bank;
    const Vector *position; // null for an unplaced sound
};

// music_play_fading_in bypasses this record
struct StreamUse {
    int unk_0; // set to 0. nothing reads it
    int sound; // track id or sound index without SOUND_STREAM
    unsigned short is_stream_sound;
    unsigned short unk_a; // set to 0. nothing reads it
    SoundTerms terms;
    char unk_10[0x10];
};

// last grid pick per unit
struct SoundGridPick {
    unsigned char row;
    unsigned char column;
    int sound; // nothing reads it
};

// unit_hit_sound_replay uses the last hit. a silent hit resets all fields to
// UNIT_NO_FAMILY, SOUND_NO_KIND, SOUND_NO_UNIT and MOVE_NONE. a hit without an
// owner clears just the owner fields
struct UnitHitSound {
    unsigned char family; // victim at impact
    unsigned char owner_family;
    unsigned char striker_family;
    unsigned char owner; // unit index
    unsigned short kind; // victim at impact
    unsigned short owner_kind;
    unsigned short striker_kind;
    unsigned short striker_move;
};

extern ChannelUse channel_uses[SOUND_CHANNELS];
extern StreamUse stream_uses[SOUND_STREAMS];
extern SoundGridPick grid_picks[UNITS];
extern int grid_picks_recent[GRID_PICKS_RECENT]; // a ring of the last draws
extern int grid_latest_pick; // the index of the latest
extern UnitHitSound unit_hit_sounds[UNITS];
// last track requested or MUSIC_NONE, even if no stream was free
extern int music_playing;
// music_fade always uses TRACK_FADE_PLAIN
extern int track_fade_mode;
// applies to bank sounds, music and streams selected by SoundMix. common_bank
// has its own common_bank_level
extern int effects_level;
extern DSI3DL2LISTENER reverb_presets[REVERB_PRESETS];
extern int reverb_preset; // the index of the reverb in force
extern int channels_filtered; // nonzero to play sounds through their filters
// optional filter for the next bank_sound_play
extern DSFILTERDESC *sound_filter_next;

// install the hooks before starting any sound. clears channel, stream, grid and
// hit records without stopping playback
void sound_reset(void);
// stop playback, clear channels_filtered and restore REVERB_DEFAULT. pending
// stream sounds can still start on the next streams_step
void sound_stop_all(void);
// REVERB_DEFAULT removes filters and clears channels_filtered. a negative
// preset selects the default but keeps filters. ignore oversized indices
void sound_reverb_set(int preset);
// update music_level, track_volume and the active tracks
void music_level_set(int level);

// start calls return a channel or stream index. -1 means no free slot or no
// loaded bank. a missing sound in a loaded bank can still claim a channel
//
// position is optional and must remain valid through playback. streams and mono
// bank sounds support positioning. use SOUND_NO_UNIT for no owner. gain is
// ignored

// no unit or position. SOUND_NONE returns -1
int sound_start_unplaced(int sound);
// return -1 for SOUND_NONE or a unit with sounds_and_effects_off set
int sound_start(int sound, int unit, int gain, const Vector *position);
// return -1 if sound_is_playing already matches
int sound_start_once(int sound, int gain, int unit, const Vector *position);
// bank sounds must match unit unless it is SOUND_NO_UNIT
int sound_is_playing(int sound, int unit);
// bypass sounds_and_effects_off. callers must exclude SOUND_NONE
int bank_sound_start(int sound, int unit);
int bank_sound_start_at(int sound, int unit, int gain, const Vector *position);
// SOUND_STREAM is optional. zero and out-of-range indices return -1
int stream_sound_play(int sound, const Vector *position);

// both calls ignore the current track and tracks without files. if all streams
// are busy, music_playing still changes

// stop the previous track first. no free stream means a write to
// stream_uses[-1]
void music_play(int music);
// fade to percent of the track volume over frames. values of from outside 0-99,
// including FADE_FROM_CURRENT, use the current volume
void music_fade(int percent, int from, int frames);
// fade in the new track over three times the requested frames. only then fade
// out the old track over the same interval. nonpositive counts default to
// MUSIC_FADE_IN_DEFAULT_FRAMES
void music_play_fading_in(int music, int percent, int frames);

// select channels by sound number or CHANNELS_ value
void channels_stop(int which);
void channels_stop_unit(int unit);
// stop the unit's SOUND_CUT_BY_HIT channels
void channels_stop_unit_hits(int unit);
// matches the position pointer by identity
void channels_stop_sound_at(int sound, const Vector *position);
// pause a unit or CHANNELS_ALL. a pending sound can start during the pause.
// resume then seeks to the channel's previous pause position
void channels_pause(int which);
void channels_resume(int which);
// from and to are percentages of the level adjusted by SoundExtra.gain. from
// accepts FADE_FROM_CURRENT. a starting volume of 100 or more selects
// common_bank_level. free channels are ignored
void channel_fade(int channel, int from, int to, int frames);
// fade a sound or CHANNELS_ALL. a negative target stops playback after the fade
void channels_fade(int which, int to, int from, int frames);
// channel_freed_hook clears the matching ChannelUse
void channel_use_clear(int channel);

// stop stream sounds and cancel their fade
void stream_sounds_end(int unused);
// from and to are percentages of the current volume. SOUND_STREAM is optional
void stream_sound_fade(int sound, int from, int to, int frames);

// return null if missing. stage sounds require player_stage_index != STAGE_NONE
SoundBank *sound_bank_find(int sound, int unit);
// search the unit, its attachments, the player and his attachments for a
// matching kind. fall back to the loaded bank for that kind
SoundBank *unit_sound_bank(int unit, int sound);
// extract family and kind. sounds outside the unit banks return 0 and write
// UNIT_NO_FAMILY and kind 0
int sound_number_split(int sound, int *family, int *kind);
// use and clear sound_filter_next. flags go to SoundRequest.play_flags. the
// caller fills in ChannelUse
int bank_sound_play(SoundBank *bank, int sound, int gain, int volume,
                    const Vector *position, int flags);
// only sound 0 has a grid. return -1 for another sound or an empty grid. avoid
// the last row (last column for a single row) and avoid the last
// GRID_PICKS_RECENT picks when possible
int sound_pick_from_grid(int sound, int unit);

// volume before SoundExtra.gain. optionally write SOUND_TERMS values to terms.
// out-of-range sounds default to level and percent 100. indices tagged
// SOUND_STREAM must be in range
int sound_volume(int kind, int sound, int *terms);

// use the bank sound's filter only if channels_filtered is set and no filter is
// pending
void sound_filter_select(SoundBank *bank, int sound);
// apply or remove filters on all playing channels
void channels_filter_set(int set);

// a return of 1 suppresses the caller's sound even if KindSoundLists has no
// replacement
//
// return 0 when the hit came from a non-item or the sound belongs to the
// striker or victim. ITEM_HAND also accepts the owner's sound. without an
// attacker the victim counts as both striker and owner
int unit_weapon_sound_play(int unit, int sound);
// play and remember a hit. cut stops the unit's SOUND_CUT_BY_HIT channels
// first. return SOUND_NONE for a missing entry, unit or striker. a silent hit
// clears the previous one. only items other than ITEM_HAND can omit the owner
int unit_hit_sound_play(Unit *unit, Unit *striker, Unit *owner, int table,
                        int cut);
// replay from HIT_SOUNDS_STRUCK with cut set. return SOUND_NONE if there is no
// saved hit or owner, or if the unit or owner changed family or kind
int unit_hit_sound_replay(int unit);

#endif
