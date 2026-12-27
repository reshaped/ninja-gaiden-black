#include <stdlib.h>
#include "ai/aim.h"
#include "character/info.h"
#include "collision/mesh.h"
#include "collision/probe.h"
#include "item/aim.h"
#include "item/current.h"
#include "item/file.h"
#include "item/rule.h"
#include "item/script/contact.h"
#include "item/script/flow.h"
#include "item/script/hang.h"
#include "item/script/move.h"
#include "item/script/script.h"
#include "item/script/show.h"
#include "item/script/turn.h"
#include "item/script/velocity.h"
#include "item/state.h"
#include "item/unit.h"
#include "math/angle.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "unit/unit.h"

// ItemOrientCommand.mode, below ITEM_ORIENT_VELOCITY
enum ItemOrientMode {
    ITEM_ORIENT_DEGREES,
    ITEM_ORIENT_DEGREES_ON, // angles relative to the current orientation
    ITEM_ORIENT_LEVEL, // the way the unit faces, without its tilt
    ITEM_ORIENT_RANDOM, // random angles below each given magnitude
    ITEM_ORIENT_RANDOM_ON
};
// also point the velocity the way the unit then faces
#define ITEM_ORIENT_VELOCITY 0x8000

// ITEM_COMMAND_ORIENT: a turn about z, then y, then x
struct ItemOrientCommand {
    unsigned short code;
    unsigned short mode; // an ItemOrientMode, and ITEM_ORIENT_VELOCITY
    float degrees_x;
    float degrees_y;
    float degrees_z;
};

// the parts of an ItemPlaceOnOwnerCommand that name no part
#define ITEM_PART_OWNER 0xffff // the owner itself
#define ITEM_PART_NONE 0xfffe
#define ITEM_PART_STAGE_POINT 0xfffd // its CharacterInfo.stage_point
#define ITEM_PROBE_NONE 0xfffd // no probe at or above this index

// ITEM_COMMAND_PLACE_ON_OWNER
struct ItemPlaceOnOwnerCommand {
    unsigned short code;
    // owner part or placement selector. ITEM_PART_NONE keeps the current pose
    unsigned short place_part;
    // part whose rotation follows the owner's. ITEM_PART_OWNER and
    // ITEM_PART_NONE use only the owner's rotation. unread if place_part is
    // ITEM_PART_NONE or ITEM_PART_STAGE_POINT
    unsigned short turn_part;
    // the owner's point from which to probe to the unit. an owner that is no
    // character probes from its position
    unsigned short probe_point;
    float offset[3]; // in the space of the place and turn
    float degrees[3]; // about x, y and z, turned about z, y and then x
};

// an item's ITEM_FILE_AIM table
struct ItemAim {
    float distance; // how far off a target is put
    // the bounds of an aim about y and x, in degrees from origin_turn
    float turn_most;
    float turn_least;
    float tilt_most;
    float tilt_least;
};

// ITEM_COMMAND_CHOOSE_TARGET uses the owner's aim point directly for AIM.
// TOWARD projects from the item toward that point by ItemAim.distance,
// defaulting to ITEM_TOWARD_DISTANCE. HELD limits turn and tilt relative to the
// item's origin
//
// without an aim point, the ELSE_ suffix selects ITEM_MOVE_GONE or a point
// ahead of the owner or origin. HELD also falls back if ItemAim is missing
enum ItemTargetChoice {
    ITEM_CHOOSE_AIM_ELSE_GONE,
    ITEM_CHOOSE_AIM_ELSE_OWNER,
    ITEM_CHOOSE_AIM_ELSE_OWNER_RAISED,
    ITEM_CHOOSE_TOWARD_ELSE_GONE,
    ITEM_CHOOSE_TOWARD_ELSE_OWNER,
    ITEM_CHOOSE_TOWARD_ELSE_OWNER_RAISED,
    ITEM_CHOOSE_HELD_ELSE_ORIGIN,
    ITEM_CHOOSE_ORIGIN,
    ITEM_CHOOSE_ORIGIN_RANDOM,
    ITEM_CHOOSE_TOWARD_ELSE_OWNER_LEVEL,
    ITEM_CHOOSE_TOWARD_ELSE_ORIGIN,
    ITEM_CHOOSE_FIRST_OWNER_POINT, // the first owner's points[0]
    ITEM_CHOOSE_OWNER_RAISED
};

