#include <math.h>
#include "character/actions.h"
#include "character/current.h"
#include "character/decision_block.h"
#include "character/file.h"
#include "character/spaces.h"
#include "character/ground_fit.h"
#include "character/heading.h"
#include "character/hold.h"
#include "character/input.h"
#include "character/links.h"
#include "character/move.h"
#include "character/move_rules.h"
#include "character/query.h"
#include "character/reset.h"
#include "character/rule.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "character/surroundings.h"
#include "collision/column_rest.h"
#include "collision/mesh.h"
#include "collision/probe.h"
#include "contact/contact.h"
#include "item/table.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "system/compiler.h"
#include "unit/place.h"
#include "unit/unit.h"

// start support, wall and ground probes this far behind the sample point
#define PROBE_BEHIND 0.55F
// raise the ground probe along the support normal
#define GROUND_PROBE_RAISE 1.0F
// steepness threshold measured from vertical
#define LEVEL_TILT (ANGLE_TURN / 6)

// angle between v and world up
#define TILT_FROM_UP(v)                                                        \
    ((int)(atan2(length_xz((v).x, (v).z), (v).y) * RADIANS_TO_ANGLE))

void current_smoothed_travel_update(void);
void current_contact_normals_mark(void);
void current_edge_histories_shift(void);
void current_surface_find(void);
void current_probes_run(void);
int current_input_heading_in_range(const Matrix *matrix, int *heading);
void current_ground_probe(const float *offset);
void current_ahead_probe(const Matrix *matrix);
void current_above_probe(void);
void current_rest_points_keep(void);

static inline void edge_history_entry_clear(EdgeHistoryEntry *entry)
{
    entry->found = 0;
    entry->pushes_back = 0;
    entry->clear_above = 0;
    entry->brink_group_beyond = 0;
    vector_set(&entry->point, 0.0F, 0.0F, 0.0F, 0.0F);
}

#define HEADING_REACH (7 * ANGLE_TURN / 16)

// measure both angular distances from base. their sum must fit in HEADING_REACH
static inline int heading_within(int heading, int target, int base)
{
    int to_heading = (short)(heading - base);
    int to_target = (short)(target - base);
    int spread = ABS(to_target);
    int room = HEADING_REACH - spread;
    // @hack redundant: the two bounds on to_heading already exclude a negative
    // room
    if (room < 0) {
        return 0;
    }
    if (-room > to_heading) {
        return 0;
    }
    if (room < to_heading) {
        return 0;
    }
    return 1;
}

// copy the rule's three floats or zero the offset if the rule is absent
static inline void rule_offset(Vector *to, UnitRule *rule)
{
    if (rule) {
        vector_set_xyz(to, rule->float_a, rule->float_b, rule->float_c);
    } else {
        vector_set_xyz(to, 0.0F, 0.0F, 0.0F);
    }
}

// @hack link: inline a copy in current_probes_run instead of calling
// matrix_rotate_y_to_direction
static inline void matrix_rotate_y_to_direction_inline(Matrix *to,
                                                       const Matrix *matrix,
                                                       const Vector *direction)
{
    Vector axis;
    float angle;
    axis_rotation_to_direction(&axis, &angle, direction, AXIS_Y, matrix, 0);
    matrix_rotate_axis_radians_to(to, matrix, &axis, angle);
}

GroundFit ground_fit;
float ground_fit_spans[GROUND_FIT_SAMPLES];

void current_step_begin(void)
{
    Unit *unit = current_unit;
    vector_set(&unit->direction, 0.0F, 0.0F, 0.0F, 0.0F);
    unit_spaces_update(unit);
    CharacterState *state = current_state;
    state->part_shifted = 0;
    current_move_parts_set();
    current_smoothed_travel_update();
    state->contact_normals[2] = state->contact_normals[1];
    state->contact_normals[1] = state->contact_normals[0];
    state->contact_normals[0] = 0;
    current_contact_normals_mark();
    current_surface_find();
    current_edge_histories_shift();
    current_hold_target_choose();
    current_water_below_find();
    if (unit->motion_state == UNIT_MOTION_HELD) {
        // @bug arithmetic: this counter wraps instead of saturating like
        // count_step. after 65536 steps the hold duration reads zero
        state->motion_held_steps++;
    } else {
        state->motion_held_steps = 0;
    }
    state->items.count = 0;
    for (int i = 0; i < MOVE_ITEMS; i++) {
        state->items.items[i] = ITEM_NONE;
        state->items.numbers[i] = MOVE_ITEM_ANY_NUMBER;
    }
}

