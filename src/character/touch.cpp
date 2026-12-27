// choose the lowest-cost mark among candidate units (contact/mark.h), then run
// the strike tests on that point. characters and items must be in sight.
// objects need not

#include <math.h>
#include "character/actions.h"
#include "character/arc.h"
#include "character/current.h"
#include "character/file.h"
#include "character/heading.h"
#include "character/info.h"
#include "character/move.h"
#include "character/move_rules.h"
#include "character/rule.h"
#include "character/state.h"
#include "character/strike.h"
#include "character/touch.h"
#include "collision/mesh.h"
#include "collision/probe.h"
#include "contact/mark.h"
#include "item/carried.h"
#include "item/table.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/sort.h"
#include "math/transform.h"
#include "math/vector.h"
#include "object/command.h"
#include "object/object.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/unit.h"

#define TOUCH_CANDIDATES 128
#define TOUCH_UNIT_POINTS 24

// candidate type affects target cost
#define CANDIDATE_KEPT_ON_REST 0x1
#define CANDIDATE_NO_HEALTH 0x2 // nothing reads it
#define CANDIDATE_OBJECT 0x4
// object_is_touch_preferred accepted this object
#define CANDIDATE_PREFERRED 0x8
// a previous shuriken hit, tested only for TOUCH_KIND_NO_TURN_SYURI
#define CANDIDATE_SYURI_HIT 0x10
#define CANDIDATE_PAST_REACH 0x20
#define CANDIDATE_BOTH_ALOFT 0x40
#define CANDIDATE_COSTLIER 0x80 // TRAIT_TOUCH_COSTLIER
#define CANDIDATE_UNANSWERED 0x100
#define CANDIDATE_EXTRA_COST 0x200 // nothing sets it
#define CANDIDATE_BULLT_09 0x400 // nothing reads it

// facing modes require a target ahead. other modes double vertical distance
// unless they use landing or level distance
//
// @hack spelling: test continuous facing last
#define TOUCH_KIND_IS_FACING(kind)                                             \
    ((kind) == TOUCH_KIND_FACE || (kind) == TOUCH_KIND_FACE_EXTENDED ||        \
     (kind) == TOUCH_KIND_FACE_CIRCLE_POSITIVE ||                              \
     (kind) == TOUCH_KIND_FACE_CIRCLE_NEGATIVE ||                              \
     (kind) == TOUCH_KIND_FACE_HEADING || (kind) == TOUCH_KIND_FACE_DOWN ||    \
     (kind) == TOUCH_KIND_FACE_BULLT_09 ||                                     \
     (kind) == TOUCH_KIND_FACE_CONTINUOUS)
// these level modes require distance plus the turn penalty to fit within reach
#define TOUCH_KIND_HOLDS_COST_TO_REACH(kind)                                   \
    ((kind) == TOUCH_KIND_LIMITED || (kind) == TOUCH_KIND_LIMITED_NEAR ||      \
     (kind) == TOUCH_KIND_LIMITED_AHEAD ||                                     \
     (kind) == TOUCH_KIND_LIMITED_EXTENDED ||                                  \
     (kind) == TOUCH_KIND_LIMITED_EXTENDED_NEAR ||                             \
     (kind) == TOUCH_KIND_PULLS_ONCE)
// score by turn alone, ignoring distance
#define TOUCH_KIND_COSTS_TURN_ALONE(kind)                                      \
    (((kind) == TOUCH_KIND_TURN || (kind) == TOUCH_KIND_TURN_EXTENDED ||       \
      (kind) == TOUCH_KIND_CIRCLE_POSITIVE ||                                  \
      (kind) == TOUCH_KIND_CIRCLE_NEGATIVE ||                                  \
      (kind) == TOUCH_KIND_TURN_EXTENDED_FIRST ||                              \
      TOUCH_KIND_IS_LANDING_OR_LEVEL(kind)) &&                                 \
     !TOUCH_KIND_HOLDS_COST_TO_REACH(kind))
// allow targets beyond reach up to but excluding PAST_REACH_MOST
#define TOUCH_KIND_TAKES_PAST_REACH(kind)                                      \
    ((kind) == TOUCH_KIND_PAST_REACH || (kind) == TOUCH_KIND_LAND_EXTENDED ||  \
     (kind) == TOUCH_KIND_LAND_EXTENDED_NEAR ||                                \
     (kind) == TOUCH_KIND_LEVEL_EXTENDED ||                                    \
     (kind) == TOUCH_KIND_LEVEL_EXTENDED_NEAR ||                               \
     (kind) == TOUCH_KIND_LIMITED_EXTENDED ||                                  \
     (kind) == TOUCH_KIND_LIMITED_EXTENDED_NEAR ||                             \
     (kind) == TOUCH_KIND_TURN_EXTENDED ||                                     \
     (kind) == TOUCH_KIND_TURN_EXTENDED_FIRST ||                               \
     (kind) == TOUCH_KIND_FACE_EXTENDED ||                                     \
     (kind) == TOUCH_KIND_SNAP_TURN_EXTENDED)

// sides of the plane tested by current_point_in_half
#define HALF_PLUS_Z 0
#define HALF_MINUS_Z 1
#define HALF_PLUS_X 2
#define HALF_MINUS_X 3

// parallel arrays indexed by candidate. w stores the radius of each mark
Vector touch_candidates[TOUCH_CANDIDATES];

// proposed touch kind per candidate
unsigned char touch_candidate_kinds[TOUCH_CANDIDATES];

unsigned short touch_candidate_flags[TOUCH_CANDIDATES];

unsigned char touch_candidate_scored[TOUCH_CANDIDATES];

unsigned char touch_candidate_units[TOUCH_CANDIDATES];

// mark points on one unit
Vector touch_unit_points[TOUCH_UNIT_POINTS];

// index within the unit's marks
unsigned char touch_candidate_marks[TOUCH_CANDIDATES];

// unused distance to each mark's edge
float touch_candidate_distances[TOUCH_CANDIDATES];