// what item_target_from_owner_held returns
#define ITEM_HELD_NO_TARGET 0 // no ItemAim, or no point its owner aims at
#define ITEM_HELD_TO_BOUNDS 1
#define ITEM_HELD_WITHIN 2

void item_command_place_on_owner(ItemPlaceOnOwnerCommand **at);
void item_command_orient(ItemOrientCommand **at);
void item_command_choose_target(ItemValueCommand **at);
int item_target_from_owner_held(void);
void item_command_set_target(ItemVectorCommand **at);

// choose a whole number of degrees from zero up to but excluding the magnitude
// of *degrees. write the result in radians
//
// @hack spelling: __forceinline with pointer arguments. a sign test computes
// the absolute value
static __forceinline void random_radians(float *radians, const float *degrees)
{
    *radians = 0.0F;
    unsigned int range =
        (unsigned int)FLOAT_WORD((*degrees > 0.0F ? *degrees : -*degrees));
    if (range > 0) {
        *radians = rand() % range;
        *radians *= TURN_RADIANS;
        *radians *= 1.0F / TURN_DEGREES;
        if (*degrees < 0.0F) {
            *radians = -*radians;
        }
    }
}

void item_script_run(void)
{
    int running = 1;
    if (!item_current_state->move_steps) {
        item_current_state->script =
            item_file_script(item_current_unit->file, item_current_unit->move);
        if (!item_current_state->script) {
            item_unit_request(item_current_index, ITEM_MOVE_GONE);
            return;
        }
        item_current_state->loop_start = 0;
        item_current_state->wait = 0;
        item_current_state->push_rule = ITEM_PUSHED_IF_LISTED;
    }
    unsigned short *at = item_current_state->script;
    if (!at) {
        return;
    }
    if (item_current_state->wait) {
        item_current_state->wait--;
    }
    if (!item_current_state->wait) {
        while (running) {
            switch (*at) {
            case ITEM_COMMAND_PLACE_ON_OWNER:
                item_command_place_on_owner((ItemPlaceOnOwnerCommand **)&at);
                break;
            case ITEM_COMMAND_ORIENT:
                item_command_orient((ItemOrientCommand **)&at);
                break;
            case ITEM_COMMAND_CHOOSE_TARGET:
                item_command_choose_target((ItemValueCommand **)&at);
                break;
            case ITEM_COMMAND_SET_TARGET:
                item_command_set_target((ItemVectorCommand **)&at);
                break;
            case ITEM_COMMAND_TARGETS_FROM_OWNER:
                item_command_targets_from_owner((ItemBareCommand **)&at);
                break;
            case ITEM_COMMAND_TARGETS_AT_ORIGIN:
                item_command_targets_at_origin((ItemBareCommand **)&at);
                break;
            case ITEM_COMMAND_STEER_START:
                item_command_steer_start((ItemSteerCommand **)&at);
                break;
            case ITEM_COMMAND_HEAD_FOR_TARGET:
                item_command_head_for_target((ItemHeadCommand **)&at);
                break;
            case ITEM_COMMAND_STEP_BETWEEN_TARGETS:
                item_command_step_between_targets((ItemValueCommand **)&at);
                break;
            case ITEM_COMMAND_ARC:
                item_command_arc((ItemArcCommand **)&at);
                break;
            case ITEM_COMMAND_ORBIT_START:
                item_command_orbit_start((ItemOrbitCommand **)&at);
                break;
            case ITEM_COMMAND_SET_VELOCITY:
                item_command_set_velocity((ItemVectorCommand **)&at);
                break;
            case ITEM_COMMAND_LAUNCH:
                item_command_launch((ItemLaunchCommand **)&at);
                break;
            case ITEM_COMMAND_ADD_VELOCITY:
                item_command_add_velocity((ItemVectorCommand **)&at);
                break;
            case ITEM_COMMAND_SET_LIMIT:
                item_command_set_limit((ItemLimitCommand **)&at);
                break;
            case ITEM_COMMAND_ACCELERATE:
                item_command_accelerate((ItemBareCommand **)&at);
                break;
            case ITEM_COMMAND_TURN:
                item_command_turn((ItemAnglesCommand **)&at);
                break;
            case ITEM_COMMAND_SPIN:
                item_command_spin((ItemAnglesCommand **)&at);
                break;
            case ITEM_COMMAND_APPLY_TURN_RATES:
                item_command_apply_turn_rates((ItemBareCommand **)&at);
                break;
            case ITEM_COMMAND_REVERSE_TURN_RATES:
                item_command_reverse_turn_rates((ItemTurnReverseCommand **)&at);
                break;
            case ITEM_COMMAND_ORIENT_PART:
                item_command_orient_part((ItemAnglesCommand **)&at);
                break;
            case ITEM_COMMAND_TURN_PART:
                item_command_turn_part((ItemAnglesCommand **)&at);
                break;
            case ITEM_COMMAND_FADE:
                item_command_fade((ItemFadeCommand **)&at);
                break;
            case ITEM_COMMAND_MOVE:
                item_command_move((ItemMoveCommand **)&at);
                break;
            case ITEM_COMMAND_FACE_NEXT_POINT:
                item_command_face_next_point((ItemFaceNextPointCommand **)&at);
                break;
            case ITEM_COMMAND_CHASE_OWNER_POINT:
                item_command_chase_owner_point((ItemChaseCommand **)&at);
                break;
            case ITEM_COMMAND_STEER:
                item_command_steer((ItemBareCommand **)&at);
                break;
            case ITEM_COMMAND_APPROACH_HEIGHT:
                item_command_approach_height((ItemApproachHeightCommand **)&at);
                break;
            case ITEM_COMMAND_RAMP_LIMIT:
                item_command_ramp_limit((ItemLimitRampCommand **)&at);
                break;
            case ITEM_COMMAND_DECELERATE_Y:
                item_current_state->velocity.y -=
                    item_current_state->acceleration.y;
                at += 2;
                break;
            case ITEM_COMMAND_TARGET_CONTACT:
                running = item_command_target_contact(
                    (ItemTargetContactCommand **)&at);
                break;
            case ITEM_COMMAND_ATTACH_NEAREST:
                running = item_command_attach_nearest(
                    (ItemAttachNearestCommand **)&at);
                break;
            case ITEM_COMMAND_TARGET_CONTACT_UNIT:
                running = item_command_target_contact_unit(
                    (ItemTargetUnitCommand **)&at);
                break;
            case ITEM_COMMAND_TEST_DISTANCE:
                running =
                    item_command_test_distance((ItemDistanceTestCommand **)&at);
                break;
            case ITEM_COMMAND_TEST_STEPS:
                running = item_command_test_steps((ItemStepTestCommand **)&at);
                break;
            case ITEM_COMMAND_TEST_OWNER_TOUCH:
                running = item_command_test_owner_touch(
                    (ItemOwnerTouchTestCommand **)&at);
                break;
            case ITEM_COMMAND_DEFLECT:
                item_command_deflect((ItemDeflectCommand **)&at);
                break;
            case ITEM_COMMAND_WAIT:
                item_current_state->wait = at[1];
                at += 2;
                running = 0;
                break;
            case ITEM_COMMAND_LOOP_START:
                item_command_loop_start((ItemValueCommand **)&at);
                break;
            case ITEM_COMMAND_LOOP_END:
                item_command_loop_end((ItemLoopEndCommand **)&at);
                break;
            case ITEM_COMMAND_LOOP_BREAK:
                item_command_loop_break((ItemLoopBreakCommand **)&at);
                break;
            case ITEM_COMMAND_SKIP_BLOCK:
                item_command_skip_block(&at);
                break;
            case ITEM_COMMAND_IF:
                item_command_if((ItemIfCommand **)&at);
                break;
            case ITEM_COMMAND_SET_SHOWN:
                item_current_unit->shown = (unsigned char)at[1];
                at += 2;
                break;
            case ITEM_COMMAND_GIVE_ITEM:
                item_command_give_item((ItemGiveCommand **)&at);
                break;
            case ITEM_COMMAND_SOUND:
                item_command_sound((ItemSoundCommand **)&at);
                break;
            case ITEM_COMMAND_ARRIVE:
                running = item_command_arrive((ItemValueCommand **)&at);
                break;
            case ITEM_COMMAND_SET_ANY_SIDE:
                item_current_state->any_side = (unsigned char)at[1];
                at += 2;
                break;
            case ITEM_COMMAND_MAKE_ITEM:
                item_command_make_item((ItemMakeCommand **)&at);
                break;
            case ITEM_COMMAND_KEEP_POINT:
                item_command_keep_point((ItemValueCommand **)&at);
                break;
            case ITEM_COMMAND_PLACE_BEFORE_CAMERA:
                item_current_unit->place_hook = item_unit_place_before_camera;
                // the command is 14 words long, though only its code is read
                at += 14;
                break;
            case ITEM_COMMAND_LIST_HITS:
                item_command_list_hits((ItemHitListCommand **)&at);
                break;
            case ITEM_COMMAND_SET_DAMAGE:
                item_command_set_damage((ItemBareCommand **)&at);
                break;
            case ITEM_COMMAND_SET_SIDE:
                item_command_set_side((ItemValueCommand **)&at);
                break;
            case ITEM_COMMAND_REQUEST_HUNG:
                item_command_request_hung((ItemHangingMoveCommand **)&at);
                break;
            case ITEM_COMMAND_ATTACH_TO_OWNER:
                item_command_attach_to_owner((ItemAttachCommand **)&at);
                break;
            case ITEM_COMMAND_PARTS:
                item_command_parts((ItemPartsCommand **)&at);
                break;
            case ITEM_COMMAND_LET_GO_OBJECT:
                item_command_let_go_object((ItemLetGoCommand **)&at);
                break;
            case ITEM_COMMAND_TEST_CARRIER_MOVE:
                item_command_test_carrier_move(
                    (ItemCarrierMoveTestCommand **)&at);
                break;
            case ITEM_COMMAND_PLACE:
                item_command_place((ItemPlaceCommand **)&at);
                break;
            case ITEM_COMMAND_DETACH_TO_ROOT_OFFSET:
                item_command_detach_to_root_offset((ItemDetachCommand **)&at);
                break;
            case ITEM_COMMAND_SPAWN:
                item_command_spawn((ItemSpawnCommand **)&at);
                break;
            case ITEM_COMMAND_SPREAD:
                item_command_spread((ItemSpreadCommand **)&at);
                break;
            case ITEM_COMMAND_SET_MOVE_SUBCLASS:
                item_current_unit->move_subclass = (unsigned char)at[1];
                at += 2;
                break;
            case ITEM_COMMAND_SPIN_FIRST_PART:
                item_command_spin_first_part((ItemPartSpinCommand **)&at);
                break;
            case ITEM_COMMAND_SET_PART_SPIN:
                item_command_set_part_spin((ItemPartSpinSetCommand **)&at);
                break;
            case ITEM_COMMAND_AFTERIMAGE:
                item_command_afterimage((ItemAfterimageCommand **)&at);
                break;
            case ITEM_COMMAND_BOUNCE:
                item_command_bounce((ItemBounceCommand **)&at);
                break;
            case ITEM_COMMAND_UNCARRY:
                item_command_uncarry((ItemBareCommand **)&at);
                break;
            case ITEM_COMMAND_SPIN_PART:
                item_command_spin_part((ItemPartSpinCommand **)&at);
                break;
            case ITEM_COMMAND_SHAKE_CAMERA:
                item_command_shake_camera((ItemValueCommand **)&at);
                break;
            case ITEM_COMMAND_END:
                item_script_end();
                // fall through
            default:
                at = 0;
                running = 0;
                break;
            case ITEM_COMMAND_RANDOM:
                item_command_random((ItemValueCommand **)&at);
                break;
            case ITEM_COMMAND_RUMBLE:
                item_command_rumble((ItemRumbleCommand **)&at);
                break;
            case ITEM_COMMAND_RISE_BY_DISTANCE:
                item_command_rise_by_distance(
                    (ItemRiseByDistanceCommand **)&at);
                break;
            case ITEM_COMMAND_ARRIVE_WITH_SOUND:
                running = item_command_arrive_with_sound(
                    (ItemArriveSoundCommand **)&at);
                break;
            case ITEM_COMMAND_EFFECT:
                item_command_effect((ItemEffectCommand **)&at);
                break;
            case ITEM_COMMAND_FACE_VELOCITY:
                item_command_face_velocity((ItemBareCommand **)&at);
                break;
            case ITEM_COMMAND_FADE_ON_RYU:
                item_command_fade_on_ryu((ItemBareCommand **)&at);
                break;
            case ITEM_COMMAND_MOVE_TO_VOLUME:
                item_command_move_to_volume((ItemValueCommand **)&at);
                break;
            case ITEM_COMMAND_TEST_OFF_VOLUME:
                item_command_test_off_volume((ItemValueCommand **)&at);
                break;
            case ITEM_COMMAND_SET_PUSH_RULE:
                item_current_state->push_rule = (unsigned char)at[1];
                at += 2;
                break;
            case ITEM_COMMAND_SCATTER_TARGET:
                item_command_scatter_target((ItemValueCommand **)&at);
                break;
            case ITEM_COMMAND_COUNT_FOR_OWNER:
                item_command_count_for_owner((ItemBareCommand **)&at);
                break;
            case ITEM_COMMAND_ACTOR:
                item_command_actor((ItemActorCommand **)&at);
                break;
            }
        }
    }
    item_current_state->script = at;
}