void current_step_reset(void)
{
    Unit *unit = current_unit;
    vector_set(&unit->direction, 0.0F, 0.0F, 0.0F, 0.0F);
    unit_spaces_update(unit);
    CharacterState *state = current_state;
    state->part_shifted = 0;
    current_move_parts_set();
    state->items.count = 0;
    for (int i = 0; i < MOVE_ITEMS; i++) {
        state->items.items[i] = ITEM_NONE;
        state->items.numbers[i] = MOVE_ITEM_ANY_NUMBER;
    }
    state->stick.heading = 0;
    state->stick.push_heading = 0;
    state->stick.length = 0;
    state->stick.band = STICK_REST;
}

void current_move_parts_set(void)
{
    Unit *unit = current_unit;
    unsigned char move_part;
    UnitRule *rule =
        unit_rule(unit, UNIT_RULE_KEY(RULE_KIND_MOVE_PART, UNIT_RULE_NOW));
    if (rule) {
        move_part = rule->byte_a;
    } else {
        unsigned short number = unit->move;
        Move *move = unit_move(unit, number);
        if (!move) {
            move_part = MOVE_PART_NONE;
        } else {
            move_part = move->part;
        }
    }
    CharacterState *state = current_state;
    state->move_part = move_part;
    unsigned char part = 0;
    rule = unit_rule_first(unit, RULE_KIND_PART);
    if (rule) {
        part = rule->byte_a;
        if (part == MOVE_PART_NONE) {
            part = 0;
        }
    }
    state->rule_part = part;
    vector_copy3(&state->rule_part_point,
                 (const Vector *)&unit->matrices[UNIT_OWN_MATRICES + part]._41);
}

void current_smoothed_travel_update(void)
{
    Vector sum;
    vector_scale(&sum, &current_state->smoothed_travel, 3.0F);
    Unit *unit = current_unit;
    sum.x += unit->velocity_before[0];
    sum.y += unit->velocity_before[1];
    sum.z += unit->velocity_before[2];
    vector_scale(&current_state->smoothed_travel, &sum, 0.25F);
}

void current_contact_normals_mark(void)
{
    CharacterState *state = current_state;
    for (int i = 0; i < CONTACT_POINTS; i++) {
        if (!current_unit->contacts[0].points[i].used) {
            continue;
        }
        int tilt = TILT_FROM_UP(current_unit->contacts[0].points[i].normal);
        // @hack redundant: tilt is already nonnegative
        tilt = ABS(tilt);
        if (tilt <= LEVEL_TILT) {
            state->contact_normals[0] |= NORMAL_UP;
        } else if (tilt <= ANGLE_TURN / 3) {
            state->contact_normals[0] |= NORMAL_LEVEL;
            Vector local;
            point_transform_inline(
                &local.x, &current_unit->contacts[0].points[i].normal.x,
                &state->body_space_inverse);
            float minus_x = -local.x;
            // @hack redundant: narrow the angle to short before taking its
            // magnitude instead of casting directly to int
            int turn = (short)(atan2(minus_x, -local.z) * RADIANS_TO_ANGLE);
            turn = ABS(turn);
            if (turn < ANGLE_TURN / 8) {
                state->contact_normals[0] |= NORMAL_MINUS_Z;
            } else if (turn < 3 * ANGLE_TURN / 8) {
                if (minus_x >= 0.0F) {
                    state->contact_normals[0] |= NORMAL_MINUS_X;
                } else {
                    state->contact_normals[0] |= NORMAL_PLUS_X;
                }
            } else {
                state->contact_normals[0] |= NORMAL_PLUS_Z;
            }
        } else {
            state->contact_normals[0] |= NORMAL_DOWN;
        }
    }
}

