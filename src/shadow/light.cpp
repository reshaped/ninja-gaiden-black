#include <d3d8.h>
#include <d3d8types.h>
#include <math.h>
#include <string.h>
#include <xgraphics.h>
#include "character/move.h"
#include "character/query.h"
#include "collision/probe.h"
#include "game/play.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/box.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "scene/scene.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "stage/piece.h"
#include "stage/stage.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define DEPTH_TEXEL_BYTES 4

// the turn that puts the light in line with the player's facing, for
// shadow_direction_aim. the tilt decides whether it shines along the facing or
// against it. facing_turn is the turn from the facing to +z, in radians
static inline int facing_light_turn(float facing_turn)
{
    // @hack type: route the product through a double. angle could take it
    // directly as a float
    double product = facing_turn * ANGLE_TURN;
    float angle = product;
    angle *= 1.0F / TURN_RADIANS;
    return ((int)angle - ANGLE_QUARTER_TURN) & (ANGLE_TURN - 1);
}

static inline bool unit_is_wire_hit(Unit *unit)
{
    if (unit->family != UNIT_OBJECT) {
        return false;
    }
    unsigned short kind = unit->kind;
    return kind == SOBJ_GL_WIRE_HIT_P || kind == SOBJ_GL_WIRE_HIT_1 ||
           kind == SOBJ_GL_WIRE_HIT_4;
}

Vector shadow_direction_from;
Vector shadow_direction_before_scene;
Vector ground_probe_to;
Vector shadow_direction_to;

// direction before shadow_direction_follow last changed it. blend back here
Vector shadow_direction_before_follow;

D3DSurface caster_color_surface;
Vector ground_probe_from;

// next move class when the light last followed the player's move
int shadow_follow_next_class = 0;

void stage_shadow_rules_set(Stage *stage, unsigned short *rules,
                            unsigned char buffer)
{
    stage_shadow_rules[stage - stages][buffer] = rules;
}

void shadow_rule_slot_probe(Unit *unit, int buffer)
{
    // @hack redundant: copy the probe ends into from and to. the call can use
    // ground_probe_from and ground_probe_to directly
    Vector from;
    Vector to;
    unsigned char stage;
    unsigned char piece;
    vector_copy(&from, &ground_probe_from);
    vector_copy(&to, &ground_probe_to);
    if (probe_segment_stage_piece(unit, &from.x, &to.x, &stage, &piece, 0, 0, 0,
                                  0)) {
        shadow_rule_slot_stages[buffer] = stage;
        shadow_rule_slot_keys[buffer] = stages[stage].pieces[piece].mesh;
    } else {
        shadow_rule_slot_stages[buffer] = STAGE_NONE;
        shadow_rule_slot_keys[buffer] = 0;
    }
}

int shadow_rule_allows(int buffer, int stage_id, int mesh)
{
    unsigned short stage = shadow_rule_slot_stages[buffer];
    unsigned short own_key = shadow_rule_slot_keys[buffer];
    int done = 0;
    int section = LIGHT_RULE_NO_SECTION;
    int result = 1;
    int listed = 0;
    if (stage != STAGE_NONE) {
        unsigned short *rule = stage_shadow_rules[stage][buffer];
        if (own_key != mesh && rule) {
            while (*rule != LIGHT_RULE_END) {
                switch (*rule) {
                case LIGHT_RULE_ONLY:
                    if (section == LIGHT_RULE_NO_SECTION) {
                        if (rule[1] == own_key) {
                            section = LIGHT_RULE_ONLY;
                        }
                    } else {
                        done = 1;
                    }
                    break;
                case LIGHT_RULE_EXCEPT:
                    if (section == LIGHT_RULE_NO_SECTION) {
                        if (rule[1] == own_key) {
                            section = LIGHT_RULE_EXCEPT;
                        }
                    } else {
                        done = 1;
                    }
                    break;
                case LIGHT_RULE_NEVER:
                    if (rule[1] == mesh) {
                        result = 0;
                        done = 1;
                    }
                    break;
                default:
                    if (section == LIGHT_RULE_ONLY) {
                        if (*rule == stage_id && rule[1] == mesh) {
                            done = 1;
                            listed = 1;
                        }
                    } else if (section == LIGHT_RULE_EXCEPT) {
                        if (*rule == stage_id && rule[1] == mesh) {
                            result = 0;
                            done = 1;
                        }
                    }
                    break;
                }
                rule += 2;
                if (done) {
                    break;
                }
            }
            if (section == LIGHT_RULE_ONLY && !listed) {
                result = 0;
            }
        }
    }
    return result;
}

