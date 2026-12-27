#include <math.h>
#ifdef NGB_ARM64
#include "motion_bindings.h"
#endif
#include "character/query.h"
#include "file/loaded.h"
#include "file/pack.h"
#include "game/frame.h"
#include "game/world.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "motion/motion.h"
#include "motion/pose.h"
#include "motion/track.h"
#include "save/saved_game.h"
#include "system/compiler.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// each key set holds an array of key lists
#define MOTION_KEY_SETS_SECTION 0

// root tracks follow the limb endpoints in MOTION_LAYOUT_LIMBS
#define LIMBS_ROOT_PLACE MOTION_LIMBS
#define XYZ_LISTS 3 // a list each for x, y and z

void motion_key_set_start(void);
unsigned short **motion_key_set_find(short key_set, unsigned char index);
void motion_tracks_start_limbs(unsigned short **keys);
void motion_tracks_start_angles(unsigned short **keys);
void motion_tracks_start_marked(unsigned short **keys);
void motion_pose_set_limbs(int blend, int frame, float t);
void motion_pose_read_limbs(MotionPose *pose, int frame);
MotionPose *motion_pose_blend_keys_limbs(int frame, float t);
void motion_pose_blend_limbs(MotionPose *out, MotionPose *from, MotionPose *to,
                             float t);
void motion_pose_set_angles(int blend, int frame, float t);
void motion_pose_read_angles(MotionPose *pose, int frame);
MotionPose *motion_pose_blend_keys_angles(int frame, float t);
void motion_pose_blend_angles(MotionPose *out, MotionPose *from, MotionPose *to,
                              float t);
void motion_pose_set_marked(int blend, int frame, float t);
void motion_pose_read_marked(MotionPose *pose, int frame);
MotionPose *motion_pose_blend_keys_marked(int frame, float t);
void motion_pose_blend_marked(MotionPose *out, MotionPose *from, MotionPose *to,
                              float t);
void motion_pose_to_unit(MotionPose *pose);
MotionPose *motion_pose_take(int frame);
void angles_blend(const float *weights, int *out, const int *from,
                  const int *to);
void matrix_angle_units_wrapped(int *out, const Matrix *matrix);
void bend_axes_blend(const float *weights, BendAxis *out, const BendAxis *from,
                     const BendAxis *to);

// measure each bone along the selected axis of its child offset
static inline void limb_measure(MotionLimb *limb, const float *upper_bone,
                                const float *lower_bone, int axis)
{
    float upper =
        upper_bone[axis] > 0.0F ? upper_bone[axis] : -upper_bone[axis];
    limb->upper = upper;
    float lower =
        lower_bone[axis] > 0.0F ? lower_bone[axis] : -lower_bone[axis];
    limb->lower = lower;
    limb->length = upper + lower;
    limb->length_squared = limb->length * limb->length;
    limb->upper_squared = upper * upper;
    limb->lower_squared = lower * lower;
    limb->unk_30[0] = 0.0F;
    limb->unk_30[1] = 0.0F;
    limb->unk_30[2] = lower;
    limb->rise = 0.0F;
}

static inline void matrix_translate_xyz_y_first(float x, float y, float z)
{
    matrix_current.m[12] =
        (matrix_current.m[4] * y + (matrix_current.m[8] * z)) +
        matrix_current.m[0] * x + matrix_current.m[12];
    matrix_current.m[13] =
        (matrix_current.m[5] * y + (matrix_current.m[9] * z)) +
        matrix_current.m[1] * x + matrix_current.m[13];
    matrix_current.m[14] =
        (matrix_current.m[6] * y + (matrix_current.m[10] * z)) +
        matrix_current.m[2] * x + matrix_current.m[14];
}

// matrix_translate_xyz from position
static inline void matrix_translate_from(const float *position, float z,
                                         float y, float x)
{
    matrix_current.m[12] = position[0];
    matrix_current.m[13] = position[1];
    matrix_current.m[14] = position[2];
    matrix_translate_xyz_y_first(x, y, z);
}

static inline void rows_rotate_scaled(float *row, float *other, float s,
                                      float c)
{
    float x = row[0];
    float y = row[1];
    float z = row[2];
    row[0] = other[0] * s + x * c;
    row[1] = other[1] * s + y * c;
    row[2] = other[2] * s + z * c;
    float negative = -s;
    float scaled = other[0] * c;
    other[0] = negative * x + scaled;
    scaled = other[1] * c;
    other[1] = negative * y + scaled;
    scaled = other[2] * c;
    other[2] = negative * z + scaled;
}

static inline void track_reset_start_first(Track *track, unsigned short *keys)
{
    track->state = TRACK_KEYED;
    track->start = 0;
    track->end = TRACK_FIRST_FRAME;
    track->duration = 0;
    track->cursor = keys;
}

static inline MotionPose *motion_pose_at_angles(int frame)
{
    MotionPose *pose = motion_pose_take(frame);
    if (frame != pose->key) {
        motion_pose_read_angles(pose, frame);
        motion_pose_to_unit(pose);
    }
    return pose;
}

static inline MotionPose *motion_pose_at_marked(int frame)
{
    MotionPose *pose = motion_pose_take(frame);
    if (frame != pose->key) {
        motion_pose_read_marked(pose, frame);
        motion_pose_to_unit(pose);
    }
    return pose;
}

static inline unsigned short ***motion_file_key_sets(ModelFile *file)
{
#ifdef NGB_ARM64
    return ngb::motion_key_sets(file);
#else
    return (unsigned short ***)pack_entry(&file->pack, MOTION_KEY_SETS_SECTION);
#endif
}

static inline MotionPose *motion_pose_at_limbs(int frame)
{
    MotionPose *pose = motion_pose_take(frame);
    if (frame != pose->key) {
        motion_pose_read_limbs(pose, frame);
        motion_pose_to_unit(pose);
    }
    return pose;
}

static inline void blend_weights(float *weights, float t)
{
    weights[1] = t;
    weights[0] = 1.0F - t;
}

// part indices in endpoint, lower bone, upper bone order
extern const unsigned char limb_fit_parts[MOTION_LIMBS][3] = {
#include "motion/pose/limb_fit_parts.inc"
};

extern const float unread_3e9dd0[4] = {
#include "motion/pose/unread_3e9dd0.inc"
};

// first key list for each limb track in MOTION_LAYOUT_LIMBS
struct LimbKeyLists {
    char end; // three lists
    char end_angles; // three
    char bend_axis; // two, of its tilt and its turn
};
LimbKeyLists limb_key_lists[MOTION_LIMBS] = {
#include "motion/pose/limb_key_lists.inc"
};