// distance to each mark's edge perpendicular to heading_up
float touch_candidate_level_distances[TOUCH_CANDIDATES];

unsigned char touch_unit_point_parts[TOUCH_UNIT_POINTS];

float touch_candidate_costs[TOUCH_CANDIDATES];

// candidate indices in order of increasing cost
int touch_candidate_order[TOUCH_CANDIDATES];

// gather candidates and write their count, reach and spread. TOUCH_KIND_NONE
// and non-strike moves return zero without writing. TOUCH_KIND_AIM tests the
// aim directly and returns zero even if it starts a move
int touch_candidates_prepare(int *count, float *range, int kind, float *spread);
// try STRIKE_CHAIN moves in order until one selects a target, lacks a strike or
// sets STRIKE_TOUCH_KEPT
void touch_chain_strikes(int count);
// choose a target under this mode's range rules and run touch_answer. preserve
// the current target if none qualifies
void touch_candidate_choose(int count, int kind, float range, float spread);
// use the first successful test. a move change also sets the target kind.
// TOUCH_KIND_ENDING clears the target. range is the strike's reach. distance
// runs across heading_up to the mark's edge. TOUCH_KIND_AIM passes 0 for both.
// the current move must have a strike
void touch_answer(Touch *touch, float range, float distance);
// wall immediately behind or in front of the target
int unit_sees_wall_behind(Unit *unit, Unit *other);
// return the number of candidates collected. only Ryu also considers
// non-characters
int touch_candidates_gather(int kind);

// append to the candidate list and return the new count

// opposing characters only, excluding SIDE_NEUTRAL
int touch_candidates_add_characters(int count, int kind);
// objects whose hit mode accepts the move's first held item
int touch_candidates_add_objects(int count);
// include ITEM_BULLT_09 in TOUCH_KIND_BULLT_09 and TOUCH_KIND_FACE_BULLT_09
int touch_candidates_add_bullt_09(int count, int kind);

// include points on the dividing plane
int current_point_in_half(const float *point, int half);

// @hack link: replacing __forceinline with inline changes current_touch_update
static __forceinline int current_strike_touch(void)
{
    Strike *strike = unit_strike(current_index, 0, 0, STATE_NOW);
    if (!strike) {
        return 0;
    }
    return strike->touch;
}

// follow the mark on other. return 0 if the mark disappeared
//
// @hack link: replacing __forceinline with inline changes current_touch_update
static __forceinline bool touch_follow(Touch *touch, Unit *other)
{
    int count = unit_mark_points(CONTACT_LIST_STRUCK, other, TOUCH_UNIT_POINTS,
                                 touch_unit_points, 0);
    if (count > touch->mark) {
        vector_copy(&touch->point, &touch_unit_points[touch->mark]);
        return true;
    }
    return false;
}

void current_touch_update(void)
{
    if (current_info->side == SIDE_NEUTRAL) {
        return;
    }
    Touch *touch = &current_state->touch;
    if (current_unit->move_subclass != MOVE_SUBCLASS_STRIKE) {
        touch_clear(touch);
        return;
    }
    if (current_state->struck_ahead) {
        return;
    }
    bool chosen = false;
    if (current_unit->motion_request || current_state->strike_continued) {
        int strike_touch = current_strike_touch();
        int kind = strike_touch & STRIKE_TOUCH_KIND;
        if (!(strike_touch & STRIKE_TOUCH_KEPT)) {
            int count;
            float spread;
            float range;
            touch_clear(touch);
            unsigned char state = TOUCH_NONE;
            if (touch_candidates_prepare(&count, &range, kind, &spread)) {
                if (count) {
                    touch_candidate_choose(count, kind, range, spread);
                }
                state = touch->state;
                if (!state) {
                    touch_chain_strikes(count);
                }
            }
            if (!state) {
                state = touch->state;
            }
            if (!state) {
                return;
            }
            chosen = true;
        } else {
            if (!touch->state) {
                return;
            }
            touch->kind = kind;
        }
    }
    if (!chosen) {
        if (!touch->state) {
            return;
        }
        if (!TOUCH_KIND_KEEPS_POINT(touch->kind)) {
            Unit *other = &units[touch->unit];
            bool kept = false;
            switch (other->family) {
            case UNIT_CHARACTER:
                kept = touch_follow(touch, other);
                break;
            case UNIT_OBJECT:
                kept = object_hit_mode(touch->unit) >= 0 &&
                       touch_follow(touch, other);
                break;
            case UNIT_ITEM:
                kept =
                    other->kind == ITEM_BULLT_09 && touch_follow(touch, other);
                break;
            }
            if (!kept) {
                touch_clear(touch);
            }
        }
    }
    if (!touch->state) {
        return;
    }
    Vector offset;
    vector_subtract(&offset, &touch->point, &current_unit->positions[0]);
    touch->distance = vector_length(&offset);
}

int touch_candidates_prepare(int *count, float *range, int kind, float *spread)
{
    if (kind == TOUCH_KIND_NONE) {
        return 0;
    }
    if (kind == TOUCH_KIND_AIM) {
        CharacterState *state = current_state;
        if (state->aim.state) {
            Touch touch;
            vector_set(&touch.point, 0.0F, 0.0F, 0.0F, 0.0F);
            touch.distance = 0.0F;
            touch.state = TOUCH_IN_REACH;
            touch.kind = TOUCH_KIND_AIM;
            touch.unit = UNITS;
            touch.mark = 0;
            vector_copy(&touch.point, &state->aim.point);
            touch_answer(&touch, 0.0F, 0.0F);
        }
        return 0;
    }
    Strike *strike = unit_strike(current_index, 0, 0, STATE_NOW);
    if (!strike) {
        return 0;
    }
    // @hack redundant: the only caller always supplies both range and spread
    if (range) {
        *range = strike->reach;
    }
    if (spread) {
        *spread = strike->spread;
    }
    *count = touch_candidates_gather(kind);
    return 1;
}