void caster_shadow_texture_set(D3DTexture *texture)
{
    caster_shadow_texture = texture;
    // @bug memory: each call leaks level and its texture reference. failed
    // allocation leaves a null pointer for the next read
    D3DSurface *level = D3DTexture_GetSurfaceLevel2_inline(texture, 0);
    D3DSURFACE_DESC description;
    D3DTexture_GetLevelDesc(caster_shadow_texture, 0, &description);
    XGSetTextureHeader(description.Width, description.Height, 1,
                       D3DFMT_LIN_D24S8, caster_shadow_texture, level->Data,
                       description.Width * DEPTH_TEXEL_BYTES);
    // @hack redundant: XGSetSurfaceHeader fills the entire header
    memset(&caster_color_surface, 0, sizeof(caster_color_surface));
    XGSetSurfaceHeader(description.Width, description.Height, D3DFMT_LIN_R5G6B5,
                       &caster_color_surface, 0, 0);
    caster_color_target = &caster_color_surface;
}

void focus_shadow_texture_set(D3DTexture *texture)
{
    focus_shadow_texture = texture;
    // @bug memory: each call leaks level and its texture reference. failed
    // allocation leaves a null pointer for the next read
    D3DSurface *level = D3DTexture_GetSurfaceLevel2_inline(texture, 0);
    D3DSURFACE_DESC description;
    D3DTexture_GetLevelDesc(focus_shadow_texture, 0, &description);
    XGSetTextureHeader(description.Width, description.Height, 1,
                       D3DFMT_LIN_D24S8, focus_shadow_texture, level->Data,
                       description.Width * DEPTH_TEXEL_BYTES);
    // @hack redundant: XGSetSurfaceHeader fills the entire header
    memset(&focus_color_surface, 0, sizeof(focus_color_surface));
    XGSetSurfaceHeader(description.Width, description.Height, D3DFMT_LIN_R5G6B5,
                       &focus_color_surface, 0, 0);
    focus_color_target = &focus_color_surface;
}

void stage_shadow_boxes_set(Stage *stage, const TurnedBox *boxes)
{
    stage_shadow_boxes[stage - stages] = boxes;
}

#define BOXES_END (-1.0F)

int unit_outside_shadow_boxes(Unit *unit)
{
    int outside = 1;
    unsigned int stage;
    for (stage = 0; stage < STAGES; stage++) {
        if (stages[stage].id == unit->stage) {
            break;
        }
    }
    if (stage == STAGES) {
        return 1;
    }
    const TurnedBox *box = stage_shadow_boxes[stage];
    if (box && unit->family == UNIT_CHARACTER) {
        Vector point;
        Vector offset;
        Vector turned;
        const float *position = unit->position;
        point_transform_inline(&point.x, position,
                               &map_frames[map_frame_current].from_world);
        while (box->size[0] != BOXES_END) {
            float angle_x = box->angles[0];
            float angle_y = box->angles[1];
            float angle_z = box->angles[2];
            struct {
                Vector unused, size;
            } bounds;
            bounds.size.x = box->size[0];
            bounds.size.y = box->size[1];
            bounds.size.z = box->size[2];
            point_set(&offset, point.x - box->corner[0],
                      point.y - box->corner[1], point.z - box->corner[2]);
            matrix_push_base_inline();
            matrix_rotate_y(angle_from_degrees_by_reciprocal(angle_y));
            matrix_rotate_x(angle_from_degrees_by_reciprocal(angle_x));
            matrix_rotate_z(angle_from_degrees_by_reciprocal(angle_z));
            matrix_invert_rigid();
            matrix_transform_direction(&matrix_current, &turned.x, &offset.x);
            matrix_stack_pop();
            // @bug logic: the far faces use unrotated map coordinates. a
            // rotated box can reject points inside it or accept points outside
            if (!(offset.x > bounds.size.x || 0.0F > turned.x ||
                  offset.y > bounds.size.y || 0.0F > turned.y ||
                  offset.z > bounds.size.z || 0.0F > turned.z)) {
                outside = 0;
                break;
            }
            box++;
        }
    }
    return outside;
}

