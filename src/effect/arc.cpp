// the arcs, each a jittered band along a curve whose ends draw back as it ages,
// and the sources that start them

#include <d3d8types.h>
#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "contact/mark.h"
#include "effect/arc.h"
#include "effect/effect.h"
#include "effect/start.h"
#include "file/loaded.h"
#include "game/frame.h"
#include "game/play.h"
#include "lighting/effect_light.h"
#include "math/curve.h"
#include "math/float_cast.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/mesh.h"
#include "model/model.h"
#include "render/graphics.h"
#include "render/mesh_queue.h"
#include "sound/play.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define ARCS 128
#define ARC_SOURCES 15

// how an arc's points move after its start: not at all, about their span
// between two of the unit's parts, or over a sphere about the unit
enum ArcMode { ARC_STILL, ARC_SPANNED, ARC_AROUND };

#define ARC_SOURCE_STRENGTH_MOST 10

// the light of a source of EFFECT_LIT_ARCS
#define ARC_LIGHT_STEPS 600
#define ARC_LIGHT_PART 11 // the part of the source's unit it stands at
#define ARC_LIGHT_COLOR 4 // in effect_light_colors
#define ARC_LIGHT_LINEAR 0.3F // its attenuation
#define ARC_LIGHT_QUADRATIC 0.1F
#define ARC_LIGHT_RANGE 6.0F
// any of these bits in the source age turns the light off
#define ARC_LIGHT_FLICKER 11

// the meshes of the effects' model that a band is drawn with, one picked at
// random each frame
#define ARC_MESH_FIRST 0x6a
#define ARC_MESHES 3
#define ARC_CAP_MESH 0x68 // for the band's ends

#define ARC_SEGMENTS 5

// the radius of the sphere about its unit that an ARC_AROUND arc lies on
#define ARC_SPHERE_RADIUS 0.3F

// how far an arc's angles drift in a frame, in radians. the drift is random,
// from -0.2 to 0.8 of this
#define ARC_DRIFT (TURN_RADIANS / 256.0F)

#define ARC_SPANS_RYU 11
#define ARC_SPANS_UNAGI 18

// the lowest of the four sounds arc_start_spanned picks from
#define ARC_SOUND                                                              \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_UNAGI, 0) | SOUND_CUT_BY_HIT)
// every tenth start of a spanned arc plays a sound
#define ARC_SOUND_COUNTDOWN 8

// a band as mesh_band_step lays it along a curve, a segment at a time. each
// segment is a mesh stretched between two points, facing the camera
struct MeshBand {
    Vector from;
    Vector to;
    float width;
    float alpha;
    int mesh;
    char pad_2c[4];
    float stray; // the most a joint strays at random, in each axis
    float cap_size; // scales the caps at the band's ends. 0 for none
    int cap_mesh;
    unsigned short segment; // the segment being laid, from 0
    unsigned short last_segment;
    unsigned short unk_40; // nothing reads it
    unsigned short unk_42; // nothing uses it
};

// a turn of the current matrix about one of its axes
typedef void (*MatrixRotateRadians)(float radians);

// how far one of the two points between an arc's ends is moved off the line
struct ArcPull {
    float along_bow;
    // toward the world's origin, in x and z. every start sets it to 0
    float toward_origin;
};

// ARC_SPANNED endpoint angles around the part's axis, in radians
struct ArcEndTurns {
    float at;
    float toward; // past at
    char pad_8[8];
};

// ARC_AROUND point on a sphere centred on the unit, in radians
struct ArcBearing {
    float turn;
    float tilt;
};

// an arc: a band along a curve through four points. a start fills it, and
// arcs_queue moves, draws and ages it
struct Arc {
    Vector middle; // where arc_start_spanned plays its sound
    // the first point is on the line from start to start_toward, and the last
    // on the line from end to end_toward. each slides back over the arc's life,
    // from a quarter of the way along to a little behind start or end
    Vector start;
    Vector start_toward;
    Vector bow; // the way the two points between are pulled
    Vector end;
    Vector end_toward;
    Vector end_bow; // nothing reads it
    ArcPull second_pull;
    ArcPull third_pull;
    float width;
    float alpha;
    float stray; // as MeshBand's
    float cap_size; // nothing reads it, and arcs_queue draws no caps
    float strength; // a tenth of the source's strength
    union {
        struct {
            ArcEndTurns start_turns;
            ArcEndTurns end_turns;
        };
        struct {
            ArcBearing start_bearing;
            ArcBearing start_toward_bearing;
            ArcBearing end_bearing;
            ArcBearing end_toward_bearing;
        };
    };
    ArcMode mode;
    Unit *unit;
    short span; // for ARC_SPANNED, the span's index in its unit's table
    short frames_left; // below 0 for a free arc
    short life; // what frames_left starts at
    short unk_c2; // for MeshBand.unk_42, which nothing uses
    unsigned char mesh;
    unsigned char curved; // 1 for the curve, else a straight line
    unsigned char segments;
    unsigned char unk_c7; // always 0. the test of it changes nothing
    char pad_c8[8];
};

// the two parts that an arc of ARC_SPANNED runs between. at each, the arc's end
// and the point toward it lie on a circle about the part
struct ArcSpan {
    float radius;
    short axis; // the circle's, an AXIS_ value in the part's space
    char first;
    char second;
};

struct ArcSource {
    Unit *unit; // null for a free source
    int lease; // the effect light it holds, -1 for none
    short strength; // up to ARC_SOURCE_STRENGTH_MOST
    short time; // the steps left, -1 for no end
    short age; // in steps
    short kind; // the EFFECT_ kind arc_source_set was given
    // emit when frame_count is a multiple of (period - strength). the
    // difference must be nonzero
    short period;
    short starts; // how many start then
};