void motion_part_points_set(void)
{
    // @hack redundant: matrix_load_at replaces the base immediately
    matrix_load_base();
    matrix_load_at(&motion_current_unit->matrices[0],
                   motion_current_unit->position);
    Unit *unit = motion_current_unit;
    for (int i = 0; unit->part_count > i; i++) {
        matrix_stack_push();
        matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES + i],
                       &matrix_current);
        Vector *point = &unit->points[i];
        point->x = matrix_current.m[12];
        point->y = matrix_current.m[13];
        point->z = matrix_current.m[14];
        matrix_stack_pop();
    }
}

void motion_limbs_measure(void)
{
    Motion *motion = motion_current;
    if (motion->layout != MOTION_LAYOUT_LIMBS) {
        return;
    }
    Unit *unit = motion_current_unit;
    float *upper_bone =
        model_file_mesh(unit->model->file, MOTION_LIMB_0_LOWER)->offset;
    float *lower_bone =
        model_file_mesh(unit->model->file, MOTION_LIMB_0_END)->offset;
    motion->limbs[0].index = 0;
    motion->limbs[0].upper_part = MOTION_LIMB_0_UPPER;
    motion->limbs[0].lower_part = MOTION_LIMB_0_LOWER;
    motion->limbs[0].unk_77 = 6;
    limb_measure(&motion->limbs[0], upper_bone, lower_bone, AXIS_X);
    upper_bone =
        model_file_mesh(unit->model->file, MOTION_LIMB_1_LOWER)->offset;
    lower_bone = model_file_mesh(unit->model->file, MOTION_LIMB_1_END)->offset;
    motion->limbs[1].index = 1;
    motion->limbs[1].upper_part = MOTION_LIMB_1_UPPER;
    motion->limbs[1].lower_part = MOTION_LIMB_1_LOWER;
    motion->limbs[1].unk_77 = 4;
    limb_measure(&motion->limbs[1], upper_bone, lower_bone, AXIS_X);
    upper_bone =
        model_file_mesh(unit->model->file, MOTION_LIMB_2_LOWER)->offset;
    lower_bone = model_file_mesh(unit->model->file, MOTION_LIMB_2_END)->offset;
    motion->limbs[2].index = 2;
    motion->limbs[2].upper_part = MOTION_LIMB_2_UPPER;
    motion->limbs[2].lower_part = MOTION_LIMB_2_LOWER;
    motion->limbs[2].unk_77 = 5;
    limb_measure(&motion->limbs[2], upper_bone, lower_bone, AXIS_Y);
    upper_bone =
        model_file_mesh(unit->model->file, MOTION_LIMB_3_LOWER)->offset;
    lower_bone = model_file_mesh(unit->model->file, MOTION_LIMB_3_END)->offset;
    motion->limbs[3].index = 3;
    motion->limbs[3].upper_part = MOTION_LIMB_3_UPPER;
    motion->limbs[3].lower_part = MOTION_LIMB_3_LOWER;
    motion->limbs[3].unk_77 = 3;
    limb_measure(&motion->limbs[3], upper_bone, lower_bone, AXIS_Y);
}

// minimum player root offset length for proportion scaling
#define FIT_LEAST_LENGTH 0.01F
#define FIT_MODELS 2 // own 0 is the player's, and own 1 the unit's
#define LIMB_STARTS 2 // part 0's matrix, and the root's

