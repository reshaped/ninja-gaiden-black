// debris launch, motion and draw handlers selected by DebrisParameters
#ifndef DEBRIS_KINDS_H
#define DEBRIS_KINDS_H

#include "debris/debris.h"
#include "effect/puff.h"
#include "game/frame.h"
#include "math/angle.h"
#include "math/float_quotient.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"

// shared motion constants

#define DEBRIS_FALL 0.008F // downward acceleration per step
// minimum y component of the ground normal
#define DEBRIS_GROUND_NORMAL_Y 0.998F
// a ground bounce below this speed stops the piece
#define DEBRIS_REST_SPEED 0.008F
// minimum squared speed after a bounce to kick up dust
#define DEBRIS_PUFF_SPEED_SQUARED 0.002F
// angular pull per step is the spin in radians times frame_step divided by this
// value
#define DEBRIS_PULL_STEPS 60.0F
// reverse and damp spin away from the resting angle
#define DEBRIS_PULL_REBOUND -0.4F
#define DEBRIS_SPIN_DAMP 0.99F // speed_damp's factor for a spin
// extra x rotation added to some random spins
#define DEBRIS_SPIN_X_BIAS (TURN_RADIANS / 60)
// last move step is exclusive for early drifts and dust
#define DEBRIS_EARLY_STEPS 20
// after this many move steps a bounce can stop the piece at random
#define DEBRIS_LATE_STEPS 180
// fraction of velocity[0] used for launch speed
#define DEBRIS_SPEED_SHARE 0.3F
// multiply by (piece number & 3) plus a random fraction for lift
#define DEBRIS_LIFT 0.03F

// a random spin from low * degrees to just below (low + 1) * degrees, in
// radians
#define DEBRIS_RANDOM_SPIN(low, degrees)                                       \
    ((RANDOM_FRACTION() + (low)) *                                             \
     (FLOAT_QUOTIENT(((degrees) * TURN_RADIANS), TURN_DEGREES)))

// a step's pull, in radians, from one of the parameters' spins
#define DEBRIS_PULL(spin)                                                      \
    (FLOAT_QUOTIENT(radians_from_degrees(spin) * frame_step, DEBRIS_PULL_STEPS))
#define DEBRIS_PULL_BY_RECIPROCAL(spin)                                        \
    ((((spin) * TURN_RADIANS) * (1.0F / TURN_DEGREES)) * frame_step) *         \
        (1.0F / DEBRIS_PULL_STEPS)

// reduce the magnitude by limit, clamping at zero, then multiply by factor
inline float speed_damp(float speed, float limit, float factor)
{
    if (speed < limit * -1.0F) {
        return (limit + speed) * factor;
    }
    if (speed > limit) {
        return (speed - limit) * factor;
    }
    return 0.0F;
}

inline void float_add(float *value, float more)
{
    *value += more;
}

// steer toward the nearest multiple of a half turn. add pull to spin toward the
// target. multiply spin away from the target by factor, using speed_damp with a
// limit of 3 * pull near the target. pull must be nonnegative. a stationary
// piece stays still
float spin_pull_to_half_turns(float radians, float spin, float pull,
                              float factor);
// aim for zero by the shorter route. a slow spin can still stall within 3 *
// pull of a half turn
float spin_pull_to_zero(float radians, float spin, float pull, float factor);
// wrap to [-pi, pi)
float angle_wrap_pi(float radians);

// motion parameters

extern DebrisPuff debris_puff;

// cone launch speed at distance d from the local z axis is 0.13 * velocity[2] *
// debris_cone_falloff / (d + debris_cone_falloff)
extern float debris_cone_speed_gain; // a factor on that speed, in scene 6
// horizontal lean in scene 6 when the z component is 1
extern float debris_cone_lean;
extern float debris_cone_falloff;

// fan direction at local position (x, y, z) is (debris_fan_scale_x * x,
// debris_fan_scale_y * y, 1.5). divide debris_fan_speed by the distance from
// the z axis plus debris_fan_falloff
extern float debris_fan_spread; // how wide the starts spread, in x and in y
extern float debris_fan_scale_y;
extern float debris_fan_scale_x;
extern float debris_fan_falloff;
extern float debris_fan_speed;

// drifts per piece in debris_start_outward_drifting
extern int debris_drift_count;

// gravity for debris_step_topple_bounce, in place of DEBRIS_FALL
extern float debris_topple_fall;

// height of the pivot above a swaying piece before it tips
extern float debris_topple_pivot_height;
// fraction of the x angle subtracted from x spin each step
extern float debris_topple_sway_pull;
// fractions of x spin retained while swaying and at the tip
extern float debris_topple_sway_keep;
extern float debris_topple_tip_spin_keep;
extern unsigned int debris_topple_tip_age;

