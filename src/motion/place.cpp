#include <math.h>
#include "character/info.h"
#include "character/query.h"
#include "character/state.h"
#include "collision/probe.h"
#include "file/pack.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "motion/motion.h"
#include "motion/pose.h"
#include "motion/turn.h"
#include "unit/part.h"
#include "unit/unit.h"

// part indices for both bones and the limb end
struct LimbParts {
    int upper;
    int end;
    int unk_8; // nothing reads it
    int lower;
};
// the turn from each bone to its part, in units of angle. limbs 0 and 1 turn
// about y by upper and lower alone. limbs 2 and 3 turn about z by upper_z and
// lower_z, then about x by upper and lower
struct LimbTurns {
    int upper;
    int upper_z;
    int lower;
    int lower_z;
};

float motion_limbs_ground(void);
void motion_limbs_bend(void);
void motion_turn_aim(int index, int part, Angles *angles);
void motion_part_place_angles(char part);
void motion_part_place_marked(char part);

static inline void bend_axis_direction(Vector *to, int tilt, int turn)
{
    float tilt_radians = ANGLE_RADIANS(tilt);
    to->y = sinf(tilt_radians);
    to->w = cosf(tilt_radians);
    float turn_radians = ANGLE_RADIANS(turn);
    to->x = sinf(turn_radians);
    to->z = cosf(turn_radians);
    to->x = to->w * to->x;
    to->z = to->z * to->w;
    to->y = -to->y;
}

// use the law of cosines to find the angle between a bone and the line joining
// the limb endpoints
static inline int bone_bend(const MotionLimb *limb, float length,
                            float length_squared, float other_squared)
{
    float cosine = (limb->reach_squared + length_squared - other_squared) /
                   (length * limb->reach * 2.0F);
    if (cosine >= 1.0F) {
        return 0;
    }
    if (cosine <= -1.0F) {
        return ANGLE_HALF_TURN;
    }
    return (int)(acos(cosine) * RADIANS_TO_ANGLE);
}

static inline void matrix_position(Vector *to, const Matrix *matrix)
{
    vector_set_xyz(to, matrix->m[12], matrix->m[13], matrix->m[14]);
}

// turn a row of matrix_current toward another by angle. row and other are
// MATRIX_ROW_ values
//
// @hack link: __forceinline rather than inline holds the code of
// motion_part_place_angles and motion_part_place_marked in place
static __forceinline void current_rotate_rows(int row, int other, int angle)
{
    float s, c;
    float radians = ANGLE_RADIANS(angle);
    sin_cos_single(radians, &s, &c);
    float x = matrix_current.m[row];
    float y = matrix_current.m[row + 1];
    float z = matrix_current.m[row + 2];
    matrix_current.m[row] = matrix_current.m[other] * s + x * c;
    matrix_current.m[row + 1] = matrix_current.m[other + 1] * s + y * c;
    matrix_current.m[row + 2] = matrix_current.m[other + 2] * s + z * c;
    matrix_current.m[other] = turned_back(x, matrix_current.m[other], s, c);
    matrix_current.m[other + 1] =
        turned_back(y, matrix_current.m[other + 1], s, c);
    matrix_current.m[other + 2] =
        turned_back(z, matrix_current.m[other + 2], s, c);
}

// current_rotate_rows for the last turn of motion_part_place_marked
//
// @hack link: __forceinline rather than inline holds the code of
// motion_part_place_marked in place
static __forceinline void current_rotate_scaled(int row, int other, int angle)
{
    float s, c;
    float radians = ANGLE_RADIANS(angle);
    sin_cos_single(radians, &s, &c);
    float x = matrix_current.m[row];
    float y = matrix_current.m[row + 1];
    float z = matrix_current.m[row + 2];
    matrix_current.m[row] = matrix_current.m[other] * s + x * c;
    matrix_current.m[row + 1] = matrix_current.m[other + 1] * s + y * c;
    matrix_current.m[row + 2] = matrix_current.m[other + 2] * s + z * c;
    float negative = -s;
    float scaled = matrix_current.m[other] * c;
    matrix_current.m[other] = negative * x + scaled;
    scaled = matrix_current.m[other + 1] * c;
    matrix_current.m[other + 1] = negative * y + scaled;
    scaled = matrix_current.m[other + 2] * c;
    matrix_current.m[other + 2] = negative * z + scaled;
}

static inline void matrix_translate_xyz_y_first(float x, float y, float z)
{
    matrix_current.m[12] = (matrix_current.m[4] * y + matrix_current.m[8] * z) +
                           matrix_current.m[0] * x + matrix_current.m[12];
    matrix_current.m[13] = (matrix_current.m[5] * y + matrix_current.m[9] * z) +
                           matrix_current.m[1] * x + matrix_current.m[13];
    matrix_current.m[14] =
        (matrix_current.m[6] * y + matrix_current.m[10] * z) +
        matrix_current.m[2] * x + matrix_current.m[14];
}

LimbParts limb_parts[MOTION_LIMBS] = {
#include "motion/place/limb_parts.inc"
};

LimbTurns limb_turns[MOTION_LIMBS] = {
#include "motion/place/limb_turns.inc"
};

Matrix motion_scratch_matrix;

Motion motions[MOTIONS];