// scale the root by Motion.scale and move the limb ends with it. when
// Motion.scaled is set, adapt player poses to the unit using the ratio of part
// 0 offset lengths for the root and each limb's length ratio for its end
void motion_pose_fit_limbs(MotionPose *pose)
{
    // compute limb starts with the player root at its original height and the
    // unit root at the scaled height
    Matrix starts[FIT_MODELS][LIMB_STARTS];
    Matrix *player_starts[MOTION_LIMBS] = {&starts[0][0], &starts[0][0],
                                           &starts[0][1], &starts[0][1]};
    Matrix *unit_starts[MOTION_LIMBS] = {&starts[1][0], &starts[1][0],
                                         &starts[1][1], &starts[1][1]};
    float ratios[MOTION_LIMBS];
    Motion *motion = motion_current;
    if (1.0F != motion->scale) {
        Vector root;
        root.x = pose->root.x;
        root.y = pose->root.y;
        root.z = pose->root.z;
        vector_scale(&pose->root, &pose->root, motion->scale);
        matrix_load_base();
        int i = 0;
        do {
            Vector *end = &pose->ends[i];
            matrix_translate_from(&pose->root.x, end->z - root.z,
                                  end->y - root.y, end->x - root.x);
            end->x = matrix_current.m[12];
            end->y = matrix_current.m[13];
            end->z = matrix_current.m[14];
            i++;
        } while (i < MOTION_LIMBS);
    }
    if (!motion->scaled) {
        return;
    }
    matrix_stack_push();
    float height = pose->root.y;
    matrix_load_base();
    Unit *unit = motion_current_unit;
    const Vector *player_offset = &model_mesh(units[0].model, 0)->offset_vector;
    const Vector *unit_offset = &model_mesh(unit->model, 0)->offset_vector;
    float player_length =
        sqrtf(vector_dot_inline(player_offset, player_offset));
    float unit_squared = vector_dot_inline(unit_offset, unit_offset);
    float scale;
    if (player_length < FIT_LEAST_LENGTH) {
        scale = 1.0F;
    } else {
        scale = sqrtf(unit_squared) / player_length;
    }
    {
        Vector scaled;
        scaled.x = pose->root.x;
        scaled.y = pose->root.y;
        scaled.z = pose->root.z;
        vector_scale(&scaled, &scaled, scale);
        pose->root.x = scaled.x;
        pose->root.y = scaled.y;
        pose->root.z = scaled.z;
    }
    for (unsigned char own = 0; own < FIT_MODELS; own++) {
        matrix_load_base();
        if (own == 0) {
            matrix_translate_xyz_y_first(0.0F, height, 0.0F);
        } else {
            matrix_translate_xyz_y_first(0.0F, pose->root.y, 0.0F);
        }
        {
            float radians = ANGLE_RADIANS(pose->angles[MOTION_LIMBS_ROOT].z);
            float c = cosf(radians);
            float s = sinf(radians);
            rows_rotate_scaled(&matrix_current.m[MATRIX_ROW_X],
                               &matrix_current.m[MATRIX_ROW_Y], s, c);
        }
        {
            float radians = ANGLE_RADIANS(pose->angles[MOTION_LIMBS_ROOT].y);
            float c = cosf(radians);
            float s = sinf(radians);
            rows_rotate_scaled(&matrix_current.m[MATRIX_ROW_Z],
                               &matrix_current.m[MATRIX_ROW_X], s, c);
        }
        {
            float radians = ANGLE_RADIANS(pose->angles[MOTION_LIMBS_ROOT].x);
            float c = cosf(radians);
            float s = sinf(radians);
            rows_rotate_scaled(&matrix_current.m[MATRIX_ROW_Y],
                               &matrix_current.m[MATRIX_ROW_Z], s, c);
        }
        matrix_copy_inline(&starts[own][1], &matrix_current);
        Model *model = units[0].model;
        if (own) {
            model = unit->model;
        }
        const float *offset = model_mesh(model, 0)->offset;
        matrix_translate_xyz_y_first(offset[0], offset[1], offset[2]);
        matrix_rotate_z_inline(pose->angles[0].z);
        matrix_rotate_y_inline(pose->angles[0].y);
        matrix_rotate_x_inline(pose->angles[0].x);
        matrix_copy_inline(&starts[own][0], &matrix_current);
    }
    unsigned char limb = 0;
    do {
        Vector *end = &pose->ends[limb];
        Vector reach;
        Vector start;
        // each child offset gives a bone length. the upper part's offset
        // locates the limb start
        const unsigned char *lower_part = &limb_fit_parts[limb][1];
        unsigned char lower = *lower_part;
        unsigned char end_part = lower_part[-1];
        unsigned char upper = limb_fit_parts[limb][2];
        Model *model = units[0].model;
        Model player = {};
        player.file = model->file;
        // @hack redundant: a barrier follows each assignment to player.file
        _ReadWriteBarrier();
        const Vector *player_lower_bone =
            &model_mesh(&player, end_part)->offset_vector;
        player.file = model->file;
        _ReadWriteBarrier();
        const Vector *player_upper_bone =
            &model_mesh(&player, lower)->offset_vector;
        const Vector *player_start = &model_mesh(model, upper)->offset_vector;
        model = motion_current_unit->model;
        const Vector *unit_lower_bone =
            &model_mesh(model, end_part)->offset_vector;
        const Vector *unit_upper_bone =
            &model_mesh(model, lower)->offset_vector;
        const Vector *unit_start = &model_mesh(model, upper)->offset_vector;
        float player_lower_squared =
            vector_dot_inline(player_lower_bone, player_lower_bone);
        float player_upper_squared =
            vector_dot_inline(player_upper_bone, player_upper_bone);
        float unit_lower_squared =
            vector_dot_inline(unit_lower_bone, unit_lower_bone);
        float unit_upper_squared =
            vector_dot_inline(unit_upper_bone, unit_upper_bone);
        ratios[limb] =
            (sqrtf(unit_lower_squared) + sqrtf(unit_upper_squared)) /
            (sqrtf(player_lower_squared) + sqrtf(player_upper_squared));
        matrix_load(player_starts[limb]);
        matrix_transform_point(&matrix_current, &start.x, &player_start->x);
        reach.x = end->x;
        reach.x -= start.x;
        reach.y = end->y;
        reach.y -= start.y;
        reach.z = end->z;
        reach.z -= start.z;
        vector_scale(&reach, &reach, ratios[limb]);
        matrix_load(unit_starts[limb]);
        matrix_transform_point(&matrix_current, &start.x, &unit_start->x);
        end->x = start.x + reach.x;
        end->y = start.y + reach.y;
        end->z = start.z + reach.z;
        limb++;
    } while (limb < MOTION_LIMBS);
    // @bug logic: clearing the frame id can make slow playback reread the first
    // frame of a pair after advancing the tracks. if the second frame ends a
    // key, the first frame then samples the next curve
    pose->key = 0;
    matrix_stack_pop();
}

// apply both Motion.scale and the file scale to the root
void motion_pose_scale_angles(MotionPose *pose)
{
    Motion *motion = motion_current;
    if (1.0F != motion->scale) {
        vector_scale(&pose->root, &pose->root, motion->scale);
    }
    if (motion->scaled) {
        vector_scale(&pose->root, &pose->root, motion->scales[0]);
        pose->key = 0;
    }
}

// apply Motion.scale to the root and the file's per-part scales to marked parts
void motion_pose_scale_marked(MotionPose *pose)
{
    Motion *motion = motion_current;
    if (1.0F != motion->scale) {
        vector_scale(&pose->root, &pose->root, motion->scale);
    }
    if (motion->scaled) {
        Unit *unit = motion_current_unit;
        for (int i = 0; unit->part_count > i; i++) {
            if (motion->part_marks[i] == MOTION_PART_MARKED) {
                vector_scale(&pose->positions[i], &pose->positions[i],
                             motion->scales[i]);
            }
        }
        pose->key = 0;
    }
}

void motion_key_set_step(void)
{
    Motion *motion = motion_current;
    if (motion->key_set_pending) {
        motion->key_set_pending = 0;
        motion_key_set_start();
        return;
    }
    if (motion->key_set_ended) {
        return;
    }
    if (motion->blend_left > 0) {
        motion->blend_left--;
        return;
    }
    motion->time +=
        motion_current_unit->motion_rate * motion->rate * frame_step;
}

void motion_key_set_start(void)
{
    Motion *motion = motion_current;
    unsigned short **keys =
        motion_key_set_find(motion->key_set, motion_current_index);
    motion->time = motion->key_set_start;
    motion->key_set_ended = 0;
    int i = 0;
    do {
        motion->poses[i].key = 0;
        i++;
    } while (i < MOTION_POSES);
    if (keys) {
        if (motion->layout == MOTION_LAYOUT_LIMBS) {
            motion_tracks_start_limbs(keys);
        } else if (motion->layout == MOTION_LAYOUT_ANGLES) {
            motion_tracks_start_angles(keys);
        } else {
            motion_tracks_start_marked(keys);
        }
    } else {
        motion_current_unit->motion_state = UNIT_MOTION_ENDED;
        motion->key_set_ended = 1;
    }
}