void shadow_direction_set(int tilt, int turn)
{
    // level_radians is the direction's turn from +z toward +x, a quarter turn
    // less than turn
    const int &tilt_angle = tilt & (ANGLE_TURN - 1);
    const int &opposite_angle = (turn + ANGLE_QUARTER_TURN) & (ANGLE_TURN - 1);
    float level_radians = angle_radians(opposite_angle - ANGLE_HALF_TURN);
    float tilt_radians = angle_radians(tilt_angle);
    float tilt_cosine = cos(tilt_radians);
    shadow_direction.x = sin(level_radians) * tilt_cosine;
    shadow_direction.y = -sin(tilt_radians);
    shadow_direction.z = cos(level_radians) * tilt_cosine;
    matrix_transform_direction(&map_frames[map_frame_current].to_world,
                               &shadow_direction.x, &shadow_direction.x);
}

void shadow_direction_aim(int tilt, int turn, unsigned int steps)
{
    if (!steps) {
        // @bug logic: a zero-step change applies the map rotation to an already
        // world-space direction from action_shadow_direction_aim
        shadow_direction_set(tilt, turn);
        return;
    }
    shadow_direction_blending = 1;
    shadow_direction_steps = steps;
    shadow_direction_steps_left = steps;
    vector_copy3(&shadow_direction_from, &shadow_direction);
    const int &tilt_angle = tilt & (ANGLE_TURN - 1);
    const int &opposite_angle = (turn + ANGLE_QUARTER_TURN) & (ANGLE_TURN - 1);
    float level_radians = angle_radians(opposite_angle - ANGLE_HALF_TURN);
    float tilt_radians = angle_radians(tilt_angle);
    float tilt_cosine = cos(tilt_radians);
    shadow_direction_to.x = sin(level_radians) * tilt_cosine;
    shadow_direction_to.y = -sin(tilt_radians);
    shadow_direction_to.z = cos(level_radians) * tilt_cosine;
    // @bug logic: rotation affects the current light instead of the target. the
    // first blend step undoes it
    matrix_transform_direction(&map_frames[map_frame_current].to_world,
                               &shadow_direction.x, &shadow_direction.x);
}

void shadow_direction_blend_step(void)
{
    float from_share =
        (float)shadow_direction_steps_left / (float)shadow_direction_steps;
    float to_share = 1.0F - from_share;
    shadow_direction.x =
        shadow_direction_to.x * to_share + shadow_direction_from.x * from_share;
    shadow_direction.y =
        shadow_direction_to.y * to_share + shadow_direction_from.y * from_share;
    shadow_direction.z =
        shadow_direction_to.z * to_share + shadow_direction_from.z * from_share;
    if (!world_paused) {
        if (shadow_direction_steps_left == 0) {
            shadow_direction_blending = 0;
        } else {
            shadow_direction_steps_left--;
        }
    }
}

// the light is aimed by the player's facing as the first motion starts, and
// blends back as the second ends
#define AIMED_MOTION_FIRST 0x352
#define AIMED_MOTION_SECOND 0x353
#define GROUND_PROBE_RISE 0.5F
#define GROUND_PROBE_DEPTH 3.0F
#define GROUND_PROBE_DROP 1.0F
// a quarter turn is straight down. past it the light shines along the player's
// facing, and short of it against the facing
#define AIM_TILT_ALONG 0x6800
#define AIM_TILT_AGAINST 0x3f00