void motion_place_limbs(void)
{
    Motion *motion = motion_current;
    Angles *angles = motion->current->angles;
    Unit *unit = motion_current_unit;
    Matrix *matrices = &unit->matrices[UNIT_OWN_MATRICES];
    matrix_copy_inline(&matrix_current, &matrix_base);
    float lift = motion_limbs_ground();
    float carried = 0.0F;
    if (unit->family != UNIT_CHARACTER && unit->carrier != UNIT_NONE) {
        carried = motions[unit->carrier].rise;
    }
    motion->rise = carried + lift;
    Vector *root = &motion->current->root;
    Vector position;
    position.x = root->x;
    position.y = root->y + motion->rise;
    position.z = root->z;
    matrix_translate(&position.x);
    matrix_rotate_z(angles[MOTION_LIMBS_ROOT].z);
    matrix_rotate_y(angles[MOTION_LIMBS_ROOT].y);
    matrix_rotate_x(angles[MOTION_LIMBS_ROOT].x);
    matrix_copy_inline(&matrices[MOTION_LIMBS_ROOT], &matrix_current);
    matrix_translate(model_mesh(unit->model, 0)->offset);
    matrix_rotate_z(angles[0].z);
    matrix_rotate_y(angles[0].y);
    matrix_rotate_x(angles[0].x);
    matrix_copy_inline(&matrices[0], &matrix_current);
    matrix_translate(model_mesh(unit->model, 1)->offset);
    if (motion->turns[0].part == 1) {
        motion_turn_aim(0, 1, angles);
    }
    matrix_rotate_z(angles[1].z);
    matrix_rotate_y(angles[1].y);
    matrix_rotate_x(angles[1].x);
    matrix_copy_inline(&matrices[1], &matrix_current);
    MotionLimb *limb = motion->limbs;
    const float *offset;
    matrix_copy_inline(&matrix_current, &matrices[0]);
    offset = model_mesh(unit->model, MOTION_LIMB_0_UPPER)->offset;
    point_transform_inline(&limb->start.x, offset, &matrix_current);
    limb++;
    offset = model_mesh(unit->model, MOTION_LIMB_1_UPPER)->offset;
    point_transform_inline(&limb->start.x, offset, &matrix_current);
    limb++;
    matrix_copy_inline(&matrix_current, &matrices[MOTION_LIMBS_ROOT]);
    offset = model_mesh(unit->model, MOTION_LIMB_2_UPPER)->offset;
    point_transform_inline(&limb->start.x, offset, &matrix_current);
    limb++;
    offset = model_mesh(unit->model, MOTION_LIMB_3_UPPER)->offset;
    point_transform_inline(&limb->start.x, offset, &matrix_current);
    motion_limbs_bend();
}

#define GROUND_REACH 1.0F // of a ground probe, above and below its centre
// smoothing weights for the previous and target heights
#define RISE_LAST_SHARE 0.9F
#define RISE_AIM_SHARE 0.1F

#ifdef NGB_ARM64
// globals of character/step.cpp. on the Xbox they follow motions
extern Vector step_part_motion;
extern float step_point_after_rules[];
extern unsigned short edge_push_faces[];

// the end y and rise that motion_limbs_ground corrects for limbs 2 and 3
struct GroundFields {
    float *end_y_2;
    float *end_y_3;
    float *rise_2;
    float *rise_3;
};

// unless limbs is rewound these fields lie past the motion. a pointer makes
// each track wider here, so name what the same offsets hold on the Xbox.
// limbs[0] and limbs[1] reach turns, which have the same layout on both
static inline GroundFields ground_fields(Motion *motion, MotionLimb *limbs)
{
    if (limbs == motion->limbs) {
        return {&limbs[2].end.y, &limbs[3].end.y, &limbs[2].rise,
                &limbs[3].rise};
    }
    if (motion == &motions[MOTIONS - 1]) {
        return {&step_part_motion.y, (float *)&edge_push_faces[10],
                &step_point_after_rules[0], (float *)&edge_push_faces[48]};
    }
    // each cast joins two shorts, state and start or end and duration
    Motion *next = motion + 1;
    return {&next->positions[0][0].value, (float *)&next->positions[1][2].state,
            (float *)&next->positions[1][0].end,
            &next->positions[2][1].quadratic};
}

#define GROUND_END_Y(limb) (*fields.end_y_##limb)
#define GROUND_RISE(limb) (*fields.rise_##limb)
#else
#define GROUND_END_Y(limb) limbs[limb].end.y
#define GROUND_RISE(limb) limbs[limb].rise
#endif