// return null for an empty key set or a missing partner
unsigned short **motion_key_set_find(short key_set, unsigned char index)
{
    unsigned short ***table;
    if (key_set < MOTION_COMMON_FIRST) {
        // @bug logic: without a family check, objects and items that share
        // CHAR_E_RYU's numeric kind also read the player's file
        if (units[index].kind == CHAR_E_RYU) {
            table = motion_file_key_sets(units[0].motion_file);
        } else {
            table = motion_file_key_sets(units[index].motion_file);
        }
    } else if (key_set < MOTION_PARTNER_FIRST) {
#ifdef NGB_ARM64
        table = ngb::motion_key_sets(loaded_files[LOADED_COMMON_MOTIONS].data);
#else
        table = (unsigned short ***)loaded_files[LOADED_COMMON_MOTIONS].data;
#endif
        key_set -= MOTION_COMMON_FIRST;
    } else {
        if (units[index].family == UNIT_CHARACTER &&
            units[index].kind == CHAR_RYU) {
            if (key_set >= MOTION_SLOT_FIRST) {
                if (key_set < MOTION_SLOT_FIRST + MOTION_SLOT_SPAN) {
                    table = saved_game.slot_blocks[0];
                    key_set -= MOTION_SLOT_FIRST;
                } else if (key_set < MOTION_SLOT_FIRST + MOTION_SLOT_SPAN * 2) {
                    table = saved_game.slot_blocks[1];
                    key_set -= MOTION_SLOT_FIRST + MOTION_SLOT_SPAN;
                } else {
                    table = saved_game.slot_blocks[2];
                    key_set -= MOTION_SLOT_FIRST + MOTION_SLOT_SPAN * 2;
                }
                goto found;
            }
        } else if (units[index].family == UNIT_CHARACTER &&
                   units[index].kind == CHAR_E_RYU) {
            table = motion_file_key_sets(units[index].motion_file);
            // @bug memory: a missing partner-range check lets the key set index
            // go negative and read before the table
            if (key_set < MOTION_SLOT_FIRST + MOTION_SLOT_SPAN) {
                key_set -= MOTION_SLOT_FIRST;
            } else if (key_set < MOTION_SLOT_FIRST + MOTION_SLOT_SPAN * 2) {
                key_set -= MOTION_SLOT_FIRST + MOTION_SLOT_SPAN;
            } else {
                key_set -= MOTION_SLOT_FIRST + MOTION_SLOT_SPAN * 2;
            }
            goto found;
        }
        unsigned short partner = unit_partner_index(index);
        if (partner != UNITS) {
            table = motion_file_key_sets(units[partner].motion_file);
            key_set -= MOTION_PARTNER_FIRST;
        } else {
            return 0;
        }
    }
found:
    return table[key_set];
}

void motion_tracks_start_limbs(unsigned short **keys)
{
    Motion *motion = motion_current;
    track_reset_start_first(&motion->positions[LIMBS_ROOT_PLACE][0], keys[0]);
    track_reset_start_first(&motion->positions[LIMBS_ROOT_PLACE][1], keys[1]);
    track_reset_start_first(&motion->positions[LIMBS_ROOT_PLACE][2], keys[2]);
    tracks_start(motion->angles[MOTION_LIMBS_ROOT], &keys[XYZ_LISTS]);
    tracks_start(motion->angles[0], &keys[XYZ_LISTS * 2]);
    tracks_start(motion->angles[1], &keys[XYZ_LISTS * 3]);
    Track *axes = (Track *)motion->bend_axes;
    // @hack type: step through limb_key_lists by byte offset rather than
    // array index
    const char *start = &limb_key_lists[0].end;
    for (int i = 0; i < MOTION_LIMBS; i++) {
        Track *place = motion->positions[i];
        unsigned short **lists = &keys[*start];
        track_reset_start_first(&place[0], lists[0]);
        track_reset_start_first(&place[1], lists[1]);
        track_reset_start_first(&place[2], lists[2]);
        tracks_start(motion->angles[MOTION_LIMBS_FIRST_END + i],
                     &keys[*++start]);
        lists = &keys[*++start];
        track_reset_start_first(&axes[i * 2], lists[0]);
        track_reset_start_first(&axes[i * 2 + 1], lists[1]);
        start++;
    }
}

// fall back to part 0 when the first key list is null
void motion_tracks_start_angles(unsigned short **keys)
{
    Motion *motion = motion_current;
    track_reset_start_first(&motion->positions[0][0], keys[0]);
    track_reset_start_first(&motion->positions[0][1], keys[1]);
    track_reset_start_first(&motion->positions[0][2], keys[2]);
    int at = XYZ_LISTS;
    for (int i = 0; motion_current_unit->part_count > i; i++, at += XYZ_LISTS) {
        tracks_start(motion->angles[i], &keys[!keys[at] ? XYZ_LISTS : at]);
    }
}

void motion_tracks_start_marked(unsigned short **keys)
{
    Motion *motion = motion_current;
    int taken = 0;
    for (int i = 0; motion_current_unit->part_count > i; i++) {
        char mark = motion_current->part_marks[i];
        if (mark == 0) {
            tracks_start(motion->angles[i], &keys[taken * XYZ_LISTS]);
            taken++;
        } else if (mark == MOTION_PART_MARKED) {
            Track *place = motion->positions[i];
            track_reset_start_first(&place[0], keys[taken * XYZ_LISTS]);
            track_reset_start_first(&place[1], keys[taken * XYZ_LISTS + 1]);
            track_reset_start_first(&place[2], keys[taken * XYZ_LISTS + 2]);
            taken++;
            tracks_start(motion->angles[i], &keys[taken * XYZ_LISTS]);
            taken++;
        }
    }
}

// a time no more than this past a frame counts as the frame
#define BLEND_LEAST_FRACTION 0.001F

void motion_pose_update(void)
{
    float time = motion_current->time;
    int frame = (int)time;
    float t = time - (float)frame;
    int blend = 0;
    if (t > BLEND_LEAST_FRACTION) {
        blend = 1;
    } else {
        t = 0.0F;
    }
    if (motion_current->layout == MOTION_LAYOUT_LIMBS) {
        motion_pose_set_limbs(blend, frame, t);
    } else if (motion_current->layout == MOTION_LAYOUT_ANGLES) {
        motion_pose_set_angles(blend, frame, t);
    } else {
        motion_pose_set_marked(blend, frame, t);
    }
}

// sample frame or blend a fraction t toward the next frame
void motion_pose_set_limbs(int blend, int frame, float t)
{
    MotionPose *pose;
    if (blend) {
        pose = motion_pose_blend_keys_limbs(frame, t);
    } else {
        pose = motion_pose_at_limbs(frame);
    }
    motion_current->current = pose;
    if (motion_current->positions[LIMBS_ROOT_PLACE][0].state == TRACK_ENDED &&
        (int)motion_current->time >=
            motion_current->positions[LIMBS_ROOT_PLACE][0].start) {
        motion_current->key_set_ended = 1;
    }
}

