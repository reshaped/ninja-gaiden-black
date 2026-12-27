// trails join samples of a moving unit's position into ribbons, bands, lines or
// sprite paths
#ifndef EFFECT_TRAIL_H
#define EFFECT_TRAIL_H

#include "math/matrix.h"
#include "math/vector.h"
#include "render/vertex_draw.h"

struct D3DTexture;
struct Unit;

#define TRAILS 30
#define TRAIL_SAMPLES 30
#define TRAIL_POINTS 6 // maximum points per sample

enum TrailKind {
    TRAIL_BLADE, // an item's blade
    TRAIL_SPRITES, // point sprites, from a CHAR_MARUB
    TRAIL_RIBBON, // a thrown item
    TRAIL_HAND, // a hand of the item's carrier
    TRAIL_OTHER_HAND, // the carrier's other hand
    TRAIL_SOHEI, // a CHAR_SOHEI's blade
    TRAIL_BOTH_ENDS, // both ends of a nunchaku or a flail
    TRAIL_SECOND_PART, // its second part alone
    TRAIL_FIRST_PART, // its first part alone
    TRAIL_HAZE, // screen distortion along a swing
    TRAIL_LINES = 11, // from a character's gun or whip
    TRAIL_BANDS, // a band that faces the camera, from the unit's position
    TRAIL_EFFECT_BANDS, // the same from an Effect, the trail's owner
    // four parts of a CHAR_ARUMA, CHAR_ARUB or CHAR_S_ARU
    TRAIL_BLADE_14,
    TRAIL_BLADE_15,
    TRAIL_BLADE_16,
    TRAIL_BLADE_17,
    // other character parts
    TRAIL_BLADE_18,
    TRAIL_BLADE_19,
    // TRAIL_BANDS, textured from the item's carrier, or else its owner
    TRAIL_ITEM_BANDS,
    TRAIL_NO_KIND // the kind of a free trail
};
#define TRAIL_CLASH_STEPS 6 // the steps a clash throws blood
#define HAZE_SAMPLE_LIFE 16 // independent of Trail.life

// world positions recorded together
struct TrailSample {
    // one draw per pair of ribbon points or per individual sprite or band point
    VertexDraw draws[TRAIL_POINTS];
    Vector color; // red, green, blue and alpha, each 0 to 255
    Vector *points; // points_each positions in world space
    TrailSample *next; // next newer sample
    TrailSample *previous;
    Matrix *buffer; // its share of Trail.buffer. nothing reads it
    short age; // in steps
    char index; // in Trail.samples
    char used; // 1 while on the trail's list
    char pad_114[12];
};

// holding a trail adds one sample per step. release starts a countdown. the
// empty trail stays on the unit for the next hold until explicitly freed
//
// a haze trail creates all samples at once and frees itself when they expire.
// after character death, line and sprite trails stop sampling and free
// themselves when the last sample expires
struct Trail {
    Vector points[TRAIL_SAMPLES * TRAIL_POINTS];
    TrailSample samples[TRAIL_SAMPLES];
    union {
        Matrix buffer[256]; // divided among the samples. nothing reads it
        EffectVertex vertices[512]; // written anew by each draw
    };
    TrailSample *first; // the oldest in use, or null
    Vector *point_table; // the points it follows, in unit or part space
    Unit *unit;
    Unit *clash_unit; // blood source during a clash
    void *owner; // passed to trail_start
    D3DTexture *texture;
    D3DTexture *second_texture;
    int used;
    int clash; // nonzero from a blow until clash_timer runs out
    float band_half_width; // from a band's middle to either edge
    int clash_kind; // EFFECT_HIT, EFFECT_STRONG_HIT or EFFECT_HEAVY_HIT
    unsigned short kind; // a TrailKind
    short unk_6d2e; // always zero, unused
    unsigned short points_each; // points per sample
    unsigned short clash_timer; // steps left in this clash
    char count; // the samples in use
    unsigned char color; // new samples' colour, by index in effect_colors
    unsigned char span_points; // the points drawn between two samples
    char held; // hold life steady while sampling
    unsigned char life; // sample lifetime in steps, except for haze
    unsigned char effect_kind; // passed to unit_trail_set
    char pad_6d3a[6];
};

static inline Unit *trail_unit(Trail *trail)
{
    return trail->unit;
}

extern Trail trails[TRAILS];

// sample active trails and remove expired samples
void trails_step(void);
// queue visible trails unless the unit has faded out
void trails_queue(void);
// allocate a trail for unit. callers must limit points_each to TRAIL_POINTS and
// pass exactly two for haze or one for bands. sampling starts when
// unit_trail_set assigns a lifetime. return null if the pool is full or the
// texture's model is missing.
//
// for unsupported units, TRAIL_RIBBON, TRAIL_HAND, TRAIL_OTHER_HAND and
// TRAIL_BLADE_14 through TRAIL_BLADE_19 return null. callers must check the
// unit kind for TRAIL_BLADE, TRAIL_SPRITES, TRAIL_LINES and TRAIL_BOTH_ENDS
// through TRAIL_FIRST_PART.
//
// both hand trails require a carrier with a model. TRAIL_BLADE_14 through
// TRAIL_BLADE_19 and the ITEM_D_AX blade require the unit's own model.
//
// only TRAIL_EFFECT_BANDS requires an owner. its Effect record must supply
// trail_width and trail_mesh, as in EffectYoto and EffectYotoWords. free the
// trail before the effect because the trail reads it each step
Trail *trail_start(Unit *unit, unsigned short kind, unsigned short points_each,
                   void *owner);