void arc_source_step(ArcSource *source);
int arc_start_spanned(ArcSource *source);
int arc_start_around(ArcSource *source);
int arc_start_on_shape(ArcSource *source);
void mesh_band_step(const Vector *from, const Vector *to, void *context);
Arc *arc_find_free(int steal);
void arc_source_clear(ArcSource *source);
int arc_spanned_place(Arc *arc, ArcSpan **table, int *count);
void arc_around_wander(Arc *arc);

static __forceinline void unit_sphere_point(float *to, const Unit *unit,
                                            const float *turn, float tilt)
{
    Vector offset;
    float c = cos(tilt);
    offset.x = cosf(*turn) * c * ARC_SPHERE_RADIUS;
    offset.y = sinf(tilt) * ARC_SPHERE_RADIUS;
    offset.z = sin(*turn) * c * ARC_SPHERE_RADIUS;
    const float *centre = unit->position;
    to[0] = offset.x + centre[0];
    to[1] = offset.y + centre[1];
    to[2] = offset.z + centre[2];
}
// read a point's three floats at at, and move at past them
static inline void shape_point_read(Vector *to, int *&at)
{
    float x = *(float *)at++;
    float y = *(float *)at++;
    float z = *(float *)at++;
    to->x = x;
    to->y = y;
    to->z = z;
    to->w = 1.0F;
}
static inline void matrix_translate_xyz_looped(float x, float y, float z)
{
    float *m = matrix_current.m;
    for (int i = 0; i < 3; i++, m++) {
        m[12] = x * m[0] + y * m[4] + z * m[8] + m[12];
    }
}
// to = the point at turn and tilt, ARC_SPHERE_RADIUS from centre
static inline void sphere_point(float *to, const float *centre,
                                const float *turn, const float *tilt)
{
    Vector offset;
    float c = cos(*tilt);
    offset.x = cos(*turn) * c * ARC_SPHERE_RADIUS;
    offset.y = sin(*tilt) * ARC_SPHERE_RADIUS;
    offset.z = sin(*turn) * c * ARC_SPHERE_RADIUS;
    to[0] = offset.x + centre[0];
    to[1] = offset.y + centre[1];
    to[2] = offset.z + centre[2];
}

ArcSpan arc_spans_unagi[ARC_SPANS_UNAGI] = {
#include "effect/arc/arc_spans_unagi.inc"
};
ArcSpan arc_spans_ryu[ARC_SPANS_RYU] = {
#include "effect/arc/arc_spans_ryu.inc"
};

MeshBand arc_band;

Arc arcs[ARCS];

ArcSource arc_sources[ARC_SOURCES];

// a spanned arc's start counts this down, or plays a sound if it is below 0
int arc_sound_countdown = 0;

int arcs_reset(void)
{
    Arc *arc = arcs;
    for (int i = 0; i < ARCS; i++, arc++) {
        arc->frames_left = -1;
        arc->curved = 0;
    }
    ArcSource *source = arc_sources;
    for (int i = 0; i < ARC_SOURCES; i++, source++) {
        arc_source_clear(source);
    }
    return 1;
}

void arc_source_set(int kind, Unit *unit, unsigned char on, short *strength,
                    int time)
{
    ArcSource *free_source = 0;
    int i;
    if (on == 1) {
        ArcSource *source;
        for (i = 0, source = arc_sources; i < ARC_SOURCES; i++, source++) {
            if (source->unit == unit && source->kind == kind) {
                break;
            }
            if (!source->unit) {
                free_source = source;
            }
        }
        if (i >= ARC_SOURCES) {
            if (!free_source) {
                return;
            }
            source = free_source;
            source->unit = unit;
            source->kind = kind;
            source->age = 0;
        }
        source->strength = *strength;
        source->time = time;
        if (source->strength > ARC_SOURCE_STRENGTH_MOST) {
            source->strength = ARC_SOURCE_STRENGTH_MOST;
        } else if (source->strength <= 0) {
            return;
        }
        switch (kind) {
        case EFFECT_UNAGI_ARCS:
            source->period = 10;
            source->starts = 3;
            arc_start_around(source);
            break;
        case EFFECT_SHOCK_ARCS:
            source->period = rand() % 10 + 10;
            source->starts = rand() % 3 + 1;
            arc_start_spanned(source);
            break;
        case EFFECT_LIT_ARCS:
            source->period = 11;
            source->starts = 4;
            arc_start_spanned(source);
            break;
        case EFFECT_ITEM_ARCS:
            source->period = rand() % 10 + 10;
            source->starts = 1;
            // an existing source waits until its next scheduled burst
            if (i >= ARC_SOURCES) {
                arc_start_on_shape(source);
            }
            break;
        }
    } else {
        ArcSource *source;
        for (i = 0, source = arc_sources; i < ARC_SOURCES; i++, source++) {
            if (source->unit == unit && source->kind == kind) {
                arc_source_clear(source);
                return;
            }
        }
    }
}