// fraction of the distance from the probe origin to the hit
#define ITEM_PROBE_SHARE 0.1F

// place the item on its owner and save that pose as the origin and next point.
// probe from the owner's chosen point or position. if a solid surface
// intervenes, move the item ITEM_PROBE_SHARE of the way to the hit without
// changing the saved origin or next point
void item_command_place_on_owner(ItemPlaceOnOwnerCommand **at)
{
    ItemPlaceOnOwnerCommand *command = *at;
    ItemState *state = item_current_state;
    unsigned char owner = state->owner;
    Unit *unit;
    if (command->place_part != ITEM_PART_NONE) {
        matrix_push_base();
        // @bug memory: a unit without an owner reads units[UNIT_NONE], past the
        // units. only the probe tests for one
        if (command->place_part != ITEM_PART_STAGE_POINT) {
            matrix_translate(units[owner].position);
            matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                     units[owner].matrices[0].m);
            if (command->place_part != ITEM_PART_OWNER) {
                matrix_translate(
                    &units[owner]
                         .matrices[UNIT_OWN_MATRICES + command->place_part]
                         .m[12]);
            }
            if (command->turn_part != ITEM_PART_OWNER &&
                command->turn_part != ITEM_PART_NONE) {
                matrix_multiply_rotation(
                    matrix_current.m, matrix_current.m,
                    units[owner]
                        .matrices[UNIT_OWN_MATRICES + command->turn_part]
                        .m);
            }
        } else {
            matrix_translate(
                &character_infos[units[owner].record].stage_point.x);
            matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                     units[owner].matrices[0].m);
        }
        matrix_translate(command->offset);
        unit = item_current_unit;
        floats3_copy(unit->position, &matrix_current.m[12]);
        // @hack redundant: a fourth angle, set to 0, that nothing reads
        int angles[4];
        angles[0] = angle_from_degrees_by_reciprocal(command->degrees[0]);
        angles[1] = angle_from_degrees_by_reciprocal(command->degrees[1]);
        angles[2] = angle_from_degrees_by_reciprocal(command->degrees[2]);
        angles[3] = 0;
        __declspec(align(16)) Matrix turn;
        matrix_from_angles(&turn, angles);
        matrix_product(&matrix_current, &turn, &matrix_current);
        matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
    } else {
        unit = item_current_unit;
        goto placed;
    }
    {
        matrix_pop(1);
    placed:
        vector_copy3(&state->origin, &unit->positions[0]);
        vector_copy3(&state->next_point, &unit->positions[0]);
        state->origin.w = 1.0F;
        state->next_point.w = 1.0F;
        state->origin_turn = unit->matrices[0];
        Vector from;
        Vector hit;
        unsigned short point = command->probe_point;
        if (point < ITEM_PROBE_NONE && owner < UNITS) {
            if (units[owner].family == UNIT_CHARACTER) {
                from.x = units[owner].points[point].x;
                from.y = units[owner].points[point].y;
                from.z = units[owner].points[point].z;
                from.w = 1.0F;
            } else {
                floats3_copy(&from.x, units[owner].position);
                from.w = 1.0F;
            }
            unsigned short surface;
            Unit *moved = item_current_unit;
            if (probe_segment(moved, &from.x, unit->position, &hit, 0, 0,
                              &surface) &&
                item_may_meet_surface(moved->kind,
                                      SURFACE_MESH_KIND_OF(surface))) {
                moved->position[0] =
                    (hit.x - from.x) * ITEM_PROBE_SHARE + from.x;
                moved->position[1] =
                    (hit.y - from.y) * ITEM_PROBE_SHARE + from.y;
                moved->position[2] =
                    (hit.z - from.z) * ITEM_PROBE_SHARE + from.z;
            }
        }
    }
    *at = command + 1;
}