void shadow_direction_follow(void)
{
    int handled = 0;
    if (units[0].carrier != UNIT_NONE) {
        Unit *carrier = &units[units[0].carrier];
        if (carrier->family == UNIT_OBJECT && carrier->kind == SOBJ_POLE_HIT) {
            if (units[0].carrier_before_last == UNIT_NONE) {
                shadow_fade_start(5, SHADOW_FADE_FOREVER, SHADOW_FADE_FOREVER);
            }
            handled = 1;
        }
    } else if (units[0].carrier_before_last != UNIT_NONE) {
        Unit *carrier = &units[units[0].carrier_before_last];
        if (carrier->family == UNIT_OBJECT && carrier->kind == SOBJ_POLE_HIT) {
            shadow_fade_start(0, 0, 5);
            handled = 1;
        }
    }
    if (units[0].motion != AIMED_MOTION_FIRST) {
        if (units[0].motion == AIMED_MOTION_SECOND) {
            handled = 1;
        } else if (units[0].motion_before_last == AIMED_MOTION_SECOND) {
            vector_copy3(&shadow_direction_from, &shadow_direction);
            shadow_direction_blending = 1;
            shadow_direction_steps = 20;
            shadow_direction_steps_left = 20;
            vector_copy3(&shadow_direction_to, &shadow_direction_before_follow);
            shadow_fade_start(5, 10, 5);
            handled = 1;
        }
    } else {
        if (units[0].motion_before_last != AIMED_MOTION_FIRST) {
            vector_copy3(&shadow_direction_before_follow, &shadow_direction);
            matrix_stack_push();
            Vector forward;
            vector_set(&forward, 0.0F, 0.0F, 1.0F, 1.0F);
            Vector facing;
            vector_set(&facing, 0.0F, 0.0F, 1.0F, 1.0F);
            matrix_load_at(units[0].matrices, units[0].position);
            matrix_current_transform_direction_in_place(&facing.x);
            vector_normalize(&facing, &facing);
            float facing_tilt;
            float facing_turn;
            vector_turn_and_tilt(&forward, &facing, &facing_tilt, &facing_turn);
            matrix_pop(1);
            shadow_direction_aim(AIM_TILT_ALONG, facing_light_turn(facing_turn),
                                 30);
            shadow_fade_start(5, 10, 15);
        }
        handled = 1;
    }
    if (units[0].carrier != UNIT_NONE) {
        if (unit_is_wire_hit(&units[units[0].carrier])) {
            if (units[0].carrier_before_last == UNIT_NONE) {
                vector_copy3(&shadow_direction_before_follow,
                             &shadow_direction);
                matrix_stack_push();
                Vector forward;
                vector_set(&forward, 0.0F, 0.0F, 1.0F, 1.0F);
                Vector facing;
                vector_set(&facing, 0.0F, 0.0F, 1.0F, 1.0F);
                matrix_load_at(units[0].matrices, units[0].position);
                matrix_current_transform_direction_in_place(&facing.x);
                vector_normalize(&facing, &facing);
                float facing_tilt;
                float facing_turn;
                vector_turn_and_tilt(&forward, &facing, &facing_tilt,
                                     &facing_turn);
                matrix_pop(1);
                shadow_direction_aim(AIM_TILT_AGAINST,
                                     facing_light_turn(facing_turn), 10);
            }
            handled = 1;
        }
    } else if (units[0].carrier_before_last != UNIT_NONE) {
        if (unit_is_wire_hit(&units[units[0].carrier_before_last])) {
            vector_copy3(&shadow_direction_from, &shadow_direction);
            shadow_direction_blending = 1;
            shadow_direction_steps = 10;
            shadow_direction_steps_left = 10;
            vector_copy3(&shadow_direction_to, &shadow_direction_before_follow);
            handled = 1;
        }
    }
    if (!handled) {
        int next_class = unit_move_next_class(&units[0], units[0].move);
        if (next_class == MOVE_CLASS_HOLD_TARGET) {
            if (shadow_follow_next_class != MOVE_CLASS_HOLD_TARGET) {
                vector_copy3(&shadow_direction_before_follow,
                             &shadow_direction);
                matrix_stack_push();
                Vector forward;
                forward.x = 0.0F;
                forward.y = 0.0F;
                forward.z = 1.0F;
                forward.w = 1.0F;
                Vector facing;
                facing.x = 0.0F;
                facing.y = 0.0F;
                facing.z = 1.0F;
                facing.w = 1.0F;
                matrix_load_at(units[0].matrices, units[0].position);
                matrix_current_transform_direction_in_place(&facing.x);
                vector_normalize(&facing, &facing);
                float facing_tilt;
                float facing_turn;
                vector_turn_and_tilt(&forward, &facing, &facing_tilt,
                                     &facing_turn);
                matrix_pop(1);
                shadow_direction_aim(AIM_TILT_ALONG,
                                     facing_light_turn(facing_turn), 25);
                shadow_fade_start(5, 15, 5);
            }
        } else if (shadow_follow_next_class == MOVE_CLASS_HOLD_TARGET) {
            vector_copy3(&shadow_direction_from, &shadow_direction);
            shadow_direction_blending = 1;
            shadow_direction_steps = 25;
            shadow_direction_steps_left = 25;
            vector_copy3(&shadow_direction_to, &shadow_direction_before_follow);
            shadow_fade_start(5, 15, 5);
        }
        shadow_follow_next_class = next_class;
    }
    if (units[0].move_class == MOVE_CLASS_HOLD_TARGET) {
        Vector facing;
        facing.x = 0.0F;
        facing.y = 0.0F;
        facing.z = 1.0F;
        facing.w = 1.0F;
        int next_class = unit_move_next_class(&units[0], units[0].move);
        matrix_push_base();
        // @hack redundant: translation has no effect on directions
        matrix_translate(units[0].position);
        matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                 units[0].matrices[0].m);
        matrix_transform_direction(&matrix_current, &facing.x, &facing.x);
        vector_normalize(&facing, &facing);
        matrix_pop(1);
        vector_copy(&ground_probe_from, &units[0].points[1]);
        vector_add(&ground_probe_to, &ground_probe_from, &facing);
        if (next_class != MOVE_CLASS_HOLD_TARGET) {
            ground_probe_to.y -= GROUND_PROBE_DROP;
        }
    } else {
        vector_copy(&ground_probe_from, &units[0].positions[0]);
        vector_copy(&ground_probe_to, &units[0].positions[0]);
        ground_probe_from.y += GROUND_PROBE_RISE;
        ground_probe_to.y -= GROUND_PROBE_DEPTH;
    }
}