void arc_sources_step(void)
{
    ArcSource *source = arc_sources;
    for (int i = 0; i < ARC_SOURCES; i++, source++) {
        if (!source->unit || world_paused == 1) {
            continue;
        }
        if (source->time <= 0 && source->time != -1) {
            arc_source_clear(source);
            continue;
        }
        // @hack type: take the remainder with frame_count cast from int
        // to unsigned
        if ((unsigned int)system_state.frame_count %
                (source->period - source->strength) ==
            0) {
            for (int j = 0; j < source->starts; j++) {
                switch (source->kind) {
                case EFFECT_LIT_ARCS:
                case EFFECT_SHOCK_ARCS:
                    arc_start_spanned(source);
                    break;
                case EFFECT_UNAGI_ARCS:
                    arc_start_around(source);
                    break;
                case EFFECT_ITEM_ARCS:
                    arc_start_on_shape(source);
                    break;
                }
            }
        }
        if (source->unit->family == UNIT_NO_FAMILY) {
            arc_source_clear(source);
        } else {
            arc_source_step(source);
        }
    }
}

// advance the source and update its light's position and flicker, if present
void arc_source_step(ArcSource *source)
{
    float tenth = source->strength * 0.1F;
    if (source->time > 0) {
        source->time--;
    }
    source->age++;
    int lease = source->lease;
    short age = source->age;
    if (lease == -1) {
        return;
    }
    // @hack spelling: light carries __declspec(align(16)), though the alignment
    // of PointLight is enough
    __declspec(align(16)) PointLight light;
    Unit *unit = source->unit;
    const Vector &part = unit->points[ARC_LIGHT_PART];
    float point[3] = {part.x, part.y + 1.0F, part.z};
    floats3_copy(light.position, point);
    light.attenuation[0] = 0.0F;
    light.attenuation[1] = ARC_LIGHT_LINEAR;
    light.attenuation[2] = ARC_LIGHT_QUADRATIC;
    light.range = ARC_LIGHT_RANGE;
    light.priority = 0;
    light.group = 0;
    // at maximum strength the mask changes from 11 to 10, so odd ages can also
    // light up
    //
    // @hack spelling: both branches repeat the same call
    if ((age & (ARC_LIGHT_FLICKER - (unsigned int)FLOAT_WORD(tenth))) == 0) {
        light.color_vector = effect_light_colors[ARC_LIGHT_COLOR];
        effect_light_set(lease, &light);
    } else {
        light.color[0] = 0.0F;
        light.color[1] = 0.0F;
        light.color[2] = 0.0F;
        effect_light_set(lease, &light);
    }
}

int arcs_queue(void)
{
    Vector pull = {0.0F, 0.0F, 0.0F, 1.0F};
    CurveTrace trace;
    ArcSpan *table;
    int span_count;
    matrix_stack_push();
    blend_mode_set(BLEND_MODE_ADD_ALPHA);
    Vector *points = trace.curve.points;
    trace.curve.x1 = 0.33F;
    trace.curve.x2 = 0.67F;
    trace.context = &arc_band;
    trace.hook = mesh_band_step;
    arc_band.cap_mesh = ARC_CAP_MESH;
    Arc *arc = arcs;
    for (int i = 0; i < ARCS; i++, arc++) {
        if (arc->frames_left < 0) {
            continue;
        }
        unit_used_by_effects[arc->unit - units] = 1;
        int quarter = arc->life / 4;
        if (quarter < 1) {
            quarter = 1;
        }
        int three_quarters = arc->life * 3 / 4;
        if (three_quarters < 1) {
            three_quarters = 1;
        }
        // from 1 at the arc's first frame to about -1/3 at its last
        float t = (float)(arc->frames_left - quarter) / (float)three_quarters;
        // @hack spelling: the local alpha reads arc->alpha before the switch.
        // the store into the band could read arc->alpha directly
        float alpha = arc->alpha;
        if (!world_paused) {
            arc->mesh = rand() % ARC_MESHES + ARC_MESH_FIRST;
            arc->unk_c2 += 8;
        }
        switch (arc->mode) {
        case ARC_STILL:
            break;
        case ARC_SPANNED:
            // @bug logic: an arc whose unit is no longer a CHAR_RYU or a
            // CHAR_UNAGI isn't counted down. it stays in use, undrawn, and
            // marks its unit at every frame until arcs_reset frees it or the
            // unit is one of those again
            if (!arc_spanned_place(arc, &table, &span_count)) {
                continue;
            }
            break;
        case ARC_AROUND:
            arc_around_wander(arc);
            break;
        default:
            continue;
        }
        floats3_subtract(&points[0].x, &arc->start_toward.x, &arc->start.x);
        float reach = t * 0.25F;
        vector_scale(&points[0], &points[0], reach);
        floats3_add(&points[0].x, &arc->start.x, &points[0].x);
        floats3_subtract(&points[3].x, &arc->end_toward.x, &arc->end.x);
        vector_scale(&points[3], &points[3], reach);
        floats3_add(&points[3].x, &arc->end.x, &points[3].x);
        // points[1] and points[2] begin a third of the way in from points[0]
        // and points[3]
        trace.curve.point.x = trace.curve.points[3].x - trace.curve.points[0].x;
        trace.curve.point.y = trace.curve.points[3].y - trace.curve.points[0].y;
        trace.curve.point.z = trace.curve.points[3].z - trace.curve.points[0].z;
        vector_scale(&trace.curve.point, &trace.curve.point, 0.33F);
        vector_add(&points[1], &trace.curve.point, &points[0]);
        vector_scale(&pull, &arc->bow, arc->second_pull.along_bow);
        vector_add(&points[1], &points[1], &pull);
        vector_subtract(&trace.curve.point, &points[0], &points[3]);
        vector_scale(&trace.curve.point, &trace.curve.point, 0.33F);
        vector_add(&points[2], &trace.curve.point, &points[3]);
        vector_scale(&pull, &arc->bow, arc->third_pull.along_bow);
        vector_add(&points[2], &points[2], &pull);
        pull.x = points[1].x;
        pull.z = points[1].z;
        vector_set_length(&pull, &pull, arc->second_pull.toward_origin);
        vector_subtract(&points[1], &points[1], &pull);
        pull.x = points[2].x;
        pull.z = points[2].z;
        vector_set_length(&pull, &pull, arc->third_pull.toward_origin);
        vector_subtract(&points[2], &points[2], &pull);
        // @hack spelling: a signed char copies segments, a local copies mesh,
        // and the code under unk_c7 sets mesh_copy again. the fields themselves
        // hold these values
        const signed char segments = (signed char)arc->segments;
        trace.count = segments;
        vector_copy3(&arc_band.from, &points[0]);
        arc_band.width = arc->width;
        arc_band.alpha = alpha;
        const unsigned char mesh = arc->mesh;
        unsigned short mesh_copy = mesh;
        arc_band.last_segment = segments - 1;
        if (arc->unk_c7) {
            mesh_copy = mesh;
        }
        arc_band.unk_40 = mesh_copy;
        arc_band.stray = arc->stray;
        arc_band.unk_42 = arc->unk_c2;
        arc_band.mesh = mesh;
        arc_band.segment = 0;
        arc_band.cap_size = 0.0F;
        if (arc->curved == 1) {
            curve_trace(&trace);
        } else {
            curve_trace_line(&trace);
        }
        if (!world_paused) {
            arc->frames_left--;
        }
    }
    blend_mode_set(BLEND_MODE_ALPHA);
    matrix_stack_pop();
    return 1;
}