// ITEM_ORIENT_LEVEL turns the unit to a point this far ahead of it
#define ITEM_LEVEL_AHEAD 10.0F

void item_command_orient(ItemOrientCommand **at)
{
    ItemOrientCommand *command = *at;
    float x;
    float y;
    float z;
    Vector ahead;
    Vector direction;
    matrix_push_base();
    // @bug uninitialized: a mode past ITEM_ORIENT_RANDOM_ON turns the unit by
    // three angles nothing set
    switch (command->mode & (ITEM_ORIENT_VELOCITY - 1)) {
    case ITEM_ORIENT_DEGREES_ON:
        matrix_copy_rotation(matrix_current.m,
                             item_current_unit->matrices[0].m);
        // fall through
    case ITEM_ORIENT_DEGREES:
        x = DEGREES_RADIANS(command->degrees_x);
        y = DEGREES_RADIANS(command->degrees_y);
        z = DEGREES_RADIANS(command->degrees_z);
        break;
    case ITEM_ORIENT_LEVEL: {
        // turn the unit to the point ahead of it at its own height. the way it
        // then faces gives the turn
        Unit *unit = item_current_unit;
        matrix_load_at(&unit->matrices[0], unit->position);
        vector_set(&ahead, 0.0F, 0.0F, ITEM_LEVEL_AHEAD, 1.0F);
        matrix_current_transform_point_in_place(&ahead.x);
        ahead.y = unit->position[1];
        ahead.w = 1.0F;
        float angles[2];
        matrix_point_angles(angles, unit->position, &ahead.x,
                            &unit->matrices[0]);
        // @hack redundant: vector_turn_and_tilt overwrites x and y before use
        x = angles[0];
        y = angles[1];
        z = 0.0F;
        matrix_load_base();
        matrix_copy_rotation(matrix_current.m, unit->matrices[0].m);
        matrix_rotate_y_radians(angles[1]);
        matrix_rotate_x_radians(angles[0]);
        matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
        item_unit_ahead(&direction, &ahead);
        matrix_load_base();
        matrix_current_transform_direction_in_place(&direction.x);
        if (direction.x == 0.0F && direction.y == 0.0F && direction.z == 0.0F) {
            vector_set(&direction, 0.0F, 0.0F, 1.0F, 1.0F);
        }
        vector_normalize(&direction, &direction);
        vector_set(&ahead, 0.0F, 0.0F, 1.0F, 1.0F);
        vector_turn_and_tilt(&ahead, &direction, &x, &y);
        break;
    }
    case ITEM_ORIENT_RANDOM:
        random_radians(&x, &command->degrees_x);
        random_radians(&y, &command->degrees_y);
        random_radians(&z, &command->degrees_z);
        break;
    case ITEM_ORIENT_RANDOM_ON:
        matrix_copy_rotation(matrix_current.m,
                             item_current_unit->matrices[0].m);
        random_radians(&x, &command->degrees_x);
        random_radians(&y, &command->degrees_y);
        random_radians(&z, &command->degrees_z);
        break;
    }
    matrix_rotate_z_radians(z);
    matrix_rotate_y_radians(y);
    matrix_rotate_x_radians(x);
    matrix_copy_rotation(item_current_unit->matrices[0].m, matrix_current.m);
    matrix_pop(1);
    if (command->mode & ITEM_ORIENT_VELOCITY) {
        item_unit_ahead(&item_current_state->velocity, &direction);
        item_current_state->snap = 0;
    }
    *at = command + 1;
}