// read pose from the tracks at frame, and fit it
void motion_pose_read_limbs(MotionPose *pose, int frame)
{
    pose->key = frame;
    pose->empty = 0;
    Track *place = motion_current->positions[LIMBS_ROOT_PLACE];
    tracks_values(place, frame, &pose->root.x);
    Angles *angles = pose->angles;
    Track *turns = motion_current->angles[0];
    for (int i = 0; i < MOTION_LIMBS_FIRST_END; angles++, turns += 3, i++) {
        tracks_angles(turns, frame, &angles->x);
    }
    place = motion_current->positions[0];
    Track *end_turns = motion_current->angles[MOTION_LIMBS_FIRST_END];
    Track *axis = (Track *)motion_current->bend_axes;
    for (int i = 0; i < MOTION_LIMBS;
         place += 3, end_turns += 3, axis += 2, i++) {
        tracks_values(place, frame, &pose->ends[i].x);
        tracks_angles(end_turns, frame, &pose->end_angles[i].x);
        track_seek(&axis[0], frame);
        track_seek(&axis[1], frame);
        float time = (float)frame;
        BendAxis *bend_axis = &pose->bend_axes[i];
        bend_axis->tilt =
            (int)(track_value(&axis[0], time) * TRACK_RADIANS_TO_ANGLE);
        bend_axis->turn =
            (int)(track_value(&axis[1], time) * TRACK_RADIANS_TO_ANGLE);
    }
    motion_pose_fit_limbs(pose);
}

// return the pose t of the way from frame's to the next frame's
MotionPose *motion_pose_blend_keys_limbs(int frame, float t)
{
    MotionPose *from = motion_pose_take(frame);
    if (from->key != frame) {
        motion_pose_read_limbs(from, frame);
        motion_pose_to_unit(from);
    }
    frame++;
    MotionPose *to = motion_pose_take(frame);
    if (to->key != frame) {
        motion_pose_read_limbs(to, frame);
        motion_pose_to_unit(to);
    }
    MotionPose *out = motion_current->by_age[0];
    out->key = 0;
    out->empty = 0;
    motion_pose_blend_limbs(out, from, to, t);
    return out;
}

// blend from the first pose to the second with weights 1 - t and t
void motion_pose_blend_limbs(MotionPose *out, MotionPose *from, MotionPose *to,
                             float t)
{
    float weights[2] = {1.0F - t, t};
    out->root.x = from->root.x * weights[0] + to->root.x * weights[1];
    out->root.y = from->root.y * weights[0] + to->root.y * weights[1];
    out->root.z = from->root.z * weights[0] + to->root.z * weights[1];
    for (int i = 0; i < MOTION_LIMBS_FIRST_END; i++) {
        angles_blend(weights, &out->angles[i].x, &from->angles[i].x,
                     &to->angles[i].x);
    }
    // @hack type: the x and angles of to's ends are read through a byte pointer
    // to to->angles rather than as to->positions[i].x and to->angles[i]
    const unsigned char *to_angles =
        (const unsigned char *)to + sizeof(to->positions);
    for (int i = MOTION_LIMBS_FIRST_END;
         i < MOTION_LIMBS_FIRST_END + MOTION_LIMBS; i++) {
        Vector *from_end = &from->positions[i];
        out->positions[i].x =
            from_end->x * weights[0] +
            ((const Vector *)(to_angles - sizeof(to->positions)))[i].x *
                weights[1];
        out->positions[i].y =
            from_end->y * weights[0] + to->positions[i].y * weights[1];
        out->positions[i].z =
            from_end->z * weights[0] + to->positions[i].z * weights[1];
        angles_blend(weights, &out->angles[i].x, &from->angles[i].x,
                     &((const Angles *)to_angles)[i].x);
        bend_axes_blend(weights, &out->bend_axes[i - MOTION_LIMBS_FIRST_END],
                        &from->bend_axes[i - MOTION_LIMBS_FIRST_END],
                        &to->bend_axes[i - MOTION_LIMBS_FIRST_END]);
    }
}

void motion_pose_set_angles(int blend, int frame, float t)
{
    MotionPose *pose;
    if (blend) {
        pose = motion_pose_blend_keys_angles(frame, t);
    } else {
        pose = motion_pose_at_angles(frame);
    }
    motion_current->current = pose;
    if (motion_current->positions[0][0].state == TRACK_ENDED &&
        (int)motion_current->time >= motion_current->positions[0][0].start) {
        motion_current->key_set_ended = 1;
    }
}

void motion_pose_read_angles(MotionPose *pose, int frame)
{
    pose->key = frame;
    pose->empty = 0;
    tracks_values(motion_current->positions[0], frame, &pose->root.x);
    Angles *angles = pose->angles;
    Track *turns = motion_current->angles[0];
    for (int i = 0; motion_current_unit->part_count > i;
         angles++, turns += 3, i++) {
        tracks_angles(turns, frame, &angles->x);
    }
    motion_pose_scale_angles(pose);
}

MotionPose *motion_pose_blend_keys_angles(int frame, float t)
{
    MotionPose *from = motion_pose_take(frame);
    if (from->key != frame) {
        motion_pose_read_angles(from, frame);
        motion_pose_to_unit(from);
    }
    frame++;
    MotionPose *to = motion_pose_take(frame);
    if (to->key != frame) {
        motion_pose_read_angles(to, frame);
        motion_pose_to_unit(to);
    }
    MotionPose *out = motion_current->by_age[0];
    out->key = 0;
    out->empty = 0;
    motion_pose_blend_angles(out, from, to, t);
    return out;
}

void motion_pose_blend_angles(MotionPose *out, MotionPose *from, MotionPose *to,
                              float t)
{
    float weights[2] = {1.0F - t, t};
    out->root.x = from->root.x * weights[0] + to->root.x * weights[1];
    out->root.y = from->root.y * weights[0] + to->root.y * weights[1];
    out->root.z = from->root.z * weights[0] + to->root.z * weights[1];
    for (int i = 0; motion_current_unit->part_count > i; i++) {
        angles_blend(weights, &out->angles[i].x, &from->angles[i].x,
                     &to->angles[i].x);
    }
}