// set each limb's end and bend axis from the pose. with ground_limbs, also ease
// the ends of limbs 2 and 3 toward the ground and lower those of limbs 0 and 1
// by the larger downward correction. return that correction, 0 or negative, for
// the root
float motion_limbs_ground(void)
{
    float lift = 0.0F;
    Motion *motion = motion_current;
    MotionLimb *first = motion->limbs;
    MotionLimb *limbs = first;
    Vector axis;
    Vector *point = &axis;
    for (int i = 0; i < MOTION_LIMBS; limbs++, i++) {
        matrix_transform_point_from_to(
            &matrix_current, &motion->current->ends[i].x, &limbs->end.x);
        bend_axis_direction(&axis, motion->current->bend_axes[i].tilt,
                            motion->current->bend_axes[i].turn);
        matrix_transform_direction(&matrix_current, &limbs->bend_axis.x,
                                   &axis.x);
    }
    if (motion->ground_limbs) {
        // the ground under limbs 2 and 3, as a height above the ground under
        // the unit's origin. 0 where the probe misses
        float aim_2;
        float aim_3;
        if (unit_can_act(motion_current_unit)) {
            unsigned short index = motion_current_index;
            Vector normal;
            float height;
            Vector centre;
            centre.x = centre.y = centre.z = 0.0F;
            int hit = unit_ground_below(index, GROUND_REACH, &centre, &height,
                                        &normal.x);
            // unit 0 gets its own case but uses the same probe height
            float ground;
            if (hit) {
                switch (index) {
                case 0:
                    ground = height;
                    break;
                default:
                    ground = height;
                    break;
                }
            } else {
                ground = 0.0F;
            }
            limbs = first;
            axis.x = limbs[2].end.x;
            axis.y = ground;
            point->z = limbs[2].end.z;
            int hit_2 = unit_ground_below(index, GROUND_REACH, &axis, &aim_2,
                                          &normal.x);
            if (hit_2) {
                aim_2 += axis.y;
            }
            if (!hit_2) {
                aim_2 = 0.0F;
            } else {
                aim_2 -= ground;
            }
            axis.x = limbs[3].end.x;
            axis.y = ground;
            point->z = limbs[3].end.z;
            int hit_3 = unit_ground_below(index, GROUND_REACH, &axis, &aim_3,
                                          &normal.x);
            if (hit_3) {
                aim_3 += axis.y;
            }
            if (!hit_3) {
                aim_3 = 0.0F;
            } else {
                aim_3 -= ground;
            }
            // reset offsets beyond the lower bone length. if only the lower
            // offset is negative, cap the difference at the higher limb's lower
            // bone length
            //
            // @hack spelling: repeat the reset in each branch
            if (aim_3 > aim_2) {
                if (aim_2 < 0.0F) {
                    if (aim_2 < -limbs[2].lower) {
                        aim_2 = 0.0F;
                    }
                    float base_2 = aim_2;
                    if (aim_3 < 0.0F) {
                        if (aim_3 < -limbs[3].lower) {
                            aim_3 = 0.0F;
                        }
                    } else if (aim_3 - aim_2 > limbs[3].lower) {
                        aim_3 = base_2 + limbs[3].lower;
                    }
                } else {
                    if (aim_2 > limbs[2].lower) {
                        aim_2 = 0.0F;
                    }
                    if (aim_3 > limbs[3].lower) {
                        aim_3 = 0.0F;
                    }
                }
            } else if (aim_3 < 0.0F) {
                if (aim_3 < -limbs[3].lower) {
                    aim_3 = 0.0F;
                }
                float base_3 = aim_3;
                if (aim_2 < 0.0F) {
                    if (aim_2 < -limbs[2].lower) {
                        aim_2 = 0.0F;
                    }
                } else if (aim_2 - aim_3 > limbs[2].lower) {
                    aim_2 = limbs[2].lower + base_3;
                }
            } else {
                if (aim_2 > limbs[2].lower) {
                    aim_2 = 0.0F;
                }
                if (aim_3 > limbs[3].lower) {
                    aim_3 = 0.0F;
                }
            }
        } else {
            // @bug memory: only the other branch rewinds limbs after the loop.
            // the writes below overwrite two turns and the next motion's
            // tracks, or run past the end of motions
            aim_2 = 0.0F;
            aim_3 = 0.0F;
        }
#ifdef NGB_ARM64
        GroundFields fields = ground_fields(motion, limbs);
#endif
        float kept_2 = GROUND_RISE(2) * RISE_LAST_SHARE;
        float rise_2 = kept_2 + aim_2 * RISE_AIM_SHARE;
        float kept_3 = GROUND_RISE(3) * RISE_LAST_SHARE;
        float rise_3 = kept_3 + aim_3 * RISE_AIM_SHARE;
        if (rise_3 > rise_2) {
            if (rise_2 < 0.0F) {
                lift = rise_2;
            }
        } else if (rise_3 < 0.0F) {
            lift = rise_3;
        }
        GROUND_END_Y(2) += rise_2;
        GROUND_END_Y(3) += rise_3;
        limbs[0].end.y += lift;
        limbs[1].end.y += lift;
        GROUND_RISE(2) = rise_2;
        GROUND_RISE(3) = rise_3;
    }
    return lift;
}

// added to squared reach before taking its square root. the resulting length
// always exceeds this threshold, so motion_limbs_bend skips the short case
#define REACH_LEAST 0.00097F

