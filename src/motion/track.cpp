#include "motion/track.h"
#include "motion/track/values.inc"

// the first word packs kind in bits 0-1, duration in frames in bits 2-11 and
// the top four bits of a signed 20-bit value in bits 12-15. the second word
// supplies the low 16 bits. kind selects the remaining words. zero kind and
// duration mark the final value
#define KEY_KIND_BITS 0x3
#define KEY_DURATION_SHIFT 2
#define KEY_DURATION_BITS 0x3ff
#define KEY_KIND_AND_DURATION_BITS 0xfff
#define KEY_VALUE_HIGH_SHIFT 4 // shift bit 12 into bit 16
#define KEY_VALUE_SCALE 0.0001F

// set curve coefficients for the interval between this key and the next
typedef void (*TrackKeyApply)(Track *track, unsigned short *key, float from,
                              float to);

struct TrackKeyKind {
    int size; // in bytes
    TrackKeyApply apply;
};

void track_key_hermite(Track *track, unsigned short *key, float from, float to);
void track_key_hermite_short(Track *track, unsigned short *key, float from,
                             float to);
void track_key_linear(Track *track, unsigned short *key, float from, float to);
void track_key_quadratic(Track *track, unsigned short *key, float from,
                         float to);

static inline float track_key_value(const unsigned short *key)
{
    int value = (((short)key[0] & ~KEY_KIND_AND_DURATION_BITS)
                 << KEY_VALUE_HIGH_SHIFT) |
                key[1];
    return (float)value * KEY_VALUE_SCALE;
}

static inline void track_reset(Track *track, unsigned short *keys)
{
    track->state = TRACK_KEYED;
    track->end = TRACK_FIRST_FRAME;
    track->start = 0;
    track->duration = 0;
    track->cursor = keys;
}

// the kinds of key, by number
TrackKeyKind track_key_kinds[] = {
    {TRACK_KEY_HERMITE_SIZE, track_key_hermite},
    {TRACK_KEY_LINEAR_SIZE, track_key_linear},
    {TRACK_KEY_QUADRATIC_SIZE, track_key_quadratic},
    {TRACK_KEY_HERMITE_SHORT_SIZE, track_key_hermite_short},
};

void track_seek(Track *track, int time)
{
    int end = track->end;
    if (end > time) {
        return;
    }
    unsigned short *cursor = track->cursor;
    unsigned short *key;
    int duration;
    TrackKeyKind *kind;
    do {
        key = cursor;
        unsigned short word = *cursor;
        duration = (word >> KEY_DURATION_SHIFT) & KEY_DURATION_BITS;
        kind = &track_key_kinds[word & KEY_KIND_BITS];
        if ((word & KEY_KIND_AND_DURATION_BITS) == 0) {
            break;
        }
        cursor = (unsigned short *)((char *)cursor + kind->size);
        end += duration;
    } while (end <= time);
    track->start = end - duration;
    track->cursor = cursor;
    track->end = end;
    track->duration = duration;
    float from = track_key_value(key);
    // the loop steps over any other key of no duration, so duration is 0 here
    // only at the list's end
    if (duration == 0) {
        track->value = from;
        track->state = TRACK_ENDED;
        track->linear = track->quadratic = track->cubic = 0.0F;
        return;
    }
    kind->apply(track, key, from, track_key_value(cursor));
}

// set track's coefficients for a Hermite curve by its two tangents, out of the
// first value and into the second, each a slope a frame
static inline void track_hermite(Track *track, float from, float to, float out,
                                 float in)
{
    float duration = (float)track->duration;
    float inverse = 1.0F / duration;
    float slope = (to - from) * inverse;
    float minus_two_slopes = slope * -2.0F;
    track->value = from;
    track->linear = out;
    track->quadratic = (slope * 3.0F - (out * 2.0F + in)) * inverse;
    track->cubic = (minus_two_slopes + (out + in)) / (duration * duration);
}

// two signed 24-bit Hermite tangents. each gets its own low word and one byte
// of the shared middle word
#define HERMITE_TANGENT_SCALE 0.000001F

void track_key_hermite(Track *track, unsigned short *key, float from, float to)
{
    float out =
        (float)(((signed char)key[3] << 16) | key[2]) * HERMITE_TANGENT_SCALE;
    float in = (float)(((signed char)(key[3] >> 8) << 16) | key[4]) *
               HERMITE_TANGENT_SCALE;
    track_hermite(track, from, to, out, in);
}

// a Hermite curve by two signed 16-bit tangents
#define HERMITE_SHORT_TANGENT_SCALE (1.0F / 131072.0F)

void track_key_hermite_short(Track *track, unsigned short *key, float from,
                             float to)
{
    float out = (float)(short)key[2] * HERMITE_SHORT_TANGENT_SCALE;
    float in = (float)(short)key[3] * HERMITE_SHORT_TANGENT_SCALE;
    track_hermite(track, from, to, out, in);
}

void track_key_linear(Track *track, unsigned short *key, float from, float to)
{
    track->value = from;
    track->linear = (to - from) / (float)track->duration;
    track->quadratic = 0.0F;
    track->cubic = 0.0F;
}

// at frame t, add bend * t * (duration - t) to the linear interpolation
#define QUADRATIC_BEND_SCALE (1.0F / 32768.0F)

void track_key_quadratic(Track *track, unsigned short *key, float from,
                         float to)
{
    float duration = (float)track->duration;
    float bend = (float)(short)key[2] * QUADRATIC_BEND_SCALE;
    track->value = from;
    track->linear = (to - from) / duration + bend * duration;
    track->quadratic = -bend;
    track->cubic = 0.0F;
}

void tracks_values(Track *tracks, int time, float *values)
{
    track_seek(&tracks[0], time);
    track_seek(&tracks[1], time);
    track_seek(&tracks[2], time);
    float t = (float)time;
    values[0] = track_value(&tracks[0], t);
    values[1] = track_value(&tracks[1], t);
    values[2] = track_value(&tracks[2], t);
}

void tracks_start(Track *tracks, unsigned short **keys)
{
    if (keys[0] == keys[1]) {
        tracks[0].state = TRACK_FRAMES;
        tracks[0].cursor = keys[0];
        tracks[0].start = TRACK_FIRST_FRAME;
        tracks[1].state = TRACK_ENDED;
        tracks[2].state = TRACK_ENDED;
    } else {
        track_reset(&tracks[0], keys[0]);
        track_reset(&tracks[1], keys[1]);
        track_reset(&tracks[2], keys[2]);
    }
}

#define TRACK_FRAME_WORDS 3

void tracks_angles(Track *tracks, int time, int *angles)
{
    if (tracks[0].state == TRACK_FRAMES) {
        int frames = time - tracks[0].start;
        unsigned short *cursor = tracks[0].cursor;
        tracks[0].start = time;
        // @hack redundant: a test, since a move by 0 frames changes nothing
        if (frames) {
            cursor += frames * TRACK_FRAME_WORDS;
        }
        tracks[0].cursor = cursor;
        angles[0] = cursor[0];
        angles[1] = cursor[1];
        angles[2] = cursor[2];
        return;
    }
    track_seek(&tracks[0], time);
    track_seek(&tracks[1], time);
    track_seek(&tracks[2], time);
    float t = (float)time;
    angles[0] = (int)(track_value(&tracks[0], t) * TRACK_RADIANS_TO_ANGLE);
    angles[1] = (int)(track_value(&tracks[1], t) * TRACK_RADIANS_TO_ANGLE);
    angles[2] = (int)(track_value(&tracks[2], t) * TRACK_RADIANS_TO_ANGLE);
}