// stop turning a resting square when cos(x) and sin(y) are both within this
// tolerance of zero
extern float debris_flat_tilt_limit;
extern float debris_flat_half_size; // half the side of the square piece

// one chance in this many per step to emit an early puff
extern unsigned int debris_early_puff_chance;

// change in y velocity per step during drag
extern float debris_drag_fall;
// debris_step_dragged starts checking stage collisions after this many move
// steps
extern unsigned int debris_drag_delay;

// aim upward, then rotate by pitch about x and heading about y. launch speed is
// scale * strength / (distance from origin + falloff)
struct DebrisAim {
    float origin[3];
    char pad_c[4];
    float pitch; // in degrees
    float heading; // in degrees
    float falloff;
    float strength;
    float spread; // times the offset, added to the velocity
    float scale;
    float rise; // added to the velocity's y
};
extern DebrisAim debris_aim_up;

// debris_step_settle brings a slow piece to rest only if
// friction * (debris_settle_margin - friction) is above 1 or below -1
extern float debris_settle_margin;

// operations on individual pieces of debris
//
// @hack link: static __forceinline in place of inline keeps these functions
// inside their start and step callers. changing this also affects
// drop_trail_queue in item/drop.cpp

// transform the starting position into world space
static __forceinline void debris_piece_place(DebrisPiece *piece,
                                             const DebrisParameters *parameters)
{
    piece->position.x = parameters->position[0];
    piece->position.y = parameters->position[1];
    piece->position.z = parameters->position[2];
    piece->position.w = 1.0F;
    matrix_transform_point(&matrix_current, &piece->position.x,
                           &piece->position.x);
}

// apply local z, y and x rotations to the current matrix. extract the resulting
// angles in z, x, y order for the draw
static __forceinline void debris_piece_turn(DebrisPiece *piece,
                                            const DebrisParameters *parameters)
{
    __declspec(align(16)) Matrix saved;
    matrix_current_get(&saved);
    matrix_rotate_z_radians(radians_from_degrees(parameters->angles[2]));
    matrix_rotate_y_radians(radians_from_degrees(parameters->angles[1]));
    matrix_rotate_x_radians(radians_from_degrees(parameters->angles[0]));
    int angles[3];
    matrix_angle_units_yxz(angles, &matrix_current);
    // @hack type: each angle is cast to short before scaling, though the int
    // already holds it. the cast changes only ANGLE_HALF_TURN, to its negative,
    // which is the same turn
    piece->angles[0] = (short)angles[0] * ANGLE_TO_RADIANS;
    piece->angles[1] = (short)angles[1] * ANGLE_TO_RADIANS;
    piece->angles[2] = (short)angles[2] * ANGLE_TO_RADIANS;
    matrix_load(&saved);
}

// start a puff at the piece
static __forceinline void debris_piece_puff(const DebrisPiece *piece)
{
    Vector velocity;
    velocity.x = piece->velocity.x * debris_puff.velocity_share;
    velocity.y = piece->velocity.y * debris_puff.velocity_share;
    velocity.z = piece->velocity.z * debris_puff.velocity_share;
    puff_add(&piece->position.x, &velocity.x, debris_puff.alpha,
             debris_puff.size, debris_puff.drag, debris_puff.rise,
             debris_puff.life, debris_puff.fade_from);
}

// settle x and z at the nearest half turns and slow the spin about y
static __forceinline void
debris_piece_spins_pull(DebrisPiece *piece, const DebrisParameters *parameters)
{
    piece->spins[0] = spin_pull_to_half_turns(piece->angles[0], piece->spins[0],
                                              DEBRIS_PULL(parameters->spins[0]),
                                              DEBRIS_PULL_REBOUND);
    piece->spins[1] = speed_damp(
        piece->spins[1], DEBRIS_PULL(parameters->spins[1]), DEBRIS_SPIN_DAMP);
    piece->spins[2] = spin_pull_to_half_turns(piece->angles[2], piece->spins[2],
                                              DEBRIS_PULL(parameters->spins[2]),
                                              DEBRIS_PULL_REBOUND);
}

// index selects the object in units. number selects the piece in its set. the
// current matrix holds the object transform
typedef void DebrisHandler(int index, unsigned int number,
                           DebrisParameters *parameters, DebrisSet *set,
                           DebrisPiece *piece, DebrisPass *pass);

// launch handlers start at age zero. velocity, position, speed and scale below
// refer to the file parameters. most handlers randomize spin and some add
// DEBRIS_SPIN_X_BIAS
//
// most pieces use world coordinates and debris_draw_on_base. thrown, tumbling
// and aimed pieces stay in object space for debris_draw_on_current. tilted,
// spread_by_unit_number, ring and topple ignore the object's facing when
// setting velocity