// point local z from the start of each limb to its target. remove the z
// component of the bend axis to get local y, then bend both bones about y
void motion_limbs_bend(void)
{
    motion_scratch_matrix._14 = 0.0F;
    motion_scratch_matrix._24 = 0.0F;
    motion_scratch_matrix._34 = 0.0F;
    point_set((Vector *)&motion_scratch_matrix._41, 0.0F, 0.0F, 0.0F);
    MotionLimb *limb = motion_current->limbs;
    for (int i = 0; i < MOTION_LIMBS; i++) {
        Vector *end = &limb->end;
        float x = end->x - limb->start.x;
        float y = end->y - limb->start.y;
        float z = end->z - limb->start.z;
        float squared = x * x + y * y + z * z + REACH_LEAST;
        limb->reach_squared = squared;
        limb->reach = sqrt(squared);
        motion_scratch_matrix._31 = x;
        motion_scratch_matrix._32 = y;
        motion_scratch_matrix._33 = z;
        vector_normalize((Vector *)&motion_scratch_matrix._31,
                         (Vector *)&motion_scratch_matrix._31);
        int upper_bend;
        int lower_bend;
        if (limb->reach > limb->length) {
            float scale = limb->length / limb->reach;
            end->x = (end->x - limb->start.x) * scale + limb->start.x;
            end->y = (end->y - limb->start.y) * scale + limb->start.y;
            end->z = (end->z - limb->start.z) * scale + limb->start.z;
            limb->reach = limb->length;
            limb->reach_squared = limb->length_squared;
            upper_bend = 0;
            lower_bend = 0;
        } else if (limb->reach > REACH_LEAST) {
            upper_bend = bone_bend(limb, limb->upper, limb->upper_squared,
                                   limb->lower_squared);
            lower_bend = bone_bend(limb, limb->lower, limb->lower_squared,
                                   limb->upper_squared);
        } else {
            upper_bend = ANGLE_QUARTER_TURN;
            lower_bend = ANGLE_QUARTER_TURN;
        }
        motion_scratch_matrix._21 = limb->bend_axis.x;
        motion_scratch_matrix._22 = limb->bend_axis.y;
        motion_scratch_matrix._23 = limb->bend_axis.z;
        if (i == 0 || i == 2) {
            upper_bend = -upper_bend & (ANGLE_TURN - 1);
            lower_bend = -lower_bend & (ANGLE_TURN - 1);
        }
        matrix_load_base();
        matrix_translate(&limb->start.x);
        float along = motion_scratch_matrix._21 * motion_scratch_matrix._31 +
                      motion_scratch_matrix._22 * motion_scratch_matrix._32 +
                      motion_scratch_matrix._23 * motion_scratch_matrix._33;
        motion_scratch_matrix._21 -= motion_scratch_matrix._31 * along;
        motion_scratch_matrix._22 -= motion_scratch_matrix._32 * along;
        motion_scratch_matrix._23 -= motion_scratch_matrix._33 * along;
        vector_normalize((Vector *)&motion_scratch_matrix._21,
                         (Vector *)&motion_scratch_matrix._21);
        vector_set_xyz(
            (Vector *)&motion_scratch_matrix._11,
            motion_scratch_matrix._22 * motion_scratch_matrix._33 -
                motion_scratch_matrix._23 * motion_scratch_matrix._32,
            motion_scratch_matrix._23 * motion_scratch_matrix._31 -
                motion_scratch_matrix._21 * motion_scratch_matrix._33,
            motion_scratch_matrix._21 * motion_scratch_matrix._32 -
                motion_scratch_matrix._22 * motion_scratch_matrix._31);
        matrix_product(&matrix_current, &motion_scratch_matrix,
                       &matrix_current);
        matrix_rotate_y(upper_bend);
        matrix_stack_push();
        if (i == 0 || i == 1) {
            matrix_rotate_y(limb_turns[i].upper);
        } else {
            matrix_rotate_z(limb_turns[i].upper_z);
            matrix_rotate_x(limb_turns[i].upper);
        }
        matrix_copy_inline(&motion_current_unit->matrices[UNIT_OWN_MATRICES +
                                                          limb_parts[i].upper],
                           &matrix_current);
        matrix_stack_pop();
        matrix_translate_xyz(0.0F, 0.0F, limb->upper);
        // the lower bone's z points back from the limb's end
        matrix_rotate_y(ANGLE_HALF_TURN - lower_bend - upper_bend);
        if (i == 0 || i == 1) {
            matrix_rotate_y(limb_turns[i].lower);
        } else {
            matrix_rotate_z(limb_turns[i].lower_z);
            matrix_rotate_x(limb_turns[i].lower);
        }
        matrix_copy_inline(&motion_current_unit->matrices[UNIT_OWN_MATRICES +
                                                          limb_parts[i].lower],
                           &matrix_current);
        matrix_load_base();
        matrix_translate(&end->x);
        Angles *end_angles = &motion_current->current->end_angles[i];
        matrix_rotate_z(end_angles->z);
        matrix_rotate_y(end_angles->y);
        matrix_rotate_x(end_angles->x);
        matrix_copy_inline(&motion_current_unit->matrices[UNIT_OWN_MATRICES +
                                                          limb_parts[i].end],
                           &matrix_current);
        ++limb;
    }
}

// walked[part] counts visited children. climb to the parent after the last
// child, without a traversal stack
void motion_place_angles(void)
{
    char climbed = 0;
    char part = 0;
    char walked[UNIT_PARTS];
    walked[0] = 0;
    matrix_copy_inline(&matrix_current, &matrix_base);
    Unit *unit = motion_current_unit;
    Vector rise;
    rise.x = 0.0F;
    rise.y = 0.0F;
    rise.z = 0.0F;
    if (unit->family != UNIT_CHARACTER && unit->carrier != UNIT_NONE) {
        rise.y = motions[unit->carrier].rise;
        if (0.0F != rise.y) {
            matrix_current.m[12] =
                (matrix_current.m[4] * rise.y + matrix_current.m[0] * rise.x) +
                matrix_current.m[8] * rise.z + matrix_current.m[12];
            matrix_current.m[13] =
                (matrix_current.m[5] * rise.y + matrix_current.m[1] * rise.x) +
                matrix_current.m[9] * rise.z + matrix_current.m[13];
            matrix_current.m[14] =
                (matrix_current.m[6] * rise.y + matrix_current.m[2] * rise.x) +
                matrix_current.m[10] * rise.z + matrix_current.m[14];
        }
    }
    motion_current->rise = rise.y;
    for (;;) {
        motion_part_place_angles(part);
        PartTreeEntry *entry;
        for (;;) {
            entry = model_tree_entry_inline(unit->model, part);
            if (!entry) {
                return;
            }
            char parent = entry->parent_part;
            char *children_walked = &walked[part];
            if (entry->child_part_count <= *children_walked) {
                if (parent < 0) {
                    return;
                }
                part = parent;
                climbed = 1;
            } else {
                if (climbed) {
                    climbed = 0;
                    matrix_copy_inline(
                        &matrix_current,
                        &unit->matrices[UNIT_OWN_MATRICES + part]);
                }
                if (model_mesh(unit->model,
                               entry->child_parts[*children_walked].part)
                        ->kind == MESH_KIND_PLACED_PART) {
                    break;
                }
                walked[part]++;
            }
        }
        char above = part;
        part = entry->child_parts[walked[above]].part;
        walked[part] = 0;
        walked[above]++;
    }
}