void current_edge_histories_shift(void)
{
    CharacterState *state = current_state;
    state->ledges[2] = state->ledges[1];
    state->brinks[2] = state->brinks[1];
    state->ledges[1] = state->ledges[0];
    state->brinks[1] = state->brinks[0];
    edge_history_entry_clear(&state->ledges[0]);
    edge_history_entry_clear(&state->brinks[0]);
}

// start a wall search only above this squared horizontal smoothed_travel
#define STILL_TRAVEL_SQUARE 0.0001F
#define WALL_AHEAD 3.0F // distance along the direction of travel

// find support for the collision column and run the ground, forward and
// overhead probes. grounded classes test the column at the unit's position.
// other classes test below rule_part and can fall back to a wall ahead.
// RULE_KIND_SURFACE_REACH sets the floor and wall search distances
void current_surface_find(void)
{
    struct {
        Vector point, offset;
    } pair_a;
    struct {
        ColumnRest rest;
        Vector against;
    } pair_b;
    struct {
        Vector segment_b, rest_normal;
    } pair_c;
    Unit *unit = current_unit;
    int found = 0;
    int looks_for_wall = 0;
    if (unit_has_trait(unit, TRAIT_NO_REST)) {
        return;
    }
    CharacterState *state = current_state;
    if (state->action == ACTION_INACTIVE || state->hang.hung) {
        return;
    }
    Surroundings *surroundings = &state->surroundings;
    surroundings_reset(surroundings);
    state->wall_met = 0;
    state->wall_unit = UNIT_NONE;
    vector_set(&state->wall_normal, 0.0F, 1.0F, 0.0F, 0.0F);
    unsigned char move_class =
        state->move_restart ? unit->move_class : unit->move_class_before;
    Vector up;
    if (move_class != MOVE_CLASS_GROUND &&
        move_class != MOVE_CLASS_KEPT_ON_REST) {
        vector_copy3(&up, &world_up);
        // @hack spelling: reuse pair_a.offset instead of declaring a new vector
        // for horizontal displacement
        pair_a.offset.x = state->smoothed_travel.x;
        pair_a.offset.z = state->smoothed_travel.z;
        pair_a.offset.y = 0.0F;
        // NaN also starts a wall search
        if (!(vector_length_squared(&pair_a.offset) <= STILL_TRAVEL_SQUARE)) {
            vector_set_length(&pair_b.against, &pair_a.offset, -1.0F);
            looks_for_wall = 1;
        }
    } else {
        vector_copy3(&up, &state->heading_up);
        if (!ACTION_COLUMN_ALONG_HEADING_UP(state->action) &&
            TILT_FROM_UP(state->heading_up) > LEVEL_TILT) {
            vector_copy3(&up, &world_up);
        }
    }

    float depth, reach;
    int wall_met = 0;
    if (!unit_rule_surface_reach(&depth, &reach, unit)) {
        depth = 0.0F;
        reach = 0.0F;
    }
    // @hack redundant: compiler barrier before adjusting the search distances
    _WriteBarrier();
    // zero disables the corresponding search. subtract from depth the next
    // vertical smoothed_travel, extrapolated from the snapshot's and the
    // current one. extend reach by the current one's horizontal length
    if (0.0F != depth) {
        depth -= state->smoothed_travel.y * 2.0F -
                 state->decision.snapshot.smoothed_travel.y;
    }
    if (0.0F != reach) {
        float z = state->smoothed_travel.z;
        float x = state->smoothed_travel.x;
        float xx = x * x;
        float zz = z * z;
        reach += sqrt(xx + zz);
    }

    const Vector *base;
    int hit;
    Vector step, segment_a;
    // @hack spelling: keep the single-pass loop and the jump past the wall
    // search instead of testing found afterward
    // @hack redundant: reload current_unit throughout the search instead of
    // using the cached unit
    do {
        if (0.0F != depth) {
            if (move_class != MOVE_CLASS_GROUND &&
                move_class != MOVE_CLASS_KEPT_ON_REST) {
                Vector *part = &unit->points[state->rule_part];
                base = part;
                vector_set_length(&step, &up, PROBE_BEHIND);
                vector_add(&segment_a, part, &step);
                vector_set_length(&step, &up, -depth);
                vector_add(&pair_c.segment_b, part, &step);
                // place the column at the first hit below the part or at the
                // end of the probe
                if (!probe_segment(unit, &segment_a.x, &pair_c.segment_b.x,
                                   &pair_a.point, 0, 0, 0)) {
                    vector_add(&pair_a.point, part, &step);
                }
            } else {
                unit = current_unit;
                if (unit_state_offset(&pair_a.offset.x, unit, STATE_BEFORE)) {
                    vector_add(&pair_a.offset, &unit->positions[0],
                               &pair_a.offset);
                    vector_copy3(&pair_a.point, &pair_a.offset);
                    base = &pair_a.offset;
                } else {
                    base = &current_unit->positions[0];
                    vector_copy3(&pair_a.point, base);
                }
            }
            hit = column_rest_turned(&pair_b.rest, &pair_c.rest_normal,
                                     current_unit, &pair_a.point.x, &up);
            if (!hit) {
                break;
            }
            Vector apart;
            vector_subtract(&apart, &pair_b.rest.position, base);
            if (!(vector_length(&apart) <= depth)) {
                break;
            }
            found = 1;
            goto selected;
        }
    } while (0);

    // a wall must support the column turned against travel. its normal must
    // tilt more than 60 degrees from vertical. measure reach along that normal.
    // ACTION_AIR_FACE_CONE_WALL_AHEAD also requires the normal to oppose travel
    // within 60 degrees
    if (looks_for_wall && 0.0F != reach) {
        unit = current_unit;
        Vector *part = &unit->points[state->rule_part];
        vector_set_length(&step, &pair_b.against, PROBE_BEHIND);
        vector_add(&pair_c.segment_b, part, &step);
        vector_set_length(&step, &pair_b.against, -WALL_AHEAD);
        vector_add(&segment_a, part, &step);
        if (!probe_segment(unit, &pair_c.segment_b.x, &segment_a.x,
                           &pair_a.point, 0, 0, 0)) {
            vector_add(&pair_a.point, part, &step);
        }
        hit =
            column_rest_turned(&pair_b.rest, &pair_c.rest_normal, current_unit,
                               &pair_a.point.x, &pair_b.against);
        // @hack redundant: narrow the angle to short and take its magnitude
        // instead of comparing vector_angle_units directly
        int angle;
        if (hit &&
            (state->action != ACTION_AIR_FACE_CONE_WALL_AHEAD ||
             ((angle = (short)vector_angle_units(&pair_b.against,
                                                 &pair_b.rest.normal)) > 0
                  ? angle
                  : -angle) <= ANGLE_TURN / 6) &&
            TILT_FROM_UP(pair_b.rest.normal) > LEVEL_TILT) {
            // @hack spelling: reuse pair_c.segment_b for the offset from the
            // face
            vector_subtract(&pair_c.segment_b, &pair_b.rest.position, part);
            if (-vector_dot(&pair_c.segment_b, &pair_b.rest.normal) <= reach) {
                wall_met = 1;
                found = 1;
            }
        }
    }
selected:
    if (found) {
        surroundings->found = 1;
        surroundings->rest_unit =
            hit == PROBE_STAGE ? UNIT_NONE : PROBE_OBJECT_INDEX(hit);
        surroundings->rest_part = pair_b.rest.part;
        surroundings->rest_face = pair_b.rest.surface;
        vector_copy3(&surroundings->normal, &pair_b.rest.normal);
        vector_copy3(&surroundings->rest_point, &pair_b.rest.position);
        vector_copy3(&surroundings->rest_normal, &pair_c.rest_normal);
        current_rest_points_keep();
        if (wall_met) {
            state->wall_met = 1;
            state->wall_unit =
                hit == PROBE_STAGE ? UNIT_NONE : PROBE_OBJECT_INDEX(hit);
            vector_copy3(&state->wall_normal, &pair_c.rest_normal);
            vector_copy3(&state->decision.wall_normal, &pair_c.rest_normal);
        }
    }
    if (move_class != MOVE_CLASS_GROUND &&
        move_class != MOVE_CLASS_KEPT_ON_REST) {
        vector_copy3(&state->decision.last_travel, &state->smoothed_travel);
        vector_copy3(&state->decision.last_across,
                     (const Vector *)&state->body_space._11);
    }
    if (found) {
        current_probes_run();
    } else {
        surroundings->tilt = 0;
        surroundings->heading = 0;
        current_ground_probe(0);
        current_ahead_probe(0);
        current_above_probe();
    }
    unit = current_unit;
    for (int i = 0; i < CONTACT_POINTS; i++) {
        const ContactPoint *point = &unit->contacts[0].points[i];
        if (point->used &&
            (point->surface & SURFACE_GROUP_KIND) == GROUP_KIND_PASSED_OVER) {
            surroundings->on_passed_over = 1;
            break;
        }
    }
    if (move_class != MOVE_CLASS_GROUND &&
        move_class != MOVE_CLASS_KEPT_ON_REST) {
        Vector displacement;
        // @hack spelling: reuse move_class for last step's class
        move_class = unit->move_class_before;
        if (move_class == MOVE_CLASS_GROUND) {
            displacement.x = displacement.z = displacement.y = 0.0F;
        } else {
            Vector first, second;
            rule_offset(&first,
                        unit_rule_for_class(unit, RULE_KIND_CLASS_OFFSET,
                                            MOVE_CLASS_GROUND));
            rule_offset(&second, unit_rule_for_class(
                                     unit, RULE_KIND_CLASS_OFFSET, move_class));
            vector_subtract(&displacement, &first, &second);
        }
        Vector base_position;
        vector_subtract(&base_position, &state->decision.snapshot.unit_point,
                        &displacement);
        if (base_position.y > state->decision.highest_point.y) {
            vector_copy3(&state->decision.highest_point, &base_position);
        }
    } else {
        vector_copy3(&state->decision.highest_point,
                     &state->decision.snapshot.unit_point);
    }
}

