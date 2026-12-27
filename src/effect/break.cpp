// throw one piece of a unit

#include "effect/kinds.h"
#include "effect/break.h"
#include "effect/effect.h"
#include "effect/trail.h"
#include "math/angle.h"
#include "math/random.h"
#include "math/transform.h"
#include "particle/emit.h"
#include "particle/particle.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// the eight launch directions use the unit's local axes. side zero
// points forward. successive sides turn toward negative x
#define BREAK_POS_Z 0
#define BREAK_NEG_X_POS_Z 1
#define BREAK_NEG_X 2
#define BREAK_NEG_X_NEG_Z 3
#define BREAK_NEG_Z 4
#define BREAK_POS_X_NEG_Z 5
#define BREAK_POS_X 6
#define BREAK_POS_X_POS_Z 7

#define PIECE_FALL 0.5F
// a piece's speed to each side and ahead, in units a step
#define SPEED_LEAST 0.02F
#define SPEED_MOST 0.07F
// its spin about each axis, in radians a step
#define SPIN_LEAST 0.0F
#define SPIN_MOST DEGREES_RADIANS(20.0F)
// CHAR_HAIKI and CHAR_HAMU scale speed by 1 + size * SIZE_SCALE
#define SIZE_SCALE (1.0F / 256.0F)
#define SPEED_SIZED_MOST 0.14F
#define SPIN_HAIKI_LEAST DEGREES_RADIANS(2.0F)
#define SPIN_HAIKI_MOST DEGREES_RADIANS(7.0F)
#define SPIN_HAMU_LEAST DEGREES_RADIANS(15.0F)
// lifetimes in steps. pieces without a time limit settle and fade after
// PIECE_BOUNCES impacts
#define PIECE_LIFE 60
#define PIECE_GUURU_LIFE 45
#define PIECE_BOUNCES 2
// vertical launch speed in units per step. add a random fraction of LIFT_SPREAD
// to the minimum, or subtract it for BREAK_LIFT_DOWN
#define LIFT_UP_LEAST 0.1F
#define LIFT_HIGH_LEAST 0.15F
#define LIFT_SPREAD 0.05F