// same traversal as motion_place_angles with motion_part_place_marked
void motion_place_marked(void)
{
    char climbed = 0;
    char part = 0;
    char walked[UNIT_PARTS];
    walked[0] = 0;
    matrix_copy_inline(&matrix_current, &matrix_base);
    Unit *unit = motion_current_unit;
    Vector rise;
    rise.x = 0.0F;
    rise.y = 0.0F;
    rise.z = 0.0F;
    if (unit->family != UNIT_CHARACTER && unit->carrier != UNIT_NONE) {
        rise.y = motions[unit->carrier].rise;
        if (0.0F != rise.y) {
            matrix_current.m[12] =
                (matrix_current.m[4] * rise.y + matrix_current.m[0] * rise.x) +
                matrix_current.m[8] * rise.z + matrix_current.m[12];
            matrix_current.m[13] =
                (matrix_current.m[5] * rise.y + matrix_current.m[1] * rise.x) +
                matrix_current.m[9] * rise.z + matrix_current.m[13];
            matrix_current.m[14] =
                (matrix_current.m[6] * rise.y + matrix_current.m[2] * rise.x) +
                matrix_current.m[10] * rise.z + matrix_current.m[14];
        }
    }
    motion_current->rise = rise.y;
    for (;;) {
        motion_part_place_marked(part);
        PartTreeEntry *entry;
        for (;;) {
            entry = model_tree_entry_inline(unit->model, part);
            if (!entry) {
                return;
            }
            char parent = entry->parent_part;
            char *children_walked = &walked[part];
            if (entry->child_part_count <= *children_walked) {
                if (parent < 0) {
                    return;
                }
                part = parent;
                climbed = 1;
            } else {
                if (climbed) {
                    climbed = 0;
                    matrix_copy_inline(
                        &matrix_current,
                        &unit->matrices[UNIT_OWN_MATRICES + part]);
                }
                if (model_mesh(unit->model,
                               entry->child_parts[*children_walked].part)
                        ->kind == MESH_KIND_PLACED_PART) {
                    break;
                }
                walked[part]++;
            }
        }
        char above = part;
        part = entry->child_parts[walked[above]].part;
        walked[part] = 0;
        walked[above]++;
    }
}

#define TURN_RATE_SHIFT 4 // from MotionTurn.rate's 16ths
// an axis shorter than this, between an aim and a target nearly in line, is
// taken as straight down
#define AXIS_LENGTH_LEAST 0.01F

// whether angle lies outside the bounds from min up to max
static inline bool angle_outside(int angle, int min, int max)
{
    return ((max - min) & (ANGLE_TURN - 1)) -
               ((angle - min) & (ANGLE_TURN - 1)) <
           0;
}