static inline int current_strike_reach_spread(float *range, float *spread)
{
    Strike *strike = unit_strike(current_index, 0, 0, STATE_NOW);
    if (!strike) {
        return 0;
    }
    *range = strike->reach;
    *spread = strike->spread;
    return 1;
}

void touch_chain_strikes(int count)
{
    // @bug memory: before the chain search, touch_answer can start a move and
    // clear the target with TOUCH_KIND_ENDING. if the new move has no strike,
    // the search dereferences null
    Strike *strike = unit_strike(current_index, 0, 0, STATE_NOW);
    for (strike++; strike->move != MOVE_NONE && strike->kind != STRIKE_END;
         strike++) {
        if (strike->kind == STRIKE_CHAIN) {
            current_move_start(strike->move);
            int strike_touch = current_strike_touch();
            int kind = strike_touch & STRIKE_TOUCH_KIND;
            if (strike_touch & STRIKE_TOUCH_KEPT) {
                break;
            }
            float range;
            float spread;
            if (!current_strike_reach_spread(&range, &spread)) {
                break;
            }
            if (count) {
                touch_candidate_choose(count, kind, range, spread);
            }
            if (current_state->touch.state) {
                break;
            }
        }
    }
}

// Ryu prefers his partner's marks after the move in this slot
#define PARTNER_SLOT 0x4b
// each step of airtime adds JUMP_RANGE_PER_STEP times the strike's reach to the
// landing range
#define JUMP_RISE_STEPS 20.0F
#define JUMP_RANGE_PER_STEP 0.025F
// height limit above the MOVE_CLASS_ALOFT origin for level targets
#define LEVEL_HEIGHT_MOST 1.0F
// minimum forward distance
#define FACING_LEAST 0.01F
#define HEIGHT_WEIGHT 2.0F
// absolute range limit for targets beyond reach
#define PAST_REACH_MOST 20.0F
// cost deducted per unit of radius
#define RADIUS_COST 0.0F
// landing and level modes reject an object whose drop below the airborne origin
// exceeds level_ground_height by more than this. the two can have different
// bases. current_ground_probe measures that height from the unit's position
// plus any offset, and a supporting face can set it to 0
#define BELOW_GROUND_MOST 1.0F