void motion_pose_set_marked(int blend, int frame, float t)
{
    MotionPose *pose;
    if (blend) {
        pose = motion_pose_blend_keys_marked(frame, t);
    } else {
        pose = motion_pose_at_marked(frame);
    }
    motion_current->current = pose;
    // @bug logic: if part 0 is unmarked, its track never starts. stale data
    // from another file or a zeroed track (TRACK_ENDED at frame 0) can end this
    // key set immediately
    if (motion_current->positions[0][0].state == TRACK_ENDED &&
        (int)motion_current->time >= motion_current->positions[0][0].start) {
        motion_current->key_set_ended = 1;
    }
}

void motion_pose_read_marked(MotionPose *pose, int frame)
{
    pose->key = frame;
    pose->empty = 0;
    Track *turns = motion_current->angles[0];
    Track *places = motion_current->positions[0];
    Vector *place = pose->positions;
    Angles *angles = pose->angles;
    for (int i = 0; motion_current_unit->part_count > i;
         turns += 3, places += 3, place++, angles++, i++) {
        if (motion_current->part_marks[i] == MOTION_PART_MARKED) {
            tracks_values(places, frame, &place->x);
        }
        tracks_angles(turns, frame, &angles->x);
    }
    motion_pose_scale_marked(pose);
}

MotionPose *motion_pose_blend_keys_marked(int frame, float t)
{
    MotionPose *from = motion_pose_take(frame);
    if (from->key != frame) {
        motion_pose_read_marked(from, frame);
        motion_pose_to_unit(from);
    }
    frame++;
    MotionPose *to = motion_pose_take(frame);
    if (to->key != frame) {
        motion_pose_read_marked(to, frame);
        motion_pose_to_unit(to);
    }
    MotionPose *out = motion_current->by_age[0];
    out->key = 0;
    out->empty = 0;
    motion_pose_blend_marked(out, from, to, t);
    return out;
}

void motion_pose_blend_marked(MotionPose *out, MotionPose *from, MotionPose *to,
                              float t)
{
    float weights[2];
    blend_weights(weights, t);
    for (int i = 0; motion_current_unit->part_count > i; i++) {
        if (motion_current->part_marks[i] == MOTION_PART_MARKED) {
            out->positions[i].x = from->positions[i].x * weights[0] +
                                  to->positions[i].x * weights[1];
            out->positions[i].y = to->positions[i].y * weights[1] +
                                  from->positions[i].y * weights[0];
            out->positions[i].z = to->positions[i].z * weights[1] +
                                  from->positions[i].z * weights[0];
        }
        angles_blend(weights, &out->angles[i].x, &from->angles[i].x,
                     &to->angles[i].x);
    }
}

// subtract root_offset from the local pose. the unit has already moved by that
// amount
void motion_pose_to_unit(MotionPose *pose)
{
    Unit *unit = motion_current_unit;
    pose->root.x -= unit->root_offset[0];
    pose->root.y -= unit->root_offset[1];
    pose->root.z -= unit->root_offset[2];
    if (motion_current->layout == MOTION_LAYOUT_LIMBS) {
        int i = 0;
        do {
            pose->ends[i].x -= unit->root_offset[0];
            pose->ends[i].y -= unit->root_offset[1];
            pose->ends[i].z -= unit->root_offset[2];
            i++;
        } while (i < MOTION_LIMBS);
    }
}

// add back what motion_pose_to_unit takes off
void motion_pose_from_unit(MotionPose *pose)
{
    Unit *unit = motion_current_unit;
    pose->root.x += unit->root_offset[0];
    pose->root.y += unit->root_offset[1];
    pose->root.z += unit->root_offset[2];
    if (motion_current->layout == MOTION_LAYOUT_LIMBS) {
        int i = 0;
        do {
            pose->ends[i].x += unit->root_offset[0];
            pose->ends[i].y += unit->root_offset[1];
            pose->ends[i].z += unit->root_offset[2];
            i++;
        } while (i < MOTION_LIMBS);
    }
}