void shadow_fade_start(int away, int gone, int back)
{
    shadow_fade_on = 1;
    shadow_fade_phase = SHADOW_FADE_AWAY;
    shadow_fade_away_steps = away;
    shadow_fade_away_left = away;
    shadow_fade_gone_steps = gone;
    shadow_fade_gone_left = gone;
    shadow_fade_back_steps = back;
    shadow_fade_back_left = back;
}

void shadow_fade_step(void)
{
    if (!shadow_fade_away_left) {
        shadow_fade_phase = SHADOW_FADE_GONE;
    }
    if (!shadow_fade_gone_left) {
        shadow_fade_phase = SHADOW_FADE_BACK;
    }
    if (!shadow_fade_back_left) {
        shadow_fade_on = 0;
        return;
    }
    if (!shadow_fade_on) {
        return;
    }
    float level;
    switch (shadow_fade_phase) {
    case SHADOW_FADE_AWAY:
        level =
            1.0F - (float)shadow_fade_away_left / (float)shadow_fade_away_steps;
        if (!world_paused) {
            shadow_fade_away_left--;
        }
        break;
    case SHADOW_FADE_GONE:
        level = 1.0F;
        if (!world_paused) {
            shadow_fade_gone_left--;
        }
        break;
    case SHADOW_FADE_BACK:
        level = (float)shadow_fade_back_left / (float)shadow_fade_back_steps;
        if (!world_paused) {
            shadow_fade_back_left--;
        }
        break;
    }
    shadow_fade_level = level > shadow_fade_floor ? level : shadow_fade_floor;
}

void shadow_scene_end(void)
{
    vector_copy3(&shadow_direction, &shadow_direction_before_scene);
    focus_shadow_texture = focus_shadow_texture_before_scene;
    shadow_direction_blending = 0;
    shadow_direction_steps = 0;
    shadow_direction_steps_left = 0;
    D3DSURFACE_DESC description;
    D3DTexture_GetLevelDesc(focus_shadow_texture, 0, &description);
    // @hack redundant: XGSetSurfaceHeader fills the entire header
    memset(&focus_color_surface, 0, sizeof(focus_color_surface));
    XGSetSurfaceHeader(description.Width, description.Height, D3DFMT_LIN_R5G6B5,
                       &focus_color_surface, 0, 0);
    focus_color_target = &focus_color_surface;
    focus_view_roll = focus_view_roll_before_scene;
    caster_view_roll = caster_view_roll_before_scene;
}

float frame_load(void)
{
    if (!scene_is_playing()) {
        return system_state.cpu_load > system_state.gpu_load
                   ? system_state.cpu_load
                   : system_state.gpu_load;
    }
    return system_state.cpu_load;
}