void touch_candidate_choose(int count, int kind, float range, float spread)
{
    int scored = 0;
    int partner_favoured = 0;
    int partner = 0;
    if (current_unit->kind == CHAR_RYU &&
        unit_move_for_slot_inline(current_unit, PARTNER_SLOT) ==
            current_unit->move_before &&
        current_state->partner_set) {
        partner_favoured = 1;
        partner = current_state->partner;
    }
    Vector origin;
    unit_class_point(&origin.x, current_unit, 0, MOVE_CLASS_ALOFT);
    for (int i = 0; i < count; i++) {
        touch_candidate_distances[i] = 0.0F;
        touch_candidate_costs[i] = 0.0F;
        float place_cost = 0.0F;
        float reach = range;
        int taken_kind = kind;
        touch_candidate_order[i] = i;
        touch_candidate_scored[i] = 0;
        if ((touch_candidate_flags[i] & CANDIDATE_OBJECT) &&
            kind == TOUCH_KIND_FACE_DOWN) {
            continue;
        }
        Vector offset;
        if (TOUCH_KIND_IS_LANDING(kind)) {
            // @hack spelling: unit_gravity written out, not called
            Unit *unit = current_unit;
            float gravity = UNIT_GRAVITY;
            Vector velocity;
            float landing[4];
            float time;
            velocity.x = 0.0F;
            velocity.z = 0.0F;
            velocity.w = 0.0F;
            if (unit->family == UNIT_CHARACTER && unit->record < CHARACTERS) {
                switch (character_states[unit->record].action) {
                case ACTION_DROP:
                    gravity = UNIT_GRAVITY_STRONGEST;
                    break;
                case ACTION_ADVANCE_UNLESS_IN_REACH:
                case ACTION_VERTICAL_JUMP:
                    gravity = UNIT_GRAVITY_STRONG;
                    break;
                }
            }
            velocity.y = gravity * JUMP_RISE_STEPS;
            if (!unit_arc_landing(unit, landing, &origin.x, &velocity.x, &time,
                                  touch_candidates[i].y)) {
                continue;
            }
            floats3_subtract(&offset.x, &touch_candidates[i].x, landing);
            reach = time * range * JUMP_RANGE_PER_STEP;
            if (kind == TOUCH_KIND_LAND_AHEAD &&
                vector_dot_inline(
                    &offset, (Vector *)&current_state->heading_space._31) <=
                    0.0F) {
                continue;
            }
        } else if (TOUCH_KIND_IS_LEVEL(kind)) {
            vector_subtract(&offset, &touch_candidates[i], &origin);
            if (offset.y >= LEVEL_HEIGHT_MOST) {
                continue;
            }
            offset.y = 0.0F;
            if ((kind == TOUCH_KIND_LEVEL_AHEAD ||
                 kind == TOUCH_KIND_LIMITED_AHEAD) &&
                vector_dot(&offset,
                           (Vector *)&current_state->heading_space._31) <=
                    0.0F) {
                continue;
            }
        } else if (TOUCH_KIND_IS_FACING(kind)) {
            Vector facing;
            vector_subtract(&offset, &touch_candidates[i], &origin);
            if (kind == TOUCH_KIND_FACE_DOWN) {
                vector_scale(&facing,
                             (Vector *)&current_state->heading_space._21,
                             -0.5F);
                facing.x += current_state->heading_space._31;
                facing.y += current_state->heading_space._32;
                facing.z += current_state->heading_space._33;
                vector_normalize(&facing, &facing);
            } else if (kind == TOUCH_KIND_FACE_HEADING) {
                vector_copy3(&facing,
                             (const Vector *)&current_state->heading_space._31);
            } else {
                vector_copy3(&facing, &current_state->direction);
            }
            float along = vector_dot(&offset, &facing);
            if (along <= 0.0F) {
                continue;
            }
            // @hack redundant: along is already above -FACING_LEAST
            if (along <= FACING_LEAST && along >= -FACING_LEAST) {
                continue;
            }
            if (spread * (ANGLE_TURN / 8) <
                vector_angle_units(&offset, &facing)) {
                continue;
            }
        } else {
            vector_subtract(&offset, &touch_candidates[i], &origin);
            vector_scale_along(&offset, &offset, &current_state->heading_up,
                               HEIGHT_WEIGHT);
        }
        float distance = vector_length(&offset) - touch_candidates[i].w;
        if (0.0F != range && distance >= reach) {
            if (!TOUCH_KIND_TAKES_PAST_REACH(kind) ||
                !(PAST_REACH_MOST > distance)) {
                continue;
            }
            unsigned short flags = touch_candidate_flags[i];
            if (flags & CANDIDATE_OBJECT) {
                continue;
            }
            if (TOUCH_KIND_IS_LANDING_OR_LEVEL(kind)) {
                taken_kind = TOUCH_KIND_PAST_REACH;
            }
            // @bug logic: CANDIDATE_PAST_REACH survives the next search in
            // touch_chain_strikes. even within the new strike's reach the
            // target costs 400 extra and sets TOUCH_PAST_REACH
            touch_candidate_flags[i] = flags | CANDIDATE_PAST_REACH;
        }
        float level_distance;
        {
            Vector level;
            vector_scale_along(&level, &offset, &current_state->heading_up,
                               0.0F);
            level_distance = vector_length(&level) - touch_candidates[i].w;
        }
        if (!TOUCH_KIND_COSTS_TURN_ALONE(taken_kind)) {
            place_cost = distance;
        }
        // a half turn from the stick's heading costs range times spread
        if (!TOUCH_KIND_IS_FACING(taken_kind)) {
            Vector pushed;
            vector_normalize(&offset, &offset);
            vector_set(&pushed, 0.0F, 0.0F, 1.0F, 0.0F);
            matrix_push(&current_state->heading_space);
            matrix_rotate_y(current_state->stick.push_heading);
            matrix_current_transform_direction_in_place(&pushed.x);
            matrix_pop(1);
            vector_normalize(&pushed, &pushed);
            float turn = acos_clamped(vector_dot(&offset, &pushed)) * range *
                         spread * (1.0F / HALF_TURN_RADIANS);
            place_cost += ABS(turn);
        }
        if (TOUCH_KIND_HOLDS_COST_TO_REACH(taken_kind) && 0.0F != range &&
            place_cost >= reach) {
            if (!TOUCH_KIND_TAKES_PAST_REACH(taken_kind) ||
                !(PAST_REACH_MOST > distance)) {
                continue;
            }
            unsigned short flags = touch_candidate_flags[i];
            if (flags & CANDIDATE_OBJECT) {
                continue;
            }
            if (TOUCH_KIND_IS_LANDING_OR_LEVEL(taken_kind)) {
                taken_kind = TOUCH_KIND_PAST_REACH;
            }
            touch_candidate_flags[i] = flags | CANDIDATE_PAST_REACH;
        }
        unsigned short flags = touch_candidate_flags[i];
        float cost = place_cost - touch_candidates[i].w * RADIUS_COST;
        if (flags & CANDIDATE_KEPT_ON_REST) {
            cost += 100.0F;
        }
        if ((flags & CANDIDATE_OBJECT) && !(flags & CANDIDATE_PREFERRED)) {
            cost += 200.0F;
        }
        if (flags & CANDIDATE_SYURI_HIT) {
            cost += 1000.0F;
        }
        if (flags & CANDIDATE_PAST_REACH) {
            cost += 400.0F;
        }
        if (flags & CANDIDATE_BOTH_ALOFT) {
            cost -= 100.0F;
        }
        if (flags & CANDIDATE_COSTLIER) {
            cost += 200.0F;
        }
        if (flags & CANDIDATE_UNANSWERED) {
            cost += 1000.0F;
        }
        if (flags & CANDIDATE_EXTRA_COST) {
            cost += 200.0F;
        }
        if (partner_favoured && partner == touch_candidate_units[i]) {
            cost -= 1000.0F;
        }
        touch_candidate_scored[i] = 1;
        touch_candidate_distances[i] = distance;
        touch_candidate_costs[i] = cost;
        touch_candidate_level_distances[i] = level_distance;
        touch_candidate_kinds[i] = taken_kind;
        scored = 1;
    }
    if (!scored) {
        return;
    }
    order_sort_by_keys(count, touch_candidate_order, touch_candidate_costs, 0);
    CharacterState *state = current_state;
    for (int n = 0; n < count; n++) {
        int i = touch_candidate_order[n];
        if (!touch_candidate_scored[i]) {
            continue;
        }
        int hidden;
        if (touch_candidate_flags[i] & CANDIDATE_OBJECT) {
            hidden =
                TOUCH_KIND_IS_LANDING_OR_LEVEL(touch_candidate_kinds[i]) &&
                state->surroundings.level_ground_height + BELOW_GROUND_MOST <
                    origin.y - touch_candidates[i].y;
        } else {
            hidden = probe_segment_pass_8_to_13(
                &origin.x, &touch_candidates[i].x, 0, 0, 0, 0);
        }
        if (hidden) {
            continue;
        }
        // @hack redundant: i already holds touch_candidate_order[n]
        i = touch_candidate_order[n];
        Touch *touch = &state->touch;
        touch->state = TOUCH_IN_REACH;
        unsigned short flags = touch_candidate_flags[i];
        if (flags & CANDIDATE_UNANSWERED) {
            touch->state = TOUCH_UNANSWERED;
        } else if (flags & CANDIDATE_PAST_REACH) {
            touch->state = TOUCH_PAST_REACH;
        }
        touch->kind = touch_candidate_kinds[i];
        touch->unit = touch_candidate_units[i];
        touch->mark = touch_candidate_marks[i];
        vector_copy(&touch->point, &touch_candidates[i]);
        touch_answer(touch, range, touch_candidate_level_distances[i]);
        return;
    }
}