void motion_blend_start(void)
{
    Motion *motion = motion_current;
    motion->blend_length = (float)motion->blend_left + 1.0F;
    // @bug logic: the current pose was scaled as it was read, and takes the
    // motion's scales or its fit a second time here. so the blend starts from a
    // pose the unit wasn't in, unless every scale is 1
    if (motion->layout == MOTION_LAYOUT_LIMBS) {
        motion_pose_fit_limbs(motion->current);
    } else if (motion->layout == MOTION_LAYOUT_ANGLES) {
        motion_pose_scale_angles(motion->current);
    } else if (motion->layout == MOTION_LAYOUT_MARKED) {
        motion_pose_scale_marked(motion->current);
    }
    MotionPose *pose = motion->current;
    if (pose != motion->by_age[2]) {
        motion->by_age[0] = motion->by_age[1];
        motion->by_age[1] = motion->by_age[2];
        motion->by_age[2] = pose;
    }
    Unit *unit = motion_current_unit;
    // @hack link: the double parentheses around each difference keep the game
    // code for matrix_rotate_z, which the link puts in line in the second loop
    // over the limbs below. the differences themselves need no parentheses
    float x = ((unit->position[0] - unit->position_before[0]));
    float y = ((unit->position[1] - unit->position_before[1]));
    float z = ((unit->position[2] - unit->position_before[2]));
    matrix_load_base();
    matrix_translate_xyz_inline(x, y, z);
    matrix_copy_rotation(matrix_current.m, unit->matrices[0].m);
    matrix_invert_rigid();
    matrix_product(&matrix_current, &unit->matrices[1], &matrix_current);
    // from the unit's own space in the step before to its own space now
    __declspec(align(16)) Matrix carried;
    __declspec(align(16)) Matrix turned;
    matrix_copy_inline(&carried, &matrix_current);
    matrix_current_transform_point_in_place(&pose->root.x);
    short root;
    if (motion->layout == MOTION_LAYOUT_LIMBS) {
        for (int i = 0; i < MOTION_LIMBS; i++) {
            matrix_current_transform_point_in_place(&pose->ends[i].x);
        }
        root = MOTION_LIMBS_ROOT;
    } else if (motion->layout == MOTION_LAYOUT_ANGLES) {
        root = 0;
    } else if (motion->layout == MOTION_LAYOUT_MARKED) {
        root = 0;
    }
    matrix_rotate_z(pose->angles[root].z);
    matrix_rotate_y(pose->angles[root].y);
    matrix_rotate_x(pose->angles[root].x);
    Matrix *base = &matrix_base;
    matrix_current.m[12] = base->m[12];
    matrix_current.m[13] = base->m[13];
    matrix_current.m[14] = base->m[14];
    matrix_copy_inline(&turned, &matrix_current);
    matrix_angle_units_wrapped(&pose->angles[root].x, &turned);
    if (motion->layout == MOTION_LAYOUT_LIMBS) {
        for (int i = 0; i < MOTION_LIMBS; i++) {
            matrix_load(&carried);
            matrix_rotate_z(pose->end_angles[i].z);
            matrix_rotate_y(pose->end_angles[i].y);
            matrix_rotate_x(pose->end_angles[i].x);
            matrix_current.m[12] = base->m[12];
            matrix_current.m[13] = base->m[13];
            matrix_current.m[14] = base->m[14];
            matrix_copy_inline(&turned, &matrix_current);
            matrix_angle_units_wrapped(&pose->end_angles[i].x, &turned);
            {
                Vector ahead;
                Vector axis;
                float tilt;
                float turn;
                ahead.y = 0.0F;
                ahead.x = 0.0F;
                ahead.z = 1.0F;
                matrix_load(&carried);
                matrix_rotate_y(pose->bend_axes[i].turn);
                matrix_rotate_x(pose->bend_axes[i].tilt);
                // @bug logic: transforming the direction ahead as a point adds
                // the inverse of the unit's last movement. this tilts the bend
                // axes away from that movement
                matrix_transform_point(&matrix_current, &axis.x, &ahead.x);
                vector_turn_and_tilt(&ahead, &axis, &tilt, &turn);
                pose->bend_axes[i].tilt =
                    angle_from_radians_by_reciprocal(tilt);
                pose->bend_axes[i].turn =
                    angle_from_radians_by_reciprocal(turn);
            }
        }
    }
    pose = motion->by_age[1];
    int frame = (int)motion->time;
    // @hack redundant: motion set again from motion_current after each read
    if (motion->layout == MOTION_LAYOUT_LIMBS) {
        motion_pose_read_limbs(pose, frame);
        motion = motion_current;
        if (motion->held_end) {
            motion_current_unit->held_end_state = MOTION_HELD_END_HOLDING;
            MotionPose *last = motion->by_age[2];
            MotionPose *next = motion->by_age[1];
            unsigned char held = motion->held_end - 1;
            // align next to last before restoring root_offset to last. the
            // pinned endpoints end up separated by its x and z components
            float dx = next->ends[held].x - last->ends[held].x;
            float dz = next->ends[held].z - last->ends[held].z;
            next->root.x -= dx;
            next->root.z -= dz;
            int i = 0;
            do {
                if (held == i) {
                    next->ends[i].x = last->ends[held].x;
                    next->ends[i].z = last->ends[held].z;
                } else {
                    next->ends[i].x -= dx;
                    next->ends[i].z -= dz;
                }
                i++;
            } while (i < MOTION_LIMBS);
        }
    } else if (motion->layout == MOTION_LAYOUT_ANGLES) {
        motion_pose_read_angles(pose, frame);
        motion = motion_current;
    } else if (motion->layout == MOTION_LAYOUT_MARKED) {
        motion_pose_read_marked(pose, frame);
        motion = motion_current;
    }
    pose->key = 0;
    // keep root_offset in both poses. motion_blend_step subtracts it from the
    // result
    motion_pose_from_unit(motion->by_age[2]);
}

void motion_blend_step(void)
{
    Motion *motion = motion_current;
    MotionPose *out = motion->by_age[0];
    out->key = 0;
    motion->current = out;
    float t = (float)motion->blend_left / motion->blend_length;
    if (motion->layout == MOTION_LAYOUT_LIMBS) {
        motion_pose_blend_limbs(out, motion->by_age[1], motion->by_age[2], t);
    } else if (motion->layout == MOTION_LAYOUT_ANGLES) {
        motion_pose_blend_angles(out, motion->by_age[1], motion->by_age[2], t);
    } else {
        motion_pose_blend_marked(out, motion->by_age[1], motion->by_age[2], t);
    }
    motion_pose_to_unit(out);
}

// return the cached pose for frame or the least recently used slot to fill.
// mark the returned slot most recently used
MotionPose *motion_pose_take(int frame)
{
    Motion *motion = motion_current;
    if (frame == motion->by_age[2]->key) {
        return motion->by_age[2];
    }
    if (frame == motion->by_age[1]->key) {
        MotionPose *pose = motion->by_age[1];
        motion->by_age[1] = motion->by_age[2];
        motion->by_age[2] = pose;
    } else {
        MotionPose *pose = motion->by_age[0];
        motion->by_age[0] = motion->by_age[1];
        motion->by_age[1] = motion->by_age[2];
        motion->by_age[2] = pose;
    }
    return motion->by_age[2];
}

// apply weights[1] of the relative rotation to the starting orientation. return
// angles in [0, ANGLE_TURN) and leave the current matrix changed
void angles_blend(const float *weights, int *out, const int *from,
                  const int *to)
{
    matrix_load_base();
    matrix_rotate_z(from[2]);
    matrix_rotate_y(from[1]);
    matrix_rotate_x(from[0]);
    matrix_push(0);
    matrix_transpose(&matrix_current, &matrix_current);
    matrix_rotate_z(to[2]);
    matrix_rotate_y(to[1]);
    matrix_rotate_x(to[0]);
    matrix_copy_inline(&motion_scratch_matrix, &matrix_current);
    float radians_x =
        atan2(motion_scratch_matrix.m[6], motion_scratch_matrix.m[10]);
    int x = (int)(radians_x * RADIANS_TO_ANGLE) & (ANGLE_TURN - 1);
    float radians_y =
        atan2(motion_scratch_matrix.m[2],
              sqrt(motion_scratch_matrix.m[0] * motion_scratch_matrix.m[0] +
                   motion_scratch_matrix.m[1] * motion_scratch_matrix.m[1]));
    int y = (int)(radians_y * -RADIANS_TO_ANGLE) & (ANGLE_TURN - 1);
    float radians_z =
        atan2(motion_scratch_matrix.m[1], motion_scratch_matrix.m[0]);
    int z = (int)(radians_z * RADIANS_TO_ANGLE) & (ANGLE_TURN - 1);
    matrix_pop(1);
    int other_x = (x - ANGLE_HALF_TURN) & (ANGLE_TURN - 1);
    int other_y = (-ANGLE_HALF_TURN - y) & (ANGLE_TURN - 1);
    int other_z = (z - ANGLE_HALF_TURN) & (ANGLE_TURN - 1);
    // longer is the sum of the angle sizes in the first set minus the sum for
    // the other set, with each angle within a half turn of 0. x and other_x
    // lie a half turn apart, so one test gives both signs. the same holds for
    // z and other_z
    int longer;
    if (x < ANGLE_HALF_TURN) {
        other_x -= ANGLE_TURN;
        longer = other_x + x;
    } else {
        x -= ANGLE_TURN;
        longer = -(other_x + x);
    }
    if (z < ANGLE_HALF_TURN) {
        other_z -= ANGLE_TURN;
        longer += other_z + z;
    } else {
        z -= ANGLE_TURN;
        longer -= other_z + z;
    }
    if (y < ANGLE_HALF_TURN) {
        longer += y;
    } else {
        y -= ANGLE_TURN;
        longer -= y;
    }
    if (other_y < ANGLE_HALF_TURN) {
        longer -= other_y;
    } else {
        other_y -= ANGLE_TURN;
        longer += other_y;
    }
    if (longer > 0) {
        x = other_x;
        y = other_y;
        z = other_z;
    }
    float t = weights[1];
    matrix_rotate_z((int)(z * t));
    matrix_rotate_y((int)(y * t));
    matrix_rotate_x((int)(x * t));
    matrix_copy_inline(&motion_scratch_matrix, &matrix_current);
    // @hack type: promote the float sum to double
    float length =
        sqrt((double)(motion_scratch_matrix.m[0] * motion_scratch_matrix.m[0] +
                      motion_scratch_matrix.m[1] * motion_scratch_matrix.m[1]));
    out[0] =
        (int)(atan2(motion_scratch_matrix.m[6], motion_scratch_matrix.m[10]) *
              RADIANS_TO_ANGLE) &
        (ANGLE_TURN - 1);
    out[1] =
        (int)(atan2(motion_scratch_matrix.m[2], length) * -RADIANS_TO_ANGLE) &
        (ANGLE_TURN - 1);
    out[2] =
        (int)(atan2(motion_scratch_matrix.m[1], motion_scratch_matrix.m[0]) *
              RADIANS_TO_ANGLE) &
        (ANGLE_TURN - 1);
}