// start an arc on the source unit. return 1 on success or 0 if the world is
// paused or no slot is free

// start an arc between two parts of a CHAR_RYU or a CHAR_UNAGI, picked at
// random from its table. it returns 0 for any other unit. a source of
// EFFECT_LIT_ARCS without a light takes one
int arc_start_spanned(ArcSource *source)
{
    if (world_paused) {
        return 0;
    }
    Unit *unit = source->unit;
    if (unit->family != UNIT_CHARACTER) {
        return 0;
    }
    int count;
    ArcSpan *table;
    if (unit->kind == CHAR_RYU) {
        count = ARC_SPANS_RYU;
        table = arc_spans_ryu;
    } else if (unit->kind == CHAR_UNAGI) {
        count = ARC_SPANS_UNAGI;
        table = arc_spans_unagi;
    } else {
        return 0;
    }
    Arc *arc = arc_find_free(0);
    if (!arc) {
        return 0;
    }
    float spread;
    float width;
    float cap_size;
    int life;
    if (source->kind == EFFECT_SHOCK_ARCS) {
        life = rand() % 6 + 15;
        width = 0.05F;
        cap_size = 0.0F;
        spread = 0.2F;
    } else {
        life = steps_per_second / 2;
        width = 0.4F;
        cap_size = 1.5F;
        spread = 1.0F;
    }
    float strength = source->strength;
    arc->strength = strength * 0.1F;
    short pick = rand() % count;
    arc->mode = ARC_SPANNED;
    ArcSpan *span = &table[pick];
    arc->span = pick;
    if (arc_sound_countdown < 0) {
        vector_copy3(&arc->middle, &source->unit->points[span->first]);
        vector_add(&arc->middle, &arc->middle,
                   &source->unit->points[span->second]);
        // @hack spelling: the arc_sound_countdown assignment sits between the
        // sum and the halving. it could move before or after that pair
        arc_sound_countdown = ARC_SOUND_COUNTDOWN;
        vector_scale(&arc->middle, &arc->middle, 0.5F);
        if (source->strength > 6) {
            sound_start(rand() % 4 + ARC_SOUND, 0, 0, &arc->middle);
        } else {
            sound_start(rand() % 2 * 2 + (ARC_SOUND + 1), 0, 0, &arc->middle);
        }
    } else {
        arc_sound_countdown--;
    }
    MatrixRotateRadians rotate;
    Vector offset;
    switch (span->axis) {
    case AXIS_X:
        rotate = matrix_rotate_x_radians;
        vector_set(&offset, 0.0F, 0.0F, span->radius, 0.0F);
        break;
    case AXIS_Y:
        rotate = matrix_rotate_y_radians;
        vector_set(&offset, span->radius, 0.0F, 0.0F, 0.0F);
        break;
    case AXIS_Z:
        rotate = matrix_rotate_z_radians;
        vector_set(&offset, 0.0F, span->radius, 0.0F, 0.0F);
        break;
    }
    matrix_load_at(&source->unit->matrices[0],
                   &source->unit->points[span->first].x);
    matrix_multiply_rotation(
        matrix_current.m, matrix_current.m,
        source->unit->matrices[UNIT_OWN_MATRICES + span->first].m);
    arc->start_turns.at = random_fraction() * TURN_RADIANS;
    rotate(arc->start_turns.at);
    matrix_current_transform_point(&arc->start.x, &offset.x);
    arc->start_turns.toward = random_fraction() * TURN_RADIANS;
    rotate(arc->start_turns.toward);
    matrix_current_transform_point(&arc->start_toward.x, &offset.x);
    arc->second_pull.toward_origin = 0.0F;
    matrix_load_at(&source->unit->matrices[0],
                   &source->unit->points[span->second].x);
    matrix_multiply_rotation(
        matrix_current.m, matrix_current.m,
        source->unit->matrices[UNIT_OWN_MATRICES + span->second].m);
    arc->end_turns.at =
        (random_fraction() - 0.5F) * HALF_TURN_RADIANS + arc->start_turns.at;
    rotate(arc->end_turns.at);
    matrix_current_transform_point(&arc->end.x, &offset.x);
    arc->end_turns.toward = (random_fraction() - 0.5F) * HALF_TURN_RADIANS +
                            arc->start_turns.toward;
    rotate(arc->end_turns.toward);
    matrix_current_transform_point(&arc->end_toward.x, &offset.x);
    arc->third_pull.toward_origin = 0.0F;
    vector_subtract(&arc->bow, &arc->start, &source->unit->points[span->first]);
    vector_normalize(&arc->bow, &arc->bow);
    vector_subtract(&arc->end_bow, &arc->end,
                    &source->unit->points[span->second]);
    vector_normalize(&arc->end_bow, &arc->end_bow);
    arc->unit = source->unit;
    arc->width = width + arc->strength;
    arc->alpha = 1.0F;
    arc->stray = 0.05F;
    float cap = cap_size;
    if (cap > 0.0F) {
        cap += arc->strength;
    }
    arc->cap_size = cap;
    arc->unk_c7 = 0;
    arc->curved = 1;
    float pull = random_fraction() * 0.4F;
    pull *= spread;
    arc->second_pull.along_bow = pull * arc->strength + 0.2F;
    pull = random_fraction() * 0.4F;
    pull *= spread;
    arc->third_pull.along_bow = pull * arc->strength + 0.2F;
    arc->life = life;
    float jitter = (random_fraction() - 0.5F) * 2.0F;
    arc->life += (int)(jitter * life);
    arc->frames_left = arc->life;
    arc->unk_c2 = 0;
    arc->mesh = rand() % ARC_MESHES + ARC_MESH_FIRST;
    arc->segments = ARC_SEGMENTS;
    if (source->lease == -1 && source->kind == EFFECT_LIT_ARCS) {
        PointLight light;
        const Vector *part = &source->unit->points[ARC_LIGHT_PART];
        D3DVECTOR centre = {part->x, part->y, part->z};
        light.color_vector = effect_light_colors[ARC_LIGHT_COLOR];
        light.position[0] = centre.x;
        light.position[1] = centre.y;
        light.position[2] = centre.z;
        light.attenuation[0] = 0.0F;
        light.attenuation[1] = ARC_LIGHT_LINEAR;
        light.attenuation[2] = ARC_LIGHT_QUADRATIC;
        light.range = ARC_LIGHT_RANGE;
        light.priority = 0;
        light.group = 0;
        // @bug logic: EFFECT_LIT_ARCS runs indefinitely but returns its light
        // after ARC_LIGHT_STEPS. it keeps the old lease and goes dark. if
        // another effect takes that light, arc_source_step overwrites it and
        // arc_source_clear releases it
        source->lease = effect_light_take(&light, ARC_LIGHT_STEPS);
    }
    return 1;
}