// start with the part in unit space before applying pose angles. advance its
// aim one step. a negative TurnLimit part writes angles[part] instead of
// rotating matrix_current
//
// origin, ahead, aim and target are world points. space holds the part's world
// matrix, or the unit matrix translated to origin for TURN_WAY_UNIT_SPACE
void motion_turn_aim(int index, int part, Angles *angles)
{
    Unit *unit = motion_current_unit;
    Motion *motion = motion_current;
    MotionTurn *turn = &motion->turns[index];
    if (motion->key_set_ended && motion->commands_ended &&
        unit->motion_state == UNIT_MOTION_ENDED) {
        return;
    }
    ModelFile *file = unit->file;
    if (!file) {
        return;
    }
    TurnLimit *limits =
        (TurnLimit *)pack_entry(&file->pack, UNIT_OWN_FILE_TURN_LIMITS);
    if (!limits) {
        return;
    }
    TurnLimit *limit = &limits[turn->limit];
    Matrix saved;
    Matrix space;
    Vector origin;
    Vector target;
    Vector u;
    Vector v;
    matrix_copy_inline(&saved, &matrix_current);
    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_product(&matrix_current, &saved, &matrix_current);
    matrix_copy_inline(&space, &matrix_current);
    matrix_position(&origin, &matrix_current);
    if (limit->target == TURN_TARGET_PLAYER) {
        CharacterState *state = &character_states[unit->record];
        if (state->struck_ahead) {
            vector_copy3(&target, &state->struck_from);
        } else {
            vector_copy3(&target, &units[0].points[0]);
        }
    } else if (limit->target == TURN_TARGET_LOOK) {
        CharacterInfo *info = motion_current_info;
        if (info->look.kind == LOOK_UNIT) {
            Unit *other = &units[info->look.unit];
            CharacterState *state =
                &character_states[motion_current_unit->record];
            if (state->struck_ahead) {
                vector_copy3(&target, &state->struck_from);
            } else {
                int point_part = -1;
                Vector point;
                if (other->model &&
                    model_file_point_count(other->model->file)) {
                    point_part =
                        model_file_point(&point.x, other->model->file, 0);
                }
                if (point_part >= 0) {
                    matrix_push(0);
                    matrix_load_at(&other->matrices[0], other->position);
                    matrix_multiply(
                        &other->matrices[UNIT_OWN_MATRICES + point_part]);
                    matrix_current_transform_point(&target.x, &point.x);
                    matrix_pop(1);
                } else {
                    PartTreeEntry *entry = unit_focus_entry(other);
                    if (entry) {
                        vector_copy3(&target,
                                     &other->points[entry->children[0]]);
                    } else {
                        floats3_copy(&target.x, other->position);
                    }
                }
            }
        } else if (info->look.kind == LOOK_POINT) {
            floats3_copy(&target.x, info->look.position);
        }
    }
    // @bug uninitialized: with LOOK_NOTHING, TURN_TARGET_LOOK leaves target
    // unset. modes other than MOTION_TURN_AHEAD and MOTION_TURN_HOLD then aim
    // at stale stack data. turn 0 defaults to MOTION_TURN_AHEAD on startup
    // without a look, but keeps its mode if the look ends during playback
#ifdef NGB_ARM64
    bool aimed = turn->state != MOTION_TURN_START;
#endif
    if (turn->state == MOTION_TURN_START) {
        turn->state = MOTION_TURN_TOWARD;
        turn->rate = turn->swing = turn->tilt = turn->turn = 0;
    }
    Vector ahead;
    vector_set(&ahead, 0.0F, 0.0F, 1.0F, 1.0F);
    Vector aim;
    vector_set_xyz(&aim, 0.0F, 0.0F, 1.0F);
    if (limit->way == TURN_WAY_FLAT) {
        float x = space.m[0];
        float z = space.m[2];
        matrix_copy_inline(&matrix_current, &matrix_base);
        matrix_translate(&origin.x);
        matrix_rotate_y(
            -((int)(atan2(z, x) * RADIANS_TO_ANGLE) & (ANGLE_TURN - 1)));
        matrix_current_transform_point_in_place(&ahead.x);
        matrix_rotate_y(-turn->turn);
        matrix_current_transform_point_in_place(&aim.x);
    } else {
        if (limit->way == TURN_WAY_UNIT_SPACE) {
            matrix_load_at(&unit->matrices[0], &origin.x);
            matrix_copy_inline(&space, &matrix_current);
        }
        matrix_current_transform_point_in_place(&ahead.x);
        matrix_rotate_y(turn->turn);
        matrix_rotate_x(turn->tilt);
        matrix_current_transform_point_in_place(&aim.x);
    }
#ifdef NGB_ARM64
    // the xbox value is unknown. choose the point the part last aimed at, or
    // the one ahead if it aimed at none
    if (limit->target == TURN_TARGET_LOOK &&
        motion_current_info->look.kind == LOOK_NOTHING) {
        vector_copy3(&target, aimed ? &turn->held : &ahead);
    }
#endif
    if (turn->state == MOTION_TURN_HOLD) {
        vector_copy3(&target, &turn->held);
    } else {
        if (turn->state == MOTION_TURN_AHEAD) {
            vector_copy3(&target, &ahead);
        }
        vector_copy3(&turn->held, &target);
    }
    vector_subtract(&u, &ahead, &origin);
    int ahead_heading = (int)(atan2(u.z, u.x) * RADIANS_TO_ANGLE);
    vector_subtract(&u, &aim, &origin);
    int aim_heading = (int)(atan2(u.z, u.x) * RADIANS_TO_ANGLE);
    vector_subtract(&u, &target, &origin);
    int target_heading = (int)(atan2(u.z, u.x) * RADIANS_TO_ANGLE);
    int aim_side = (aim_heading - ahead_heading) & (ANGLE_TURN - 1);
    if (aim_side > ANGLE_HALF_TURN) {
        aim_side -= ANGLE_TURN;
    }
    int target_side = (target_heading - ahead_heading) & (ANGLE_TURN - 1);
    if (target_side > ANGLE_HALF_TURN) {
        target_side -= ANGLE_TURN;
    }
    // if the shortest arc crosses behind the part, aim a quarter turn the other
    // way to approach through the front
    if ((aim_side < 0 && target_side >= 0) ||
        (aim_side >= 0 && target_side < 0)) {
        vector_subtract(&u, &aim, &origin);
        float aim_x = u.x;
        float aim_z = u.z;
        vector_subtract(&u, &target, &origin);
        int from_aim = ((int)(atan2(u.z, u.x) * RADIANS_TO_ANGLE) -
                        (int)(atan2(aim_z, aim_x) * RADIANS_TO_ANGLE)) &
                       (ANGLE_TURN - 1);
        if (from_aim > ANGLE_HALF_TURN) {
            from_aim -= ANGLE_TURN;
        }
        if ((from_aim < 0 && target_side >= 0) ||
            (from_aim >= 0 && target_side < 0)) {
            Vector side;
            vector_subtract(&side, &aim, &origin);
            Vector offset;
            vector_subtract(&offset, &target, &origin);
            float length = sqrt((side.z * side.z) + (side.x * side.x));
            float x = side.x;
            side.x = side.z / length;
            side.z = -x / length;
            point_set(&side, side.x, 0.0F, side.z);
            float along = vector_dot_xz(&offset, &side);
            vector_scale(&side, &side, along * -1.0F);
            vector_normalize(&side, &side);
            vector_add(&target, &side, &origin);
        }
    }
    vector_subtract(&u, &target, &origin);
    if (sqrt(vector_dot_inline(&u, &u)) == 0.0F) {
        matrix_copy_inline(&matrix_current, &saved);
        return;
    }
    vector_subtract(&ahead, &ahead, &origin);
    vector_normalize(&ahead, &ahead);
    vector_add(&ahead, &ahead, &origin);
    vector_subtract(&aim, &aim, &origin);
    vector_normalize(&aim, &aim);
    vector_add(&aim, &aim, &origin);
    vector_subtract(&target, &target, &origin);
    vector_normalize(&target, &target);
    vector_add(&target, &target, &origin);
    if (limit->way == TURN_WAY_FLAT) {
        int rate_max = limit->rate_max;
        if (rate_max < turn->rate >> TURN_RATE_SHIFT) {
            turn->rate = rate_max << TURN_RATE_SHIFT;
        }
        if (rate_max > turn->rate >> TURN_RATE_SHIFT) {
            turn->rate += limit->rate_step;
            if (rate_max < turn->rate >> TURN_RATE_SHIFT) {
                turn->rate = rate_max << TURN_RATE_SHIFT;
            }
        }
        int step = turn->rate >> TURN_RATE_SHIFT;
        vector_subtract(&v, &aim, &origin);
        vector_subtract(&u, &target, &origin);
        int swing = ((int)(atan2(u.z, u.x) * RADIANS_TO_ANGLE) -
                     (int)(atan2(v.z, v.x) * RADIANS_TO_ANGLE)) &
                    (ANGLE_TURN - 1);
        if ((swing < ANGLE_HALF_TURN && turn->swing >= ANGLE_HALF_TURN) ||
            (swing >= ANGLE_HALF_TURN && turn->swing < ANGLE_HALF_TURN)) {
            step = 0;
            turn->rate = 0;
        }
        turn->swing = swing;
        if (swing < ANGLE_HALF_TURN) {
            if (step < swing) {
                swing = step;
            }
        } else {
            swing -= ANGLE_TURN;
            if (-step > swing) {
                swing = -step;
            }
        }
        matrix_copy_inline(&matrix_current, &matrix_base);
        matrix_translate(&origin.x);
        matrix_rotate_y(-(swing & (ANGLE_TURN - 1)));
        matrix_current_transform_point_in_place(&v.x);
        vector_subtract(&u, &ahead, &origin);
        vector_subtract(&v, &v, &origin);
        int angle = (int)(atan2(v.z, v.x) * RADIANS_TO_ANGLE);
        angle = (angle - (int)(atan2(u.z, u.x) * RADIANS_TO_ANGLE)) &
                (ANGLE_TURN - 1);
        // clamp to the nearer limit by testing the angle opposite the midpoint
        int turn_min = limit->turn_min;
        int turn_max = limit->turn_max;
        if (angle_outside(angle, turn_min, turn_max)) {
            if ((((turn_max + turn_min) / 2 - ANGLE_HALF_TURN) &
                 (ANGLE_TURN - 1)) > angle) {
                angle = turn_max;
            } else {
                angle = turn_min;
            }
        }
        turn->turn = angle;
        matrix_copy_inline(&matrix_current, &saved);
        matrix_invert_rigid();
        Vector up;
        point_set(&up, 0.0F, 1.0F, 0.0F);
        matrix_current_transform_direction_in_place(&up.x);
        matrix_copy_inline(&matrix_current, &matrix_base);
        matrix_rotate_axis_inline(&up.x, -angle);
    } else {
        bool tilt_limited = false;
        int rate_max = limit->rate_max;
        if (rate_max < turn->rate >> TURN_RATE_SHIFT) {
            turn->rate = rate_max << TURN_RATE_SHIFT;
        }
        if (rate_max > turn->rate >> TURN_RATE_SHIFT) {
            turn->rate += limit->rate_step;
            if (rate_max < turn->rate >> TURN_RATE_SHIFT) {
                turn->rate = rate_max << TURN_RATE_SHIFT;
            }
        }
        int step = turn->rate >> TURN_RATE_SHIFT;
        vector_subtract(&u, &aim, &origin);
        vector_subtract(&v, &target, &origin);
        int angle_apart = vector_angle_units(&u, &v);
        Vector toward;
        Vector axis;
        if (step < angle_apart) {
            vector_normalize(&u, &u);
            vector_normalize(&v, &v);
            vector_cross(&axis, &u, &v);
            // angle_apart is never below 0, so a short axis never points up
            if (vector_length(&axis) < AXIS_LENGTH_LEAST) {
                if (angle_apart < 0) {
                    point_set(&axis, 0.0F, 1.0F, 0.0F);
                } else {
                    point_set(&axis, 0.0F, -1.0F, 0.0F);
                }
            } else {
                vector_normalize(&axis, &axis);
            }
            matrix_load_base();
            matrix_rotate_axis(&axis.x, step);
            matrix_current_transform_point(&v.x, &u.x);
            vector_add(&toward, &v, &origin);
        } else {
            vector_copy3(&toward, &target);
        }
        vector_subtract(&u, &ahead, &origin);
        vector_subtract(&v, &toward, &origin);
        float tilt_radians;
        float turn_radians;
        matrix_turn_and_tilt(&tilt_radians, &turn_radians, &u, &v, &space);
        int tilt_angle = angle_from_radians(tilt_radians);
        int turn_angle = angle_from_radians(turn_radians);
        int tilt_min = limit->tilt_min;
        if (angle_outside(tilt_angle, tilt_min, limit->tilt_max)) {
            tilt_limited = true;
            if (tilt_angle < ANGLE_HALF_TURN) {
                tilt_angle = limit->tilt_max;
            } else {
                tilt_angle = tilt_min;
            }
        }
        int turn_min = limit->turn_min;
        if (angle_outside(turn_angle, turn_min, limit->turn_max)) {
            if (turn_angle < ANGLE_HALF_TURN) {
                turn_angle = limit->turn_max;
            } else {
                turn_angle = turn_min;
            }
        }
        // if tilt hits a limit with at least a quarter turn left, step sideways
        // according to axis.y. keep rate_max below a quarter turn so the step
        // computes axis
        if (tilt_limited && angle_apart >= ANGLE_QUARTER_TURN) {
            if (axis.y < 0.0F) {
                step = -step;
            }
            point_set(&u, 0.0F, 1.0F, 0.0F);
            vector_subtract(&v, &aim, &origin);
            vector_normalize(&v, &v);
            vector_cross(&axis, &u, &v);
            vector_cross(&axis, &v, &axis);
            matrix_load_base();
            matrix_rotate_axis(&axis.x, step);
            matrix_current_transform_point(&v.x, &v.x);
            vector_add(&toward, &v, &origin);
            vector_subtract(&u, &ahead, &origin);
            vector_subtract(&v, &toward, &origin);
            float swung_tilt_radians;
            float swung_turn_radians;
            matrix_turn_and_tilt(&swung_tilt_radians, &swung_turn_radians, &u,
                                 &v, &space);
            tilt_angle = angle_from_radians(swung_tilt_radians);
            turn_angle = angle_from_radians(swung_turn_radians);
            tilt_min = limit->tilt_min;
            if (angle_outside(tilt_angle, tilt_min, limit->tilt_max)) {
                if (tilt_angle < ANGLE_HALF_TURN) {
                    tilt_angle = limit->tilt_max;
                } else {
                    tilt_angle = tilt_min;
                }
            }
            turn_min = limit->turn_min;
            if (angle_outside(turn_angle, turn_min, limit->turn_max)) {
                if (turn_angle < ANGLE_HALF_TURN) {
                    turn_angle = limit->turn_max;
                } else {
                    turn_angle = turn_min;
                }
            }
        }
        turn->tilt = tilt_angle;
        turn->turn = turn_angle;
        matrix_copy_inline(&matrix_current, &matrix_base);
        matrix_rotate_y(turn_angle);
        matrix_rotate_x(tilt_angle);
    }
    if (limit->part < 0) {
        matrix_rotate_z(angles[part].z);
        matrix_rotate_y(angles[part].y);
        matrix_rotate_x(angles[part].x);
        matrix_copy_inline(&space, &matrix_current);
        int turned[3];
        matrix_angle_units_xyz(turned, &space);
        angles[part].x = turned[0];
        angles[part].y = turned[1];
        angles[part].z = turned[2];
        matrix_copy_inline(&matrix_current, &saved);
    } else {
        matrix_copy_inline(&space, &matrix_current);
        matrix_copy_inline(&matrix_current, &saved);
        matrix_product(&matrix_current, &space, &matrix_current);
    }
}