// angular tolerance around the test axis
#define WAY_TEST_ANGLE_MOST (ANGLE_TURN / 8)

// direction to the target in body space
//
// @hack link: replacing __forceinline with inline changes touch_answer
static __forceinline void current_touch_local(Vector *local, const Touch *touch)
{
    Vector origin;
    unit_class_point(&origin.x, current_unit, 0, MOVE_CLASS_ALOFT);
    vector_subtract(local, &touch->point, &origin);
    point_transform_inline(&local->x, &local->x,
                           &current_state->body_space_inverse);
}

// angle from the axis, up to half a turn. along is the axial component and
// across is the perpendicular distance
//
// @hack spelling: macro declaring angle with a redundant short cast instead of
// an inline function returning int
#define AXIS_ANGLE(across, along)                                              \
    int angle = (short)(atan2(across, along) * RADIANS_TO_ANGLE);              \
    angle = ABS(angle)

void touch_answer(Touch *touch, float range, float distance)
{
    if (touch->state == TOUCH_NONE || touch->state == TOUCH_UNANSWERED) {
        return;
    }
    // @hack spelling: each exit from the walk sets next and leaves by goto. the
    // alternative assigns the unit's move to next before the walk and exits
    // with breaks
    int kind = TOUCH_KIND_NONE;
    unsigned short move = current_unit->move;
    unsigned short next;
    // @bug memory: targeting the aim point sets touch->unit to UNITS. reading
    // other->record goes one past the unit array
    Unit *other = &units[touch->unit];
    CharacterInfo *other_info = &character_infos[other->record];
    CharacterState *other_state = &character_states[other->record];
    Strike *test = unit_strike(current_index, 0, 0, STATE_NOW);
    test++;
    while (test->move != MOVE_NONE) {
        if (test->kind == STRIKE_END) {
            next = move;
            goto out;
        }
        int found = 0;
        int half;
        switch (test->kind) {
        case STRIKE_TEST_ANY:
            found = 1;
            break;
        case STRIKE_TEST_PLUS_Z: {
            Vector local;
            current_touch_local(&local, touch);
            AXIS_ANGLE(local.x, local.z);
            if (angle <= WAY_TEST_ANGLE_MOST) {
                found = 1;
            }
            break;
        }
        case STRIKE_TEST_MINUS_Z: {
            Vector local;
            current_touch_local(&local, touch);
            AXIS_ANGLE(-local.x, -local.z);
            if (angle <= WAY_TEST_ANGLE_MOST) {
                found = 1;
            }
            break;
        }
        case STRIKE_TEST_NEAR_PLUS_X: {
            Vector local;
            if (test->reach >= distance) {
                current_touch_local(&local, touch);
                AXIS_ANGLE(-local.z, local.x);
                if (angle <= WAY_TEST_ANGLE_MOST) {
                    found = 1;
                }
            }
            break;
        }
        case STRIKE_TEST_NEAR_MINUS_X: {
            Vector local;
            if (test->reach >= distance) {
                current_touch_local(&local, touch);
                AXIS_ANGLE(local.z, -local.x);
                if (angle <= WAY_TEST_ANGLE_MOST) {
                    found = 1;
                }
            }
            break;
        }
        case STRIKE_TEST_PLUS_Y: {
            Vector local;
            current_touch_local(&local, touch);
            AXIS_ANGLE(sqrt(local.z * local.z + local.x * local.x), local.y);
            if (angle <= WAY_TEST_ANGLE_MOST) {
                found = 1;
            }
            break;
        }
        case STRIKE_TEST_MINUS_Y: {
            Vector local;
            current_touch_local(&local, touch);
            AXIS_ANGLE(sqrt(local.x * local.x + local.z * local.z), -local.y);
            if (angle <= WAY_TEST_ANGLE_MOST) {
                found = 1;
            }
            break;
        }
        case STRIKE_TEST_NEAR:
            if (test->reach >= distance) {
                found = 1;
            }
            break;
        case STRIKE_TEST_FAR:
            if (distance > range * 0.5F) {
                found = 1;
            }
            break;
        case STRIKE_TEST_NEAR_KEPT_ON_REST:
            if (test->reach >= distance && other->family == UNIT_CHARACTER &&
                other->move_class_before == MOVE_CLASS_KEPT_ON_REST) {
                found = 1;
            }
            break;
        case STRIKE_TEST_NEAR_NO_HEALTH:
            if (test->reach >= distance && other->family == UNIT_CHARACTER &&
                other->move_class_before == MOVE_CLASS_GROUND &&
                unit_has_trait(other, TRAIT_WAIT_FOR_HIT) &&
                !unit_has_trait(other, TRAIT_NO_DEFEAT) &&
                other_info->health_total == 0) {
                found = 1;
            }
            break;
        case STRIKE_TEST_NEAR_WALLED:
            if (test->reach >= distance && other->family == UNIT_CHARACTER &&
                other->move_class_before == MOVE_CLASS_GROUND &&
                other_state->action != ACTION_SKIP_WALL_TEST &&
                other->move_subclass != MOVE_SUBCLASS_STRUCK &&
                unit_has_trait(other, TRAIT_WAIT_FOR_HIT) &&
                unit_sees_wall_behind(current_unit, other)) {
                found = 1;
            }
            break;
        case STRIKE_TEST_FAR_PLUS_Z: {
            Vector local;
            if (!(distance > range * 0.5F)) {
                break;
            }
            current_touch_local(&local, touch);
            AXIS_ANGLE(local.x, local.z);
            if (angle <= WAY_TEST_ANGLE_MOST) {
                found = 1;
            }
            break;
        }
        case STRIKE_TEST_FAR_MINUS_Z: {
            Vector local;
            if (!(distance > range * 0.5F)) {
                break;
            }
            current_touch_local(&local, touch);
            AXIS_ANGLE(-local.x, -local.z);
            if (angle <= WAY_TEST_ANGLE_MOST) {
                found = 1;
            }
            break;
        }
        case STRIKE_TEST_FAR_PLUS_X: {
            Vector local;
            if (!(distance > range * 0.5F)) {
                break;
            }
            current_touch_local(&local, touch);
            AXIS_ANGLE(-local.z, local.x);
            if (angle <= WAY_TEST_ANGLE_MOST) {
                found = 1;
            }
            break;
        }
        case STRIKE_TEST_FAR_MINUS_X: {
            Vector local;
            if (!(distance > range * 0.5F)) {
                break;
            }
            current_touch_local(&local, touch);
            AXIS_ANGLE(local.z, -local.x);
            if (angle <= WAY_TEST_ANGLE_MOST) {
                found = 1;
            }
            break;
        }
        case STRIKE_TEST_HALF_MINUS_Z:
            if (current_point_in_half(&touch->point.x, HALF_MINUS_Z)) {
                found = 1;
            }
            break;
        case STRIKE_TEST_HALF_PLUS_X:
            if (current_point_in_half(&touch->point.x, HALF_PLUS_X)) {
                found = 1;
            }
            break;
        case STRIKE_TEST_HALF_MINUS_X:
            if (current_point_in_half(&touch->point.x, HALF_MINUS_X)) {
                found = 1;
            }
            break;
        case STRIKE_TEST_FAR_HALF_PLUS_Z:
            if (!(distance > range * 0.5F)) {
                break;
            }
        case STRIKE_TEST_HALF_PLUS_Z:
            half = HALF_PLUS_Z;
            goto on_side;
        case STRIKE_TEST_FAR_HALF_MINUS_Z:
            if (!(distance > range * 0.5F)) {
                break;
            }
            half = HALF_MINUS_Z;
        on_side:
            if (current_point_in_half(&touch->point.x, half)) {
                found = 1;
            }
            break;
        case STRIKE_TEST_FAR_HALF_PLUS_X:
            if (!(distance > range * 0.5F)) {
                break;
            }
            if (current_point_in_half(&touch->point.x, HALF_PLUS_X)) {
                found = 1;
            }
            break;
        case STRIKE_TEST_FAR_HALF_MINUS_X:
            if (!(distance > range * 0.5F)) {
                break;
            }
            if (current_point_in_half(&touch->point.x, HALF_MINUS_X)) {
                found = 1;
            }
            break;
        case STRIKE_TEST_LEVEL_HALF_PLUS_X:
            if (other->family != UNIT_CHARACTER ||
                other->move_class_before != MOVE_CLASS_GROUND ||
                other_state->decision.snapshot.surface_tilt > ANGLE_TURN / 6) {
                break;
            }
            if (current_point_in_half(&touch->point.x, HALF_PLUS_X)) {
                found = 1;
            }
            break;
        case STRIKE_TEST_LEVEL_HALF_MINUS_X:
            if (other->family != UNIT_CHARACTER ||
                other->move_class_before != MOVE_CLASS_GROUND ||
                other_state->decision.snapshot.surface_tilt > ANGLE_TURN / 6) {
                break;
            }
            if (current_point_in_half(&touch->point.x, HALF_MINUS_X)) {
                found = 1;
            }
            break;
        case STRIKE_TEST_ANGLE_PLUS_Z: {
            Vector local;
            int within = test->angle;
            current_touch_local(&local, touch);
            AXIS_ANGLE(local.x, local.z);
            if (within >= angle) {
                found = 1;
            }
            break;
        }
        case STRIKE_TEST_ANGLE_MINUS_Z: {
            Vector local;
            int within = test->angle;
            current_touch_local(&local, touch);
            AXIS_ANGLE(-local.x, -local.z);
            if (within >= angle) {
                found = 1;
            }
            break;
        }
        case STRIKE_TEST_ANGLE_PLUS_X: {
            Vector local;
            int within = test->angle;
            current_touch_local(&local, touch);
            AXIS_ANGLE(-local.z, local.x);
            if (within >= angle) {
                found = 1;
            }
            break;
        }
        case STRIKE_TEST_ANGLE_MINUS_X: {
            Vector local;
            int within = test->angle;
            current_touch_local(&local, touch);
            AXIS_ANGLE(local.z, -local.x);
            if (within >= angle) {
                found = 1;
            }
            break;
        }
        case STRIKE_TEST_ANGLE_PLUS_Y: {
            Vector local;
            int within = test->angle;
            current_touch_local(&local, touch);
            AXIS_ANGLE(sqrt(local.z * local.z + local.x * local.x), local.y);
            if (within >= angle) {
                found = 1;
            }
            break;
        }
        case STRIKE_TEST_ANGLE_MINUS_Y: {
            Vector local;
            int within = test->angle;
            current_touch_local(&local, touch);
            AXIS_ANGLE(sqrt(local.z * local.z + local.x * local.x), -local.y);
            if (within >= angle) {
                found = 1;
            }
            break;
        }
        }
        if (found) {
            next = test->move;
            kind = test->touch & STRIKE_TOUCH_KIND;
            goto out;
        }
        test++;
    }
    next = move;
out:
    if (next != current_unit->move) {
        unsigned char request = current_unit->motion_request;
        unit_move_start(current_index, next);
        if (request != 0) {
            current_unit->motion_request = request;
        }
        touch->kind = kind;
    }
    if (touch->kind == TOUCH_KIND_ENDING) {
        touch->state = TOUCH_NONE;
    }
}