// start an arc between random points on the sphere about the unit
int arc_start_around(ArcSource *source)
{
    if (world_paused) {
        return 0;
    }
    Arc *arc = arc_find_free(0);
    if (!arc) {
        return 0;
    }
    arc->strength = source->strength * 0.1F;
    arc->mode = ARC_AROUND;
    arc->start_bearing.turn = random_fraction() * TURN_RADIANS;
    float tilt = random_fraction() * TURN_RADIANS;
    arc->start_bearing.tilt = tilt;
    unit_sphere_point(&arc->start.x, source->unit, &arc->start_bearing.turn,
                      tilt);
    arc->start_toward_bearing.turn = random_fraction() * TURN_RADIANS;
    tilt = random_fraction() * TURN_RADIANS;
    arc->start_toward_bearing.tilt = tilt;
    unit_sphere_point(&arc->start_toward.x, source->unit,
                      &arc->start_toward_bearing.turn, tilt);
    arc->second_pull.toward_origin = 0.0F;
    arc->end_bearing.turn = random_fraction() * TURN_RADIANS;
    tilt = random_fraction() * TURN_RADIANS;
    arc->end_bearing.tilt = tilt;
    unit_sphere_point(&arc->end.x, source->unit, &arc->end_bearing.turn, tilt);
    arc->end_toward_bearing.turn = random_fraction() * TURN_RADIANS;
    tilt = random_fraction() * TURN_RADIANS;
    arc->end_toward_bearing.tilt = tilt;
    unit_sphere_point(&arc->end_toward.x, source->unit,
                      &arc->end_toward_bearing.turn, tilt);
    arc->third_pull.toward_origin = 0.0F;
    // the bow leans out from the unit
    Vector start_offset;
    Vector toward_offset;
    vector_subtract(&start_offset, &arc->start,
                    (Vector *)source->unit->position);
    vector_subtract(&toward_offset, &arc->start_toward,
                    (Vector *)source->unit->position);
    vector_add(&arc->bow, &toward_offset, &start_offset);
    vector_set_length(&arc->bow, &arc->bow, 0.5F);
    // @hack redundant: end_bow copied onto itself, which changes nothing
    vector_copy3(&arc->end_bow, &arc->end_bow);
    arc->unit = source->unit;
    arc->width = arc->strength + 0.05F;
    arc->alpha = 1.0F;
    arc->stray = 0.05F;
    arc->cap_size = arc->strength + 0.3F;
    arc->unk_c7 = 0;
    arc->curved = 1;
    arc->second_pull.along_bow = (random_fraction() - 0.2F) * arc->strength;
    arc->third_pull.along_bow = (random_fraction() - 0.2F) * arc->strength;
    arc->frames_left = arc->life = 10;
    arc->unk_c2 = 0;
    arc->mesh = rand() % ARC_MESHES + ARC_MESH_FIRST;
    arc->segments = ARC_SEGMENTS;
    return 1;
}