// return whether the owner supplied an aim point and store it as the target.
// each item in a volley uses its serial as the aim pattern index
static __forceinline bool item_target_from_owner(void)
{
    item_current_state->target.w = 1.0F;
    return aim_pattern_point(&item_current_state->target.x,
                             item_current_state->owner,
                             item_current_state->serial) != 0;
}

// how far off a TOWARD target is for an item with no ItemAim
#define ITEM_TOWARD_DISTANCE 10.0F

void item_command_choose_target(ItemValueCommand **at)
{
    ItemValueCommand *command = *at;
    switch (command->value) {
    case ITEM_CHOOSE_AIM_ELSE_GONE:
    case ITEM_CHOOSE_AIM_ELSE_OWNER:
    case ITEM_CHOOSE_AIM_ELSE_OWNER_RAISED:
        if (!item_target_from_owner()) {
            if (command->value == ITEM_CHOOSE_AIM_ELSE_GONE) {
                item_unit_request(item_current_index, ITEM_MOVE_GONE);
            } else if (command->value == ITEM_CHOOSE_AIM_ELSE_OWNER) {
                item_target_ahead(ITEM_AHEAD_OWNER);
            } else {
                item_target_ahead(ITEM_AHEAD_OWNER_RAISED);
            }
        }
        break;
    case ITEM_CHOOSE_TOWARD_ELSE_GONE:
    case ITEM_CHOOSE_TOWARD_ELSE_OWNER:
    case ITEM_CHOOSE_TOWARD_ELSE_OWNER_RAISED:
    case ITEM_CHOOSE_TOWARD_ELSE_OWNER_LEVEL:
    case ITEM_CHOOSE_TOWARD_ELSE_ORIGIN: {
        Vector direction;
        ItemState *state = item_current_state;
        Vector *target = &item_current_state->target;
        item_current_state->target.w = 1.0F;
        if (!aim_pattern_point(&target->x, state->owner, state->serial)) {
            if (command->value == ITEM_CHOOSE_TOWARD_ELSE_GONE) {
                item_unit_request(item_current_index, ITEM_MOVE_GONE);
            } else if (command->value == ITEM_CHOOSE_TOWARD_ELSE_OWNER) {
                item_target_ahead(ITEM_AHEAD_OWNER);
            } else if (command->value == ITEM_CHOOSE_TOWARD_ELSE_OWNER_RAISED) {
                item_target_ahead(ITEM_AHEAD_OWNER_RAISED);
            } else if (command->value == ITEM_CHOOSE_TOWARD_ELSE_OWNER_LEVEL) {
                item_target_ahead(ITEM_AHEAD_OWNER_LEVEL);
            } else {
                item_target_ahead(ITEM_AHEAD_ORIGIN);
            }
        } else {
            Unit *unit = item_current_unit;
            ItemAim *aim = (ItemAim *)item_aim_table(unit->kind);
            float distance = aim ? aim->distance : ITEM_TOWARD_DISTANCE;
            direction_between(&direction, target, &unit->positions[0]);
            vector_scale(&direction, &direction, distance);
            target->x = unit->positions[0].x + direction.x;
            item_current_state->target.y = unit->positions[0].y + direction.y;
            item_current_state->target.z = unit->positions[0].z + direction.z;
        }
        break;
    }
    case ITEM_CHOOSE_HELD_ELSE_ORIGIN:
        if (item_target_from_owner_held() == ITEM_HELD_NO_TARGET) {
            item_target_ahead(ITEM_AHEAD_ORIGIN);
        }
        break;
    case ITEM_CHOOSE_ORIGIN:
        item_target_ahead(ITEM_AHEAD_ORIGIN);
        break;
    case ITEM_CHOOSE_ORIGIN_RANDOM:
        item_target_ahead(ITEM_AHEAD_ORIGIN_RANDOM);
        break;
    case ITEM_CHOOSE_FIRST_OWNER_POINT:
        // @bug memory: a first owner of UNIT_NONE reads past the units
        vector_copy3(&item_current_state->target,
                     &units[item_current_state->first_owner].points[0]);
        break;
    case ITEM_CHOOSE_OWNER_RAISED:
        item_target_ahead(ITEM_AHEAD_OWNER_RAISED);
        break;
    }
    *at = command + 1;
}