void current_rest_find(void)
{
    if (current_state->surroundings.found) {
        return;
    }
    Unit *unit = current_unit;
    if (unit->move_class != MOVE_CLASS_GROUND &&
        unit->move_class != MOVE_CLASS_KEPT_ON_REST) {
        return;
    }
    if (unit_has_trait(unit, TRAIT_NO_REST)) {
        return;
    }
    if (current_state->action == ACTION_INACTIVE) {
        return;
    }
    if (current_state->hang.hung) {
        return;
    }
    unsigned char part;
    Vector point;
    Vector normal;
    unsigned short surface;
    int rest = unit_column_rest(unit, &part, &point, &normal, &surface);
    if (!rest) {
        return;
    }
    current_state->surroundings.found = 1;
    current_state->surroundings.rest_unit =
        rest == PROBE_STAGE ? UNIT_NONE : PROBE_OBJECT_INDEX(rest);
    current_state->surroundings.rest_part = part;
    current_state->surroundings.rest_face = surface;
    vector_copy3(&current_state->surroundings.normal, &normal);
    vector_copy3(&current_state->surroundings.rest_point, &point);
    vector_copy3(&current_state->surroundings.rest_normal, &normal);
    current_rest_points_keep();
    current_probes_run();
}

// TRAIT_GROUND_FROM_REST treats the supporting face as level ground at zero
// height. probe below a steep face only after a steep step or when first
// landing
void current_probes_run(void)
{
    Matrix turned;
    Vector up;
    CharacterState *state = current_state;
    state->surroundings.tilt = TILT_FROM_UP(state->surroundings.normal);
    Vector *normal = &state->surroundings.normal;
    matrix_rotate_y_to_direction_inline(&turned, &state->body_space, normal);
    matrix_push(&turned);
    matrix_invert_rigid();
    matrix_transform_direction(&matrix_current, &up.x, &world_up.x);
    matrix_pop(1);
    state->surroundings.heading =
        (int)(atan2(up.x, up.z) * RADIANS_TO_ANGLE) & (ANGLE_TURN - 1);
    Unit *unit = current_unit;
    if (unit_has_trait(unit, TRAIT_GROUND_FROM_REST)) {
        int heading;
        state->surroundings.heading_in_range =
            current_input_heading_in_range(&turned, &heading);
        state->surroundings.heading_limit = heading;
        if (state->surroundings.tilt > LEVEL_TILT &&
            ((unit->move_class_before != MOVE_CLASS_GROUND &&
              unit->move_class_before != MOVE_CLASS_KEPT_ON_REST) ||
             state->decision.snapshot.surface_tilt > LEVEL_TILT)) {
            state->surroundings.ground_probed = 1;
            Vector offset;
            vector_set_length(&offset, normal, GROUND_PROBE_RAISE);
            current_ground_probe(&offset.x);
        } else {
            // @hack spelling: set ground_probed in both branches. write
            // ground_height before ground_face, reversing the order of the
            // level ground fields
            state->surroundings.level_ground_face =
                state->surroundings.rest_face;
            state->surroundings.ground_probed = 1;
            state->surroundings.level_ground_height = 0.0F;
            vector_copy3(&state->surroundings.level_ground_normal, normal);
            state->surroundings.ground_height = 0.0F;
            state->surroundings.ground_face = state->surroundings.rest_face;
            vector_copy3(&state->surroundings.ground_normal, normal);
        }
    }
    current_ahead_probe(&turned);
    current_above_probe();
}