// the most points unit_marks_scatter reads
#define SCATTER_MARK_POINTS 16

int unit_marks_scatter(Unit *unit, Vector *points, int count)
{
    if (world_paused) {
        return 0;
    }
    Vector marks[SCATTER_MARK_POINTS];
    if (unit_mark_points(CONTACT_LIST_STRIKE, unit, SCATTER_MARK_POINTS, marks,
                         0) < 9) {
        return 0;
    }
    matrix_stack_push();
    matrix_load_at(&unit->matrices[0], unit->position);
    // @hack redundant: the unit's up worked out, and never read
    Vector up;
    matrix_transform_direction(&matrix_current, &up.x, &axis_y.x);
    // the rectangle's corners go into the unit's space
    matrix_invert_rigid();
    marks[1].w = 1.0F;
    Vector base;
    matrix_current_transform_point(&base.x, &marks[1].x);
    marks[8].w = 1.0F;
    matrix_current_transform_point_in_place(&marks[8].x);
    Vector diagonal;
    vector_subtract(&diagonal, &marks[8], &base);
    matrix_load_at(&unit->matrices[0], unit->position);
    Vector *point = points;
    for (int i = 0; i < count; i++, point++) {
        vector_copy(point, &base);
        point->x += random_fraction() * diagonal.x;
        point->y += diagonal.y;
        point->z += random_fraction() * diagonal.z;
        point->w = 1.0F;
        matrix_current_transform_point_in_place(&point->x);
    }
    matrix_stack_pop();
    return 1;
}

// the most words of the shapes that arc_start_on_shape reads
#define ARC_SHAPE_WORDS 0x100
#define SHAPE_BOX_POINTS 9 // its part's origin, then its eight corners

// start an arc across one face of a box, the last box among the unit's marks of
// CONTACT_LIST_STRIKE. it returns 0 for a unit without one
int arc_start_on_shape(ArcSource *source)
{
    int shapes[ARC_SHAPE_WORDS];
    Vector box[16];
    Vector points[4];
    Vector from;
    Vector up;
    Vector diagonal;
    int found = 0;
    if (world_paused) {
        return 0;
    }
    unit_mark_shapes(source->unit - units, CONTACT_LIST_STRIKE, ARC_SHAPE_WORDS,
                     shapes);
    // only boxes advance past their coordinates. the loop treats every float of
    // other shapes as a potential shape tag
    //
    // @hack redundant: the loop exits before the MARK_SHAPES_END case
    int *at = shapes;
    while (*at != MARK_SHAPES_END) {
        switch (*at++) {
        case MARK_SHAPE_BOX:
            for (int i = 0; i < SHAPE_BOX_POINTS; i++) {
                shape_point_read(&box[i], at);
            }
            found = 1;
            break;
        case MARK_SHAPES_END:
            at--;
            break;
        }
    }
    if (!found) {
        return 0;
    }
    Arc *arc = arc_find_free(0);
    if (!arc) {
        return 0;
    }
    int life = rand() % 6 + 15;
    float strength = source->strength * 0.1F;
    arc->span = 0;
    arc->mode = ARC_STILL;
    arc->strength = strength;
    matrix_stack_push();
    matrix_load_at(&source->unit->matrices[0], source->unit->position);
    matrix_transform_direction_from_to(&matrix_current, &axis_y.x, &up.x);
    matrix_invert_rigid();
    box[1].w = 1.0F;
    matrix_transform_point(&matrix_current, &from.x, &box[1].x);
    box[8].w = 1.0F;
    matrix_current_transform_point_in_place(&box[8].x);
    vector_subtract(&diagonal, &box[8], &from);
    matrix_load_at(&source->unit->matrices[0], source->unit->position);
    for (int i = 0; i < 4; i++) {
        vector_copy(&points[i], &from);
        points[i].x += random_fraction() * diagonal.x;
        points[i].y += diagonal.y;
        points[i].z += random_fraction() * diagonal.z;
        points[i].w = 1.0F;
        matrix_current_transform_point_in_place(&points[i].x);
    }
    matrix_stack_pop();
    vector_copy(&arc->start, &points[0]);
    vector_copy(&arc->start_toward, &points[1]);
    arc->second_pull.toward_origin = 0.0F;
    vector_copy(&arc->end, &points[2]);
    vector_copy(&arc->end_toward, &points[3]);
    arc->third_pull.toward_origin = 0.0F;
    vector_normalize(&arc->bow, &up);
    // @hack redundant: end_bow copied onto itself, which changes nothing
    vector_copy3(&arc->end_bow, &arc->end_bow);
    arc->unit = source->unit;
    arc->width = arc->strength + 0.05F;
    arc->alpha = 1.0F;
    arc->stray = 0.05F;
    arc->cap_size = 0.0F;
    arc->unk_c7 = 0;
    arc->curved = 1;
    arc->second_pull.along_bow =
        (random_fraction() - 0.2F) * arc->strength * 2.0F;
    arc->third_pull.along_bow =
        (random_fraction() - 0.2F) * arc->strength * 2.0F;
    arc->life = life;
    float jitter = (random_fraction() - 0.5F) * 2.0F;
    arc->life += (int)(jitter * life);
    arc->frames_left = arc->life;
    arc->unk_c2 = 0;
    arc->mesh = rand() % ARC_MESHES + ARC_MESH_FIRST;
    arc->segments = ARC_SEGMENTS;
    return 1;
}