#define ITEM_AHEAD_DISTANCE 100.0F
#define ITEM_AHEAD_RAISE 1.0F
// ITEM_AHEAD_ORIGIN_RANDOM's turn about y is below this, in thousandths of a
// degree
#define ITEM_AHEAD_RANDOM_THOUSANDTHS 287

void item_target_ahead(int space)
{
    ItemAim *aim =
        (ItemAim *)item_file_table(item_current_unit->kind, ITEM_FILE_AIM);
    float distance = aim ? aim->distance : ITEM_AHEAD_DISTANCE;
    matrix_push_base();
    Vector ahead;
    ahead.x = 0.0F;
    ahead.y = 0.0F;
    ahead.z = distance;
    ahead.w = 1.0F;
    unsigned char owner = item_current_state->owner;
    if (owner >= UNITS) {
        owner = item_current_index;
    }
    switch (space) {
    case ITEM_AHEAD_OWNER:
    case ITEM_AHEAD_OWNER_RAISED:
    case ITEM_AHEAD_OWNER_LEVEL:
        matrix_load_at(&units[owner].matrices[0], units[owner].position);
        if (space == ITEM_AHEAD_OWNER_RAISED) {
            ahead.y = ITEM_AHEAD_RAISE;
        } else if (space == ITEM_AHEAD_OWNER_LEVEL) {
            ahead.y = item_current_unit->position[1] - units[owner].position[1];
        }
        break;
    case ITEM_AHEAD_ORIGIN:
    case ITEM_AHEAD_ORIGIN_RANDOM:
        matrix_load_at(&item_current_state->origin_turn,
                       &item_current_state->origin.x);
        if (space != ITEM_AHEAD_ORIGIN) {
            matrix_rotate_y(angle_from_degrees_by_reciprocal(
                (float)(rand() % ITEM_AHEAD_RANDOM_THOUSANDTHS) * 0.001F));
            // @bug logic: rotating a point on the z axis about z leaves it
            // fixed, so the target barely moves and only swings one way.
            // item_command_scatter_target applies the z rotation first
            matrix_rotate_z(
                angle_from_degrees_by_reciprocal((float)(rand() % 360)));
        }
        break;
    }
    matrix_transform_point(&matrix_current, &ahead.x, &ahead.x);
    ahead.w = 1.0F;
    vector_copy3(&item_current_state->target, &ahead);
    matrix_pop(1);
}