// fly outward along the position's x and z at DEBRIS_SPEED_SHARE of
// velocity[0], with each axis scaled at random by 0.5 to 1.5. rise by
// velocity[1] and a lift. one piece in four puffs
DebrisHandler debris_start_outward;
// debris_start_outward, at another index of debris_starts
DebrisHandler debris_start_outward_relay;
// debris_start_outward, with debris_drift_count drifts at the piece. an object
// must have taken the drifts (object/drift.h)
DebrisHandler debris_start_outward_drifting;
// debris_start_outward, but outward is along position[0] * velocity[0] and
// position[2] * velocity[2]
DebrisHandler debris_start_outward_per_axis;
// spread by up to half of velocity[0] either way in x and z, and rise by a half
// to all of velocity[1]
DebrisHandler debris_start_spread;
// spread by up to velocity[0] either way in x. y and z take a half to all of
// velocity[1] and velocity[2]
DebrisHandler debris_start_rising;
// fly at velocity[2] toward the camera, with each axis scaled at random by 0.5
// to 1. spread as debris_start_spread does, but rise by 0 to velocity[1]
DebrisHandler debris_start_toward_camera;
// fly along (1, 0, -1) at DEBRIS_SPEED_SHARE of velocity[0], and rise by
// velocity[1]. turn that about y by number / 32 of a turn, and then as the
// object is turned. one piece in four puffs
DebrisHandler debris_start_turned;
// fly along (1, 0, 1) at DEBRIS_SPEED_SHARE of velocity[0], and rise by
// velocity[1]. tilt that about x by up to a quarter turn at random, and turn it
// about y by number / 8 of a turn. one piece in two puffs
DebrisHandler debris_start_tilted;
// launch along (v, 1, v) with v = velocity[0] squared. speed is velocity[0] *
// DEBRIS_SPEED_SHARE. pitch randomly up to a quarter turn. meshes below 3 use
// Unit.number for yaw. the others use random yaw. one piece in four emits a
// puff
DebrisHandler debris_start_spread_by_unit_number;
// same launch as debris_start_spread_by_unit_number with y rotation by piece
// index. pieces 0 to 3 use 0, 90, 180 and 270 degrees. pieces 4 to 11 advance
// by 45 degrees from 45 through 360. later pieces repeat 45, 135, 225 and 315
DebrisHandler debris_start_ring;
// start in a rectangle centred on the object's z axis with half-extents
// position[0] and position[1]. launch along z at the configured speed. midway
// along an edge, the trajectory tilts outward by about 10 degrees. a zero
// half-extent gives NaN velocity. only scene 6 emits puffs, one piece in 64
DebrisHandler debris_start_cone;
// sample a position near the starting point and use the fan direction above.
// one piece in four emits dust
DebrisHandler debris_start_fan;
// jitter each axis by up to 0.25, then fly at 0.11 roughly away from local (0,
// 1, 0). pieces never expire. one in six emits dust at 1.1 times its world
// position
DebrisHandler debris_start_spray;
// rise at 0.13 with a random tilt up to about 35 degrees. pieces never expire.
// one in eight emits dust
DebrisHandler debris_start_float;
// vary x and z by up to velocity[0] each and scale each by 0.5 to 1.5. rise by
// velocity[1] plus scale times lift. zero scale forces x and z to match the
// signs of position[0] and position[2]
DebrisHandler debris_start_scatter;
// scatter and emit a particle using mesh 20 of the object model if the shared
// scatter list is available
DebrisHandler debris_start_scatter_emitting;
// multiply velocity by position component by component and launch along that
// direction at speed. leave a stationary puff at each piece
DebrisHandler debris_start_aimed;
// use debris_aim_up. one piece in four emits dust
DebrisHandler debris_start_aimed_up;
// start at the object's position, with the velocity and spins as given
DebrisHandler debris_start_topple;
// debris_start_topple, at another index of debris_starts
DebrisHandler debris_start_topple_relay;
// fly at a half to all of the velocity on each axis, with the spins as given
DebrisHandler debris_start_thrown;
// debris_start_thrown, but the spins are random
DebrisHandler debris_start_tumbling;

// steps advance position and angles by velocity and spins. most subtract
// DEBRIS_FALL from y velocity in flight. pieces with nonzero life age until
// expiry
//
// a slow ground bounce usually stops translation. debris_piece_spins_pull turns
// the piece flat on a bounce and at rest. dust requires enough speed after
// impact
//
// stage-only probes ignore object parts. other probes test the closest surface,
// including object parts. a GROUP_KIND_PASSED_OVER hit lets the piece pass
// through that surface and anything behind it