// queue a band segment with the mesh's x axis along its length and y across its
// width
void mesh_band_queue(MeshBand *band)
{
    Model *model = (Model *)loaded_files[LOADED_MODEL].data;
    Vector along;
    vector_subtract(&along, &band->to, &band->from);
    Vector eye;
    vector_subtract(&eye, &camera.position, &band->from);
    Vector side;
    vector_cross_inline(&side, &along, &eye);
    vector_set_length(&side, &side, band->width);
    Vector toward_camera;
    vector_cross_inline(&toward_camera, &side, &along);
    vector_normalize(&toward_camera, &toward_camera);
    matrix_push_base();
    __declspec(align(16)) Matrix matrix;
    matrix_copy_inline(&matrix, &matrix_base);
    matrix.m[0] = along.x;
    matrix.m[1] = along.y;
    matrix.m[2] = along.z;
    matrix.m[4] = side.x;
    matrix.m[5] = side.y;
    matrix.m[6] = side.z;
    matrix.m[8] = toward_camera.x;
    matrix.m[9] = toward_camera.y;
    matrix.m[10] = toward_camera.z;
    // @hack spelling: computes the middle in eye, summing its y first. a
    // separate vector could take the sums in order
    //
    // @hack redundant: the if (false) block never runs. it names
    // matrix_current._23, matrix_current._14 and a zero
    eye.y = band->from.y + band->to.y;
    if (false) {
        float element_23 = matrix_current._23;
        float element_14 = matrix_current._14;
        float zero = 0.0F;
    }
    eye.x = band->from.x + band->to.x;
    eye.z = band->from.z + band->to.z;
    eye.x *= 0.5F;
    eye.y *= 0.5F;
    eye.z *= 0.5F;
    matrix_translate_xyz_looped(eye.x, eye.y, eye.z);
    matrix_product(&matrix_current, &matrix, &matrix_current);
    matrix_copy_inline(&matrix, &matrix_current);
    mesh_queue(model, 0, band->mesh, &matrix, band->alpha, DRAW_GROUP_FRAME);
    matrix_pop(1);
}

// the CurveSegmentHook of a MeshBand: queue the segment that ends at to, and
// start the next one there. each joint strays, unless world_paused is 1
void mesh_band_step(const Vector *from, const Vector *to, void *context)
{
    MeshBand *band = (MeshBand *)context;
    Model *model = (Model *)loaded_files[LOADED_MODEL].data;
    band->to.x = to->x;
    band->to.y = to->y;
    band->to.z = to->z;
    if (band->last_segment != band->segment && world_paused != 1) {
        // @hack redundant: unk_42 read before the strays and stored back
        // after them, which changes nothing
        unsigned short kept = band->unk_42;
        band->to.x += ((random_fraction() - 0.5F) * 2.0F) * band->stray;
        band->to.y += ((random_fraction() - 0.5F) * 2.0F) * band->stray;
        band->to.z += ((random_fraction() - 0.5F) * 2.0F) * band->stray;
        band->unk_42 = kept;
    }
    if (band->cap_size > 0.0F) {
        if (band->segment == 0) {
            float size =
                world_paused != 1
                    ? ((random_fraction() - 0.5F) * 2.0F) * 0.125F + 0.25F
                    : 0.375F;
            float scale = (size * 1.5F) * band->cap_size;
            matrix_push_base();
            matrix_translate_xyz(band->from.x, band->from.y, band->from.z);
            matrix_product(&matrix_current, &camera_matrices.rotation,
                           &matrix_current);
            matrix_scale(scale, scale, scale);
            __declspec(align(16)) Matrix matrix;
            matrix_copy_inline(&matrix, &matrix_current);
            mesh_queue(model, 0, band->cap_mesh, &matrix, band->alpha,
                       DRAW_GROUP_FRAME);
            matrix_pop(1);
        } else if (band->last_segment == band->segment) {
            float size =
                world_paused != 1
                    ? ((random_fraction() - 0.5F) * 2.0F) * 0.125F + 0.25F
                    : 0.375F;
            float scale = (size * 1.5F) * band->cap_size;
            matrix_push_base();
            matrix_translate_xyz(band->to.x, band->to.y, band->to.z);
            matrix_product(&matrix_current, &camera_matrices.rotation,
                           &matrix_current);
            matrix_scale(scale, scale, scale);
            __declspec(align(16)) Matrix matrix;
            matrix_copy_inline(&matrix, &matrix_current);
            mesh_queue(model, 0, band->cap_mesh, &matrix, band->alpha,
                       DRAW_GROUP_FRAME);
            matrix_pop(1);
        }
    }
    mesh_band_queue(band);
    band->from.x = band->to.x;
    band->from.y = band->to.y;
    band->from.z = band->to.z;
    band->segment++;
}

// return a free arc. where none is free it returns null, or with steal set the
// arc with the fewest frames left
Arc *arc_find_free(int steal)
{
    Arc *arc = arcs;
    unsigned int i;
    for (i = 0; i < ARCS; i++, arc++) {
        if (arc->frames_left < 0) {
            break;
        }
    }
    if (i < ARCS) {
        return arc;
    }
    if (!steal) {
        return 0;
    }
    Arc *fewest = arcs;
    int least = 0x7fffffff;
    for (i = 0; i < ARCS; i++) {
        if (least > arcs[i].frames_left) {
            fewest = &arcs[i];
            least = arcs[i].frames_left;
        }
    }
    return fewest;
}