void unit_piece_throw(ModelNode **parts, short size, Unit *unit, short layout,
                      char side, short lift)
{
    Particle piece;
    particle_reset(&piece);
    piece.kind = EFFECT_BROKEN_PIECE;
    piece.unit = unit;
    // @hack redundant: unk_1f4, the float in the bounces' place, cleared
    // again after particle_reset
    piece.unk_1f4 = 0.0F;
    piece.fall = PIECE_FALL;
    // @hack redundant: collides cleared again after particle_reset
    piece.collides = 0;
    float speed_most = SPEED_MOST;
    float speed_least = SPEED_LEAST;
    float spin_most = SPIN_MOST;
    float spin_least = SPIN_LEAST;
    // @bug logic: the family isn't tested, so an object or an item of the same
    // number is taken for the character
    switch (unit->kind) {
    case CHAR_HAIKI: {
        float scale = size * SIZE_SCALE + 1.0F;
        spin_most = SPIN_HAIKI_MOST;
        spin_least = SPIN_HAIKI_LEAST;
        speed_most = scale * SPEED_SIZED_MOST;
        speed_least *= scale;
        piece.life = PIECE_LIFE;
        break;
    }
    case CHAR_HAMU: {
        float scale = size * SIZE_SCALE + 1.0F;
        // @hack redundant: spin_most already holds SPIN_MOST
        spin_most = SPIN_MOST;
        spin_least = SPIN_HAMU_LEAST;
        speed_most = scale * SPEED_SIZED_MOST;
        speed_least *= scale;
        piece.life = PIECE_LIFE;
        break;
    }
    case CHAR_UFO:
        // @hack redundant: piece.fall already holds PIECE_FALL
        piece.fall = PIECE_FALL;
        piece.life = PIECE_LIFE;
        break;
    case CHAR_GUURU:
        piece.life = PIECE_GUURU_LIFE;
        break;
    default:
        piece.collides = 1;
        piece.life = PARTICLE_LIFE_UNTIL_REMOVED;
        piece.bounces = PIECE_BOUNCES;
        if (unit->kind == CHAR_ARMY || unit->kind == CHAR_M_ARM) {
            // @hack redundant: the next call frees the trail anyway
            unit_trail_set(EFFECT_LINE_TRAIL, unit, TRAIL_SET_LET_GO, 0);
            unit_trail_end(unit, TRAIL_LINES);
        } else if (unit->kind == CHAR_KAGE) {
            effects_end_on_unit(EFFECT_KAGE_GLOW, unit);
            effects_end_on_unit(EFFECT_KAGE_GLOW_26, unit);
        }
    }
    float speed_range = speed_most - speed_least;
    float spin_range = spin_most - spin_least;
    float across = random_fraction() * speed_range + speed_least;
    float ahead = random_fraction() * speed_range + speed_least;
    float spin_x = random_fraction() * spin_range + spin_least;
    float spin_y = random_fraction() * spin_range + spin_least;
    float spin_z = random_fraction() * spin_range + spin_least;
    // layout pieces roll in the direction of travel. loose pieces tumble
    // around all three axes
    if (layout >= 0) {
        switch (side) {
        case BREAK_POS_Z:
            piece.velocity.z = ahead;
            piece.spin.x = spin_x;
            break;
        case BREAK_NEG_X_POS_Z:
            piece.velocity.x = -across;
            piece.velocity.z = ahead;
            piece.spin.x = spin_x;
            piece.spin.z = spin_z;
            break;
        case BREAK_NEG_X:
            piece.velocity.x = -across;
            piece.spin.z = spin_z;
            break;
        case BREAK_NEG_X_NEG_Z:
            piece.velocity.x = -across;
            // @bug logic: reusing across for z makes both components equal
            // even when the random forward and lateral speeds differ
            piece.velocity.z = -across;
            piece.spin.x = -spin_x;
            piece.spin.z = spin_z;
            break;
        case BREAK_NEG_Z:
            piece.velocity.z = -ahead;
            piece.spin.x = -spin_x;
            break;
        case BREAK_POS_X_NEG_Z:
            piece.velocity.x = across;
            piece.velocity.z = -ahead;
            piece.spin.x = -spin_x;
            piece.spin.z = -spin_z;
            break;
        case BREAK_POS_X:
            piece.velocity.x = across;
            piece.spin.z = -spin_z;
            break;
        case BREAK_POS_X_POS_Z:
            piece.velocity.x = across;
            piece.velocity.z = ahead;
            piece.spin.x = spin_x;
            piece.spin.z = -spin_z;
            break;
        }
    } else {
        switch (side) {
        case BREAK_POS_Z:
            piece.velocity.z = ahead;
            piece.spin.x = spin_x;
            piece.spin.y = spin_y;
            piece.spin.z = spin_z;
            break;
        case BREAK_NEG_X_POS_Z:
            piece.velocity.x = -across;
            piece.velocity.z = ahead;
            piece.spin.x = spin_x;
            piece.spin.y = spin_y;
            piece.spin.z = spin_z;
            break;
        case BREAK_NEG_X:
            piece.velocity.x = -across;
            piece.spin.x = spin_x;
            piece.spin.y = spin_y;
            piece.spin.z = spin_z;
            break;
        case BREAK_NEG_X_NEG_Z:
            piece.velocity.x = -across;
            // @bug logic: z reuses the lateral speed here too
            piece.velocity.z = -across;
            piece.spin.x = spin_x;
            piece.spin.y = spin_y;
            piece.spin.z = spin_z;
            break;
        case BREAK_NEG_Z:
            piece.velocity.z = -ahead;
            piece.spin.x = spin_x;
            piece.spin.y = spin_y;
            piece.spin.z = spin_z;
            break;
        case BREAK_POS_X_NEG_Z:
            piece.velocity.x = across;
            piece.velocity.z = -ahead;
            piece.spin.x = spin_x;
            piece.spin.y = spin_y;
            piece.spin.z = spin_z;
            break;
        case BREAK_POS_X:
            piece.velocity.x = across;
            piece.spin.x = spin_x;
            piece.spin.y = spin_y;
            piece.spin.z = spin_z;
            break;
        case BREAK_POS_X_POS_Z:
            piece.velocity.x = across;
            piece.velocity.z = ahead;
            piece.spin.x = spin_x;
            piece.spin.y = spin_y;
            piece.spin.z = spin_z;
            break;
        }
    }
    switch (lift) {
    case BREAK_LIFT_UP:
        piece.velocity.y = random_fraction() * LIFT_SPREAD + LIFT_UP_LEAST;
        break;
    case BREAK_LIFT_DOWN:
        piece.velocity.y -= random_fraction() * LIFT_SPREAD;
        break;
    case BREAK_LIFT_HIGH:
        piece.velocity.y = random_fraction() * LIFT_SPREAD + LIFT_HIGH_LEAST;
        break;
    }
    matrix_transform_point(&unit->matrices[0], &piece.velocity.x,
                           &piece.velocity.x);
    matrix_transform_point(&unit->matrices[0], &piece.spin.x, &piece.spin.x);
    while (*parts) {
        piece.nodes[piece.node_count] = *parts;
        if (++piece.node_count >= PARTICLE_NODES) {
            break;
        }
        parts++;
    }
    effect_broken_piece_emit(&piece, unit);
}