// allowed wall distances on either side of other
#define WALL_BEFORE 0.5F
#define WALL_BEYOND 1.5F

int unit_sees_wall_behind(Unit *unit, Unit *other)
{
    int result = 0;
    Vector point;
    Vector way;
    unit_class_point(&point.x, other, 0, MOVE_CLASS_ALOFT);
    vector_subtract(&way, &point, &unit->positions[0]);
    if (wall_probe(&point, &way, 0, -WALL_BEFORE, WALL_BEYOND,
                   ANGLE_TURN / 8)) {
        result = 1;
    }
    return result;
}

int wall_probe(const Vector *point, const Vector *direction, float *distance,
               float low, float high, int spread)
{
    int result = 0;
    Vector along;
    Vector start;
    Vector end;
    Vector normal;
    float met;
    unsigned short surface;
    vector_scale_along(&along, direction, &world_up, 0.0F);
    vector_set_length(&start, &along, low);
    vector_set_length(&end, &along, high);
    vector_add(&start, point, &start);
    vector_add(&end, point, &end);
    if (probe_segment(current_unit, &start.x, &end.x, 0, &normal, &met,
                      &surface) &&
        (surface & SURFACE_GROUP_KIND) != GROUP_KIND_PASSED_OVER) {
        int lean = (int)(atan2(sqrt(normal.z * normal.z + normal.x * normal.x),
                               normal.y) *
                         RADIANS_TO_ANGLE);
        if (lean > ANGLE_TURN / 6 && lean <= ANGLE_TURN / 3) {
            Vector flat;
            vector_scale_along(&flat, &normal, &world_up, 0.0F);
            // @hack type: the turn goes through a short cast. keeping the value
            // as int removes that step
            int turn =
                (short)(vector_angle_units(&along, &flat) - ANGLE_HALF_TURN);
            turn = ABS(turn);
            if (spread > turn) {
                if (distance) {
                    *distance = met + low;
                }
                result = 1;
            }
        }
    }
    return result;
}