// set out to the angles of matrix's turn, each from 0 to ANGLE_TURN - 1, with y
// within a quarter turn of 0. the current matrix is changed
void matrix_angle_units_wrapped(int *out, const Matrix *matrix)
{
    matrix_load_base();
    matrix_transpose(&matrix_current, &matrix_current);
    matrix_product(&matrix_current, matrix, &matrix_current);
    matrix_copy_inline(&motion_scratch_matrix, &matrix_current);
    int x =
        (int)(atan2(motion_scratch_matrix.m[6], motion_scratch_matrix.m[10]) *
              RADIANS_TO_ANGLE) &
        (ANGLE_TURN - 1);
    int y = (int)(atan2(motion_scratch_matrix.m[2],
                        sqrt(motion_scratch_matrix.m[0] *
                                 motion_scratch_matrix.m[0] +
                             motion_scratch_matrix.m[1] *
                                 motion_scratch_matrix.m[1])) *
                  -RADIANS_TO_ANGLE) &
            (ANGLE_TURN - 1);
    int z =
        (int)(atan2(motion_scratch_matrix.m[1], motion_scratch_matrix.m[0]) *
              RADIANS_TO_ANGLE) &
        (ANGLE_TURN - 1);
    int other_x = (x - ANGLE_HALF_TURN) & (ANGLE_TURN - 1);
    int other_y = (-ANGLE_HALF_TURN - y) & (ANGLE_TURN - 1);
    int other_z = (z - ANGLE_HALF_TURN) & (ANGLE_TURN - 1);
    int longer;
    if (x < ANGLE_HALF_TURN) {
        other_x -= ANGLE_TURN;
        longer = other_x + x;
    } else {
        x -= ANGLE_TURN;
        longer = -(other_x + x);
    }
    if (z < ANGLE_HALF_TURN) {
        other_z -= ANGLE_TURN;
        longer += other_z + z;
    } else {
        z -= ANGLE_TURN;
        longer -= other_z + z;
    }
    if (y < ANGLE_HALF_TURN) {
        longer += y;
    } else {
        y -= ANGLE_TURN;
        longer -= y;
    }
    if (other_y < ANGLE_HALF_TURN) {
        longer -= other_y;
    } else {
        other_y -= ANGLE_TURN;
        longer += other_y;
    }
    // both choices produce the same rotation. converting back from the matrix
    // loses the distinction
    if (longer > 0) {
        x = other_x;
        y = other_y;
        z = other_z;
    }
    matrix_load_base();
    matrix_rotate_z(z);
    matrix_rotate_y(y);
    matrix_rotate_x(x);
    matrix_copy_inline(&motion_scratch_matrix, &matrix_current);
    // @hack type: promote the float sum to double
    float length =
        sqrt((double)(motion_scratch_matrix.m[0] * motion_scratch_matrix.m[0] +
                      motion_scratch_matrix.m[1] * motion_scratch_matrix.m[1]));
    out[0] =
        (int)(atan2(motion_scratch_matrix.m[6], motion_scratch_matrix.m[10]) *
              RADIANS_TO_ANGLE) &
        (ANGLE_TURN - 1);
    out[1] =
        (int)(atan2(motion_scratch_matrix.m[2], length) * -RADIANS_TO_ANGLE) &
        (ANGLE_TURN - 1);
    out[2] =
        (int)(atan2(motion_scratch_matrix.m[1], motion_scratch_matrix.m[0]) *
              RADIANS_TO_ANGLE) &
        (ANGLE_TURN - 1);
}

// align the output axis with the weighted sum of the two input axes
void bend_axes_blend(const float *weights, BendAxis *out, const BendAxis *from,
                     const BendAxis *to)
{
    Vector sum;
    Vector other;
    float level = cos(angle_radians(from->tilt)) * weights[0];
    sum.x = sin(angle_radians(from->turn)) * level;
    sum.y = -(sin(angle_radians(from->tilt)) * weights[0]);
    sum.z = cos(angle_radians(from->turn)) * level;
    level = cos(angle_radians(to->tilt)) * weights[1];
    other.x = sin(angle_radians(to->turn)) * level;
    other.y = -(sin(angle_radians(to->tilt)) * weights[1]);
    other.z = cos(angle_radians(to->turn)) * level;
    sum.x += other.x;
    sum.y += other.y;
    sum.z += other.z;
    out->tilt = (int)(atan2(-sum.y, sqrt(sum.x * sum.x + sum.z * sum.z)) *
                      RADIANS_TO_ANGLE);
    out->turn = (int)(atan2(sum.x, sum.z) * RADIANS_TO_ANGLE);
}