// write the requested input heading in matrix space. both upright headings must
// pass heading_within against that heading and the uphill heading
int current_input_heading_in_range(const Matrix *matrix, int *heading)
{
    int other;
    int upright = current_upright_headings(&other);
    CharacterState *state = current_state;
    int asked;
    if (!state->input_on) {
        asked = 0;
    } else if (state->pad < PAD_PORTS) {
        asked = current_stick_heading(matrix, VIEW_MODE_TILTED);
    } else {
        asked = current_stand_in_heading(matrix);
    }
    *heading = asked;
    return heading_within(asked, state->surroundings.heading, upright) &&
           heading_within(asked, state->surroundings.heading, other);
}

// probe below the character with an optional position offset. record a level
// ground hit only within 60 degrees of vertical. a miss or missing
// TRAIT_GROUND_PROBE sets both heights to PROBE_NOTHING without changing the
// faces or normals
void current_ground_probe(const float *offset)
{
    Unit *unit = current_unit;
    current_state->surroundings.level_ground_height = PROBE_NOTHING;
    current_state->surroundings.ground_height = PROBE_NOTHING;
    if (!unit_has_trait(unit, TRAIT_GROUND_PROBE)) {
        return;
    }
    Vector at;
    vector_copy3(&at, &unit->positions[0]);
    if (offset) {
        at.x += offset[0];
        at.y += offset[1];
        at.z += offset[2];
    }
    Vector from;
    Vector to;
    vector_copy3(&from, &at);
    from.y += PROBE_BEHIND;
    vector_copy3(&to, &at);
    to.y -= PROBE_NOTHING;
    Vector point;
    Vector normal;
    unsigned short surface;
    if (!probe_segment(unit, &from.x, &to.x, &point, &normal, 0, &surface)) {
        return;
    }
    if (TILT_FROM_UP(normal) <= LEVEL_TILT) {
        current_state->surroundings.level_ground_height = at.y - point.y;
        current_state->surroundings.level_ground_face = surface;
        vector_copy3(&current_state->surroundings.level_ground_normal, &normal);
    }
    current_state->surroundings.ground_height = at.y - point.y;
    current_state->surroundings.ground_face = surface;
    vector_copy3(&current_state->surroundings.ground_normal, &normal);
}