int touch_candidates_gather(int kind)
{
    int count = touch_candidates_add_characters(0, kind);
    if (current_unit->kind == CHAR_RYU) {
        count = touch_candidates_add_objects(count);
        return touch_candidates_add_bullt_09(count, kind);
    }
    return count;
}

// RULE_KIND_PART_HEALTH word that excludes a part from targeting
#define HEALTH_WORD_NONE 0xff

int touch_candidates_add_characters(int count, int kind)
{
    int total = count;
    for (int i = 0; i < UNITS; i++) {
        int flags = 0;
        if (total >= TOUCH_CANDIDATES) {
            break;
        }
        if (current_index == i) {
            continue;
        }
        // @hack redundant: the loop bound already covers the range test in
        // character_in_range_signed. character_at(i) drops that repeat
        Unit *unit = character_in_range_signed(i);
        if (!unit) {
            continue;
        }
        CharacterInfo *info = &character_infos[unit->record];
        CharacterState *state = &character_states[unit->record];
        if (state->defeat || state->action == ACTION_INACTIVE ||
            info->side == SIDE_NEUTRAL || current_info->side == info->side) {
            continue;
        }
        if (current_state->hold.state && state->hold.state &&
            current_index == state->hold.partner) {
            continue;
        }
        if (TOUCH_KIND_IS_FACING(kind) &&
            current_unit->move_class == MOVE_CLASS_UNDERWATER &&
            unit->move_class != MOVE_CLASS_UNDERWATER) {
            continue;
        }
        if ((kind == TOUCH_KIND_NO_TURN_SYURI || kind == TOUCH_KIND_NO_TURN ||
             kind == TOUCH_KIND_NO_TURN_SKIP_REST) &&
            current_unit->move_class == MOVE_CLASS_AFLOAT &&
            unit->move_class == MOVE_CLASS_UNDERWATER) {
            continue;
        }
        int points =
            unit_mark_points(CONTACT_LIST_STRUCK, unit, TOUCH_UNIT_POINTS,
                             touch_unit_points, touch_unit_point_parts);
        if (!points) {
            continue;
        }
        if (unit_has_trait(unit, TRAIT_TOUCH_COSTLIER)) {
            flags |= CANDIDATE_COSTLIER;
        }
        if (unit->move_class == MOVE_CLASS_KEPT_ON_REST) {
            flags |= CANDIDATE_KEPT_ON_REST;
        }
        if (!info->health_total) {
            flags |= CANDIDATE_NO_HEALTH;
        }
        if (kind == TOUCH_KIND_NO_TURN_SYURI &&
            unit->move_subclass == MOVE_SUBCLASS_STRUCK &&
            state->blow.item_class == ITEM_SYURI &&
            state->blow.kind == STRIKE_KIND_SYURI_MARK) {
            flags |= CANDIDATE_SYURI_HIT;
        }
        if (current_unit->move_class == MOVE_CLASS_ALOFT &&
            unit->move_class == MOVE_CLASS_ALOFT) {
            flags |= CANDIDATE_BOTH_ALOFT;
        }
        if (unit_has_trait(unit, TRAIT_WAIT_FOR_HIT)) {
            if (MOVE_CLASS_KEPT_ON_REST == unit->move_class &&
                kind == TOUCH_KIND_NO_TURN_SKIP_REST) {
                continue;
            }
            if (MOVE_CLASS_KEPT_ON_REST == unit->move_class &&
                kind == TOUCH_KIND_NO_TURN_SYURI) {
                flags |= CANDIDATE_UNANSWERED;
            }
            if (kind == TOUCH_KIND_TURN_EXTENDED_FIRST ||
                kind == TOUCH_KIND_FACE_DOWN ||
                kind == TOUCH_KIND_FACE_BULLT_09 ||
                kind == TOUCH_KIND_NO_TURN_SYURI ||
                kind == TOUCH_KIND_NO_TURN ||
                kind == TOUCH_KIND_NO_TURN_SKIP_REST) {
                points = 1;
            }
        }
        for (int j = 0; j < points && TOUCH_CANDIDATES > total; j++) {
            // @hack spelling: point_is_number written out, not called
            if (touch_unit_points[j].x == touch_unit_points[j].x &&
                touch_unit_points[j].y == touch_unit_points[j].y &&
                touch_unit_points[j].z == touch_unit_points[j].z) {
                touch_candidate_units[total] = i;
                touch_candidate_marks[total] = j;
                touch_candidate_flags[total] = flags;
                vector_copy(&touch_candidates[total], &touch_unit_points[j]);
                Unit *root = unit_hang_root(i);
                if (root) {
                    unsigned short part = touch_unit_point_parts[j];
                    UnitRule *rule = unit_rule(
                        root,
                        UNIT_RULE_KEY(RULE_KIND_PART_HEALTH, UNIT_RULE_NOW),
                        part);
                    if (rule && rule->byte_b == HEALTH_WORD_NONE) {
                        continue;
                    }
                }
                total++;
            }
        }
    }
    return total;
}