// use the texture from mesh in the unit's model. skip missing trails or models
void unit_trail_texture_set(Unit *unit, unsigned short kind, int mesh);
// return the first matching trail and store its index. pass used = 1 for active
// trails and null owner to accept any owner. on failure return null and leave
// *index unchanged
Trail *trail_find(unsigned short *index, Unit *unit, unsigned short kind,
                  void *owner, unsigned short used);
// free unit's first trail of kind
void unit_trail_end(Unit *unit, unsigned short kind);
// free every trail of unit
void unit_trails_end(Unit *unit);
// free trail and its samples
void trail_reset(Trail *trail);
// clear sample, which must be off its trail's list
void trail_sample_reset(TrailSample *sample);

// the modes of unit_trail_set
#define TRAIL_SET_LET_GO 0 // let life count down
#define TRAIL_SET_HOLD 1 // add one sample per step and end any clash
#define TRAIL_SET_CLEAR 5 // drop the samples
#define TRAIL_SET_CLEAR_LIFE 6 // clear samples, life and held

// effect_kind selects the trail to hold, release or clear. holding and
// releasing also set its colour and lifetime. return false if no trail matches,
// with one exception below.
//
// for EFFECT_BAND_TRAIL_OF_EFFECT, other selects the owner. null selects the
// first match. releasing EFFECT_RIBBON_TRAIL always succeeds and normally frees
// it. ITEM_FU_SYURI, ITEM_FU_SYU2 and ITEM_E_FU_SYU keep their ribbons
bool unit_trail_set(unsigned char effect_kind, Unit *unit, unsigned char mode,
                    void *other);
// append a sample with unset points. the caller must ensure a slot is free
TrailSample *trail_sample_take(Trail *trail);
// unlink and free sample. return zero for a null sample or a full trail
int trail_sample_drop(Trail *trail, TrailSample *sample);
// project point along the view axis to the depth of at, then move it lift units
// toward the camera. store the result in to
void point_level_toward_camera(Vector *to, const Vector *point,
                               const Vector *at, float lift);
// transform the point table into world space using the unit's position 0, 1 or
// 2 steps ago and the current rotation of part 0. to needs points_each slots.
// overwrites matrix_current. skips null trails and trails without a unit
void trail_points_transform(Trail *trail, Vector *to, int steps_ago);

// trails_queue dispatches by kind and ignores the return value

int trail_ribbon_queue(Trail *trail);
// also handles blood and stage contact
int trail_blade_ribbon_queue(Trail *trail);
// also draws the sight line of a CHAR_ARMY, CHAR_M_ARM or CHAR_TAN_K. a
// CHAR_WHIP's lines aren't drawn during a scene
int trail_lines_queue(Trail *trail);
// also draws two meshes of a CHAR_MARUB
int trail_sprites_queue(Trail *trail);
int trail_haze_queue(Trail *trail);
int trail_bands_queue(Trail *trail);
// end blade clashes for items except ITEM_CMNHAND, whose clash runs its full
// duration
void unit_trails_clash_end(Unit *unit);

// unit's first trail of kind, or null
//
// @hack link: force the search inline at each call site
__forceinline Trail *unit_trail(Unit *unit, unsigned short kind)
{
    int i = 0;
    Trail *trail = trails;
    for (; i < TRAILS; i++, trail++) {
        if (trail->used == 1 && trail->unit == unit && trail->kind == kind) {
            return trail;
        }
    }
    return 0;
}

__forceinline Trail *unit_trail_wrapped(Unit *unit, unsigned short kind)
{
    return unit_trail(unit, kind);
}

// find the first matching trail via trail_find, or return null
//
// @hack link: keep trail_find inline in the callers
__forceinline Trail *unit_trail_find(Unit *unit, unsigned short kind)
{
    unsigned short index;
    return trail_find(&index, unit, kind, 0, 1);
}

// unit's first trail of kind and owner, or null. a null owner matches any
inline Trail *unit_trail_find_owned(Unit *unit, unsigned short kind,
                                    void *owner)
{
    unsigned short index;
    return trail_find(&index, unit, kind, owner, 1);
}

// sample the blade one and two steps ago into before and before_last. each
// buffer needs points_each entries, up to four for some weapons. leave both
// untouched if the unit has no blade trail
//
// @hack link: forcing this inline preserves the calls in effect_impact_start,
// effect_start and effect_request
__forceinline void unit_trail_points_before(Unit *unit, Vector *before,
                                            Vector *before_last)
{
    Trail *trail = unit_trail(unit, TRAIL_BLADE);
    trail_points_transform(trail, before, 1);
    trail_points_transform(trail, before_last, 2);
}

#endif