// start the forward probe this far back
#define AHEAD_BEHIND 0.5F
// raise the probe for grounded and floating characters
#define AHEAD_RAISE 0.6F

// TRAIT_AHEAD_PROBE tests along the z axis of matrix. null uses body space
void current_ahead_probe(const Matrix *matrix)
{
    current_state->surroundings.ahead_distance = PROBE_NOTHING;
    current_state->surroundings.ahead_face = 0;
    vector_set(&current_state->surroundings.ahead_normal, 0.0F, 1.0F, 0.0F,
               0.0F);
    Unit *unit = current_unit;
    if (!unit_has_trait(unit, TRAIT_AHEAD_PROBE)) {
        return;
    }
    if (!matrix) {
        matrix = &current_state->body_space;
    }
    Vector at;
    unsigned char move_class = unit->move_class;
    if (move_class == MOVE_CLASS_GROUND ||
        move_class == MOVE_CLASS_KEPT_ON_REST ||
        move_class == MOVE_CLASS_AFLOAT) {
        Vector raise = {0.0F, AHEAD_RAISE, 0.0F, 0.0F};
        unit_class_point(&at.x, unit, &raise.x, move_class);
    } else if (move_class != MOVE_CLASS_UNDERWATER) {
        unit_class_point(&at.x, unit, 0, MOVE_CLASS_ALOFT);
    } else {
        // @hack redundant: read unit->move_class instead of the local copy
        unit_class_point(&at.x, unit, 0, unit->move_class);
    }
    Vector from;
    vector_scale(&from, (const Vector *)&matrix->_31, -AHEAD_BEHIND);
    vector_add(&from, &from, &at);
    Vector to;
    vector_scale(&to, (const Vector *)&matrix->_31, PROBE_NOTHING);
    vector_add(&to, &to, &at);
    Vector point;
    Vector normal;
    float distance;
    unsigned short surface;
    if (!probe_segment(unit, &from.x, &to.x, &point, &normal, &distance,
                       &surface)) {
        return;
    }
    if ((surface & SURFACE_GROUP_KIND) == GROUP_KIND_PASSED_OVER) {
        return;
    }
    current_state->surroundings.ahead_distance = distance - AHEAD_BEHIND;
    current_state->surroundings.ahead_face = surface;
    vector_copy3(&current_state->surroundings.ahead_normal, &normal);
}