// reject NaN in any spatial component
static inline bool point_is_number(const Vector *point)
{
    return point->x == point->x && point->y == point->y && point->z == point->z;
}

// @hack link: BOKUX_ITEM_CLASS is a separate macro rather than a use of
// ITEM_BOKUX. using the enumerator changes trail_blade_ribbon_queue
#define BOKUX_ITEM_CLASS 0xe1
#define ROD_GROUP_MIN_SLOT_VALUE 2

int touch_candidates_add_objects(int count)
{
    int total = count;
    CharacterState *state = current_state;
    if (!state->items.count) {
        return total;
    }
    int component = item_component(state->items.items[0]);
    // @hack spelling: check the slot component before testing 0xa
    if (component != 0 && component != 1 &&
        component != ITEM_COMPONENT_CHECK_BOKUX &&
        component != ITEM_COMPONENT_CHECK_SLOT && component != 0xa &&
        state->action != ACTION_ADVANCE_UNLESS_IN_REACH) {
        return total;
    }
    int item_class = item_class_id(state->items.items[0]);
    for (int i = 0; i < UNITS && total < TOUCH_CANDIDATES; i++) {
        if (units[i].family != UNIT_OBJECT) {
            continue;
        }
        switch (object_hit_mode(i)) {
        case TRANSITION_HIT_STRIKE:
            if (component == 0xc) {
                continue;
            }
            if (item_class == ITEM_SYURI) {
                continue;
            }
            break;
        case TRANSITION_HIT_ROD_GROUP:
            if (component == ITEM_COMPONENT_CHECK_BOKUX) {
                if (item_class != BOKUX_ITEM_CLASS) {
                    break;
                }
                continue;
            }
            if (component != ITEM_COMPONENT_CHECK_SLOT) {
                continue;
            }
            if (character_slot_value(current_unit, 0) <
                ROD_GROUP_MIN_SLOT_VALUE) {
                continue;
            }
            break;
        case TRANSITION_HIT_STRIKE_CLEAR_ARROWS:
            if (component == 0xc || component == 6 || component == 7) {
                continue;
            }
            if (item_class == ITEM_SYURI) {
                continue;
            }
            break;
        case TRANSITION_HIT_ROD_GROUP_OR_SHOT:
            if (component == ITEM_COMPONENT_CHECK_BOKUX) {
                if (item_class != BOKUX_ITEM_CLASS) {
                    break;
                }
                continue;
            }
            if ((component != ITEM_COMPONENT_CHECK_SLOT ||
                 character_slot_value(current_unit, 0) <
                     ROD_GROUP_MIN_SLOT_VALUE) &&
                item_class != ITEM_EX_SYURI) {
                continue;
            }
            break;
        default:
            continue;
        }
        int points = unit_mark_points(CONTACT_LIST_STRUCK, &units[i],
                                      TOUCH_UNIT_POINTS, touch_unit_points, 0);
        // @hack redundant: the loop already checks the point count
        if (points) {
            for (int j = 0; j < points; j++) {
                if (TOUCH_CANDIDATES <= total) {
                    break;
                }
                if (point_is_number(&touch_unit_points[j])) {
                    touch_candidate_units[total] = i;
                    touch_candidate_marks[total] = j;
                    touch_candidate_flags[total] = CANDIDATE_OBJECT;
                    if (object_is_touch_preferred(i)) {
                        touch_candidate_flags[total] =
                            CANDIDATE_OBJECT | CANDIDATE_PREFERRED;
                    }
                    vector_copy(&touch_candidates[total],
                                &touch_unit_points[j]);
                    total++;
                }
            }
        }
    }
    return total;
}

int touch_candidates_add_bullt_09(int count, int kind)
{
    int total = count;
    if (kind != TOUCH_KIND_BULLT_09 && kind != TOUCH_KIND_FACE_BULLT_09) {
        return count;
    }
    for (int i = 0; i < UNITS && total < TOUCH_CANDIDATES; i++) {
        if (units[i].family == UNIT_ITEM && units[i].kind == ITEM_BULLT_09) {
            int points =
                unit_mark_points(CONTACT_LIST_STRUCK, &units[i],
                                 TOUCH_UNIT_POINTS, touch_unit_points, 0);
            // @hack redundant: the loop already checks the point count
            if (points) {
                for (int j = 0; j < points && TOUCH_CANDIDATES > total; j++) {
                    if (point_is_number(&touch_unit_points[j])) {
                        touch_candidate_units[total] = i;
                        touch_candidate_marks[total] = j;
                        touch_candidate_flags[total] = CANDIDATE_BULLT_09;
                        vector_copy(&touch_candidates[total],
                                    &touch_unit_points[j]);
                        total++;
                    }
                }
            }
        }
    }
    return total;
}

int current_point_in_half(const float *point, int half)
{
    int result = 0;
    Vector local;
    floats3_subtract(&local.x, point, current_unit->position);
    point_transform_inline(&local.x, &local.x,
                           &current_state->body_space_inverse);
    switch (half) {
    case HALF_PLUS_Z:
        if (local.z >= 0.0F) {
            result = 1;
        }
        break;
    case HALF_MINUS_Z:
        if (local.z <= 0.0F) {
            result = 1;
        }
        break;
    case HALF_PLUS_X:
        if (local.x >= 0.0F) {
            result = 1;
        }
        break;
    case HALF_MINUS_X:
        if (local.x <= 0.0F) {
            result = 1;
        }
        break;
    }
    return result;
}