// set the unit's target to the point its owner aims at, held to the bounds of
// the item's ItemAim, and return an ITEM_HELD_ result. a point out of bounds,
// as seen from the origin, gives way to one on the bounds, ItemAim.distance
// from the origin
int item_target_from_owner_held(void)
{
    int result = ITEM_HELD_NO_TARGET;
    ItemAim *aim =
        (ItemAim *)item_file_table(item_current_unit->kind, ITEM_FILE_AIM);
    if (aim) {
        ItemState *state = item_current_state;
        state->target.w = 1.0F;
        if (aim_pattern_point(&state->target.x, state->owner, state->serial)) {
            result = ITEM_HELD_TO_BOUNDS;
            matrix_push_base();
            float angles[2];
            matrix_point_angles(angles, &state->origin.x, &state->target.x,
                                &state->origin_turn);
            float tilt = degrees_from_radians(angles[0]);
            float turn = degrees_from_radians(angles[1]);
            if (tilt >= aim->tilt_least && tilt <= aim->tilt_most &&
                turn >= aim->turn_least && turn <= aim->turn_most) {
                result = ITEM_HELD_WITHIN;
            } else {
                matrix_load_at(&state->origin_turn, &state->origin.x);
                if (turn >= aim->turn_least && turn <= aim->turn_most) {
                    matrix_rotate_y_radians(angles[1]);
                } else if (angles[1] < 0.0F) {
                    matrix_rotate_y_radians(
                        radians_from_degrees(aim->turn_least));
                } else {
                    matrix_rotate_y_radians(
                        radians_from_degrees(aim->turn_most));
                }
                if (tilt >= aim->tilt_least && tilt <= aim->tilt_most) {
                    matrix_rotate_x_radians(angles[0]);
                } else if (angles[0] < 0.0F) {
                    matrix_rotate_x_radians(
                        radians_from_degrees(aim->tilt_least));
                } else {
                    matrix_rotate_x_radians(
                        radians_from_degrees(aim->tilt_most));
                }
                Vector along;
                along.x = 0.0F;
                along.y = 0.0F;
                along.z = aim->distance;
                matrix_translate(&along.x);
                // @hack redundant: the target zeroed before a copy sets it
                state->target.x = 0.0F;
                state->target.y = 0.0F;
                state->target.z = 0.0F;
                floats3_copy(&state->target.x, &matrix_current.m[12]);
                state->target.w = 1.0F;
            }
            matrix_pop(1);
        }
    }
    return result;
}

void item_command_set_target(ItemVectorCommand **at)
{
    ItemVectorCommand *command = *at;
    if (!command->local) {
        item_current_state->target.x = command->vector[0];
        item_current_state->target.y = command->vector[1];
        item_current_state->target.z = command->vector[2];
    } else {
        matrix_push_base();
        matrix_translate_xyz(item_current_unit->position[0],
                             item_current_unit->position[1],
                             item_current_unit->position[2]);
        matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                 item_current_unit->matrices[0].m);
        matrix_translate_xyz(command->vector[0], command->vector[1],
                             command->vector[2]);
        item_current_state->target.x = matrix_current.m[12];
        item_current_state->target.y = matrix_current.m[13];
        item_current_state->target.z = matrix_current.m[14];
        matrix_pop(1);
    }
    *at = command + 1;
}