// start the overhead probe this far below the sample point
#define ABOVE_BELOW 0.5F
#define ABOVE_SHORT_REACH 2.0F // ceiling range for TRAIT_HEADROOM_SHORT

// measure clearance above the airborne origin for pushes, stick thrusts and
// hold approaches. TRAIT_HEADROOM_SHORT restricts this to MOVE_CLASS_GROUND
void current_above_probe(void)
{
    Unit *unit = current_unit;
    CharacterState *state = current_state;
    state->surroundings.headroom = PROBE_NOTHING;
    if (!unit_has_trait(unit, TRAIT_HEADROOM) &&
        !unit_has_trait(unit, TRAIT_HEADROOM_SHORT)) {
        return;
    }
    if (unit_has_trait(unit, TRAIT_HEADROOM_SHORT) &&
        unit->move_class != MOVE_CLASS_GROUND) {
        return;
    }
    if (state->action != ACTION_FOLLOW_PUSH &&
        state->action != ACTION_AIR_STICK_THRUST &&
        state->action != ACTION_HOLD_APPROACH) {
        return;
    }
    Vector at;
    unit_class_point(&at.x, unit, 0, MOVE_CLASS_ALOFT);
    Vector to;
    Vector from;
    vector_copy3(&from, &at);
    vector_copy3(&to, &at);
    from.y -= ABOVE_BELOW;
    if (unit_has_trait(unit, TRAIT_HEADROOM_SHORT)) {
        to.y += ABOVE_SHORT_REACH;
    } else {
        to.y += PROBE_NOTHING;
    }
    Vector point;
    if (!probe_segment(unit, &from.x, &to.x, &point, 0, 0, 0)) {
        return;
    }
    // @hack spelling: expand vector_distance_inline here
    Vector apart;
    vector_subtract(&apart, &point, &at);
    state->surroundings.headroom = sqrt(vector_dot_inline(&apart, &apart));
}

void current_rest_points_keep(void)
{
    CharacterState *state = current_state;
    if (!state->surroundings.found) {
        return;
    }
    vector_copy3(&state->decision.rest_point, &state->surroundings.rest_point);
    vector_copy3(&state->decision.rest_normal,
                 &state->surroundings.rest_normal);
    if (state->contact_normals[0] & (NORMAL_DOWN | NORMAL_LEVEL)) {
        return;
    }
    if (unit_can_act(current_unit)) {
        vector_copy3(&state->decision.standing_point,
                     &state->surroundings.rest_point);
    }
}