// replace the current parent matrix with the part matrix for its children
void motion_part_place_angles(char part)
{
    MotionPose *pose = motion_current->current;
    Angles *angles = pose->angles;
    Matrix *matrices = &motion_current_unit->matrices[UNIT_OWN_MATRICES];
    const float *offset;
    if (part) {
        offset = model_mesh(motion_current_unit->model, part)->offset;
    } else {
        offset = &pose->root.x;
    }
    matrix_translate_xyz_y_first(offset[0], offset[1], offset[2]);
    for (int i = 0; i < MOTION_TURNS; i++) {
        if (part == motion_current->turns[i].part) {
            motion_turn_aim(i, part, angles);
            break;
        }
    }
    current_rotate_rows(MATRIX_ROW_X, MATRIX_ROW_Y, angles[part].z);
    Angles *part_angles = &angles[part];
    current_rotate_rows(MATRIX_ROW_Z, MATRIX_ROW_X, part_angles->y);
    current_rotate_rows(MATRIX_ROW_Y, MATRIX_ROW_Z, part_angles->x);
    matrix_copy_inline(&matrices[part], &matrix_current);
}

// motion_part_place_angles for MOTION_LAYOUT_MARKED
void motion_part_place_marked(char part)
{
    MotionPose *pose = motion_current->current;
    Matrix *matrices = &motion_current_unit->matrices[UNIT_OWN_MATRICES];
    Angles *angles = pose->angles;
    const float *offset;
    if (motion_current->part_marks[part] == MOTION_PART_MARKED) {
        offset = &pose->positions[part].x;
    } else {
        offset = model_mesh(motion_current_unit->model, part)->offset;
    }
    matrix_translate_xyz_y_first(offset[0], offset[1], offset[2]);
    for (int i = 0; i < MOTION_TURNS; i++) {
        if (part == motion_current->turns[i].part) {
            motion_turn_aim(i, part, angles);
            break;
        }
    }
    current_rotate_rows(MATRIX_ROW_X, MATRIX_ROW_Y, angles[part].z);
    Angles *part_angles = &angles[part];
    current_rotate_rows(MATRIX_ROW_Z, MATRIX_ROW_X, part_angles->y);
    current_rotate_scaled(MATRIX_ROW_Y, MATRIX_ROW_Z, part_angles->x);
    matrix_copy_inline(&matrices[part], &matrix_current);
}