// free source and give back its light. its unit's model stops glowing: the
// emissive colour of each lit material becomes black
void arc_source_clear(ArcSource *source)
{
    if (source->unit && source->unit->model) {
        Vector black = {0.0F, 0.0F, 0.0F, 1.0F};
        model_visit_parts(source->unit->model, mesh_part_emissive_set, &black);
    }
    source->unit = 0;
    source->strength = 0;
    source->time = -1;
    source->kind = 0;
    source->period = 11;
    if (source->lease != -1) {
        effect_light_release(source->lease);
    }
    source->lease = -1;
    source->age = 0;
}

// drift the angles unless world_paused is 1. place the endpoints on the current
// pose and return 1 with the span table and count. only CHAR_RYU and CHAR_UNAGI
// have spans. return 0 without placing points for other units
int arc_spanned_place(Arc *arc, ArcSpan **table, int *count)
{
    if (world_paused != 1) {
        arc->start_turns.at += (random_fraction() - 0.2F) * ARC_DRIFT;
        arc->start_turns.toward += (random_fraction() - 0.2F) * ARC_DRIFT;
        arc->end_turns.at += (random_fraction() - 0.2F) * ARC_DRIFT;
        arc->end_turns.toward += (random_fraction() - 0.2F) * ARC_DRIFT;
    }
    Unit *unit = arc->unit;
    if (unit->family != UNIT_CHARACTER) {
        return 0;
    }
    if (unit->kind == CHAR_RYU) {
        *count = ARC_SPANS_RYU;
        *table = arc_spans_ryu;
    } else if (unit->kind == CHAR_UNAGI) {
        *count = ARC_SPANS_UNAGI;
        *table = arc_spans_unagi;
    } else {
        return 0;
    }
    ArcSpan *span = &(*table)[arc->span];
    MatrixRotateRadians rotate;
    Vector offset;
    switch (span->axis) {
    case AXIS_X:
        rotate = matrix_rotate_x_radians;
        vector_set(&offset, 0.0F, 0.0F, span->radius, 0.0F);
        break;
    case AXIS_Y:
        rotate = matrix_rotate_y_radians;
        vector_set(&offset, span->radius, 0.0F, 0.0F, 0.0F);
        break;
    case AXIS_Z:
        rotate = matrix_rotate_z_radians;
        vector_set(&offset, 0.0F, span->radius, 0.0F, 0.0F);
        break;
    }
    matrix_load_at(&arc->unit->matrices[0], &arc->unit->points[span->first].x);
    matrix_multiply_rotation(
        matrix_current.m, matrix_current.m,
        arc->unit->matrices[UNIT_OWN_MATRICES + span->first].m);
    rotate(arc->start_turns.at);
    matrix_transform_point_from_to(&matrix_current, &offset.x, &arc->start.x);
    rotate(arc->start_turns.toward);
    matrix_transform_point_from_to(&matrix_current, &offset.x,
                                   &arc->start_toward.x);
    matrix_load_at(&arc->unit->matrices[0], &arc->unit->points[span->second].x);
    matrix_multiply_rotation(
        matrix_current.m, matrix_current.m,
        arc->unit->matrices[UNIT_OWN_MATRICES + span->second].m);
    rotate(arc->end_turns.at);
    matrix_transform_point_from_to(&matrix_current, &offset.x, &arc->end.x);
    rotate(arc->end_turns.toward);
    matrix_transform_point_from_to(&matrix_current, &offset.x,
                                   &arc->end_toward.x);
    return 1;
}

// keep the sphere centred on the unit. let points drift over it unless
// world_paused is 1
void arc_around_wander(Arc *arc)
{
    if (world_paused != 1) {
        arc->start_bearing.turn += (random_fraction() - 0.2F) * ARC_DRIFT;
        arc->start_bearing.tilt += (random_fraction() - 0.2F) * ARC_DRIFT;
        arc->start_toward_bearing.turn +=
            (random_fraction() - 0.2F) * ARC_DRIFT;
        arc->start_toward_bearing.tilt +=
            (random_fraction() - 0.2F) * ARC_DRIFT;
        arc->end_bearing.turn += (random_fraction() - 0.2F) * ARC_DRIFT;
        arc->end_bearing.tilt += (random_fraction() - 0.2F) * ARC_DRIFT;
        arc->end_toward_bearing.turn += (random_fraction() - 0.2F) * ARC_DRIFT;
        arc->end_toward_bearing.tilt += (random_fraction() - 0.2F) * ARC_DRIFT;
    }
    sphere_point(&arc->start.x, arc->unit->position, &arc->start_bearing.turn,
                 &arc->start_bearing.tilt);
    sphere_point(&arc->start_toward.x, arc->unit->position,
                 &arc->start_toward_bearing.turn,
                 &arc->start_toward_bearing.tilt);
    {
        float offset[3];
        float c = cosf(arc->end_bearing.tilt);
        offset[0] = FLOAT_UNROUNDED(cos((double)arc->end_bearing.turn)) * c *
                    ARC_SPHERE_RADIUS;
        offset[1] = FLOAT_UNROUNDED(sin((double)arc->end_bearing.tilt)) *
                    ARC_SPHERE_RADIUS;
        offset[2] = FLOAT_UNROUNDED(sin((double)arc->end_bearing.turn)) * c *
                    ARC_SPHERE_RADIUS;
        floats3_add(&arc->end.x, offset, arc->unit->position);
    }
    sphere_point(&arc->end_toward.x, arc->unit->position,
                 &arc->end_toward_bearing.turn, &arc->end_toward_bearing.tilt);
}