DebrisHandler debris_step_fall; // no collision
// debris_step_fall, but it falls by scale * DEBRIS_FALL
DebrisHandler debris_step_fall_weighted;
// bounce, and fall by scale * DEBRIS_FALL. past DEBRIS_LATE_STEPS, one bounce
// in 32 at random brings the piece to rest
DebrisHandler debris_step_bounce;
// debris_step_bounce, but it falls by DEBRIS_FALL whatever the scale, and puffs
// at one bounce in four
DebrisHandler debris_step_bounce_puffing;
// debris_step_bounce, but it rests on its side, a quarter turn about z. for the
// move's first DEBRIS_EARLY_STEPS, a moving piece puffs as
// debris_early_puff_chance says
DebrisHandler debris_step_bounce_puffing_early;
// as debris_step_bounce_puffing, with a one in four chance per early step of
// spawning three drifts. even expired pieces can spawn them. the object needs a
// drift list (object/drift.h)
DebrisHandler debris_step_bounce_drifting;
// bounce off the stage unless an object part blocks the probe. on walls and
// ceilings, preserve spin and enforce a minimum speed of 0.02 both along and
// away from the surface. zero friction or bounce can produce NaN velocity
DebrisHandler debris_step_bounce_clear_of_objects;
// subtract 0.006 from y velocity each step. moving pieces emit a trail particle
// every other step, or every step if life is zero. the two shared lists use
// meshes 3 and 4 of the object model
DebrisHandler debris_step_bounce_trailing;
// bounce off the stage, and puff at each bounce
DebrisHandler debris_step_stage_puffing;
// debris_step_stage_puffing, at one bounce in four
DebrisHandler debris_step_stage_puffing_quarter;
// debris_step_stage_puffing, at one bounce in two
DebrisHandler debris_step_stage_puffing_half;
// debris_step_stage_puffing_quarter, but it rests on its side, a quarter turn
// about z. the spin about x only slows
DebrisHandler debris_step_stage_puffing_side;
// as debris_step_stage_puffing_quarter. meshes below 3 also move part 0 to the
// last drawn position except during moves 7, 13 and 19
DebrisHandler debris_step_stage_carrying_part;
// bounce off the stage and remove a fraction of velocity equal to scale each
// step in flight. the piece never ages
DebrisHandler debris_step_stage_dragged;
// as debris_step_stage_puffing_quarter. settle at either sign of the configured
// x angle and zero z rotation. the piece never ages
DebrisHandler debris_step_stage_tilted;
// add debris_drag_fall to y velocity each step and multiply velocity and spin
// by scale. after debris_drag_delay, bounce a sphere off the stage without
// settling or adjusting spin.
//
// applying the world normal to a piece in object space gives the wrong bounce
// when the object is rotated
DebrisHandler debris_step_dragged;
// debris_step_bounce_puffing, but a slow bounce off any surface can bring the
// piece to rest, as debris_settle_margin says. no bounce does so at random
DebrisHandler debris_step_settle;
// debris_settle_side, at an index of debris_steps
DebrisHandler debris_step_settle_side;
// debris_settle_side with a one in two chance of spawning drifts each early
// step
DebrisHandler debris_step_settle_side_drifting;
// both handlers above use this version of debris_step_stage_puffing_side. the z
// pull assumes a spin of 10 degrees. after DEBRIS_LATE_STEPS each bounce has a
// one in 32 chance of stopping the piece
DebrisHandler debris_settle_side;

// the next three handlers build the transform for debris_draw_as_stepped. their
// rotation order differs from debris_piece_turn for multi-axis rotations

// test the lowest corner of a square against the stage. the flatter the square
// lands, the less it rebounds. ignore GROUP_KIND_PASSED_OVER. after
// DEBRIS_LATE_STEPS each bounce has a one in 32 chance of stopping the piece
//
// a wall bounce can leave the lowest corner inside the wall. after move step
// 10, pushing the piece out also makes x velocity nonnegative regardless of the
// wall normal
DebrisHandler debris_step_flat;
// sway around a pivot above the piece without gravity or collision until
// debris_topple_tip_age. after tipping, debris_step_topple_bounce advances age
// a second time each step. pieces with zero life never tip
DebrisHandler debris_step_topple;
// test the lowest corner of a rectangle against the stage. width spans z about
// the origin. length extends up from the origin, or down for negative
// position[1]. rotate about the piece position plus the configured position
//
// apply debris_topple_fall and remove a fraction of y velocity equal to scale.
// settle on the side at a quarter turn about z. spins[1] damps x spin. y spin
// never decays
DebrisHandler debris_step_topple_bounce;

// queue active nodes until expiry. pieces with zero life never fade

// draw in the object's space, fading over the last third of the life
DebrisHandler debris_draw_on_current;
// draw in the world, fading over the last half of the life
DebrisHandler debris_draw_on_base;
// draw at the matrix the step set, fading over the last half of the life
DebrisHandler debris_draw_as_stepped;

#endif
