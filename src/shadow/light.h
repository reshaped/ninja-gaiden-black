// shadow cameras, focus fades and stage overrides for shadow receivers,
// textures and exclusion boxes
#ifndef SHADOW_LIGHT_H
#define SHADOW_LIGHT_H

#include "math/vector.h"
#include "shadow/buffer.h"
#include "stage/piece.h"

struct D3DTexture;
struct Stage;
struct TurnedBox;
struct Unit;

// aim from shadow_eye at the sphere in shadow_target. w holds the radius or
// SHADOW_TARGET_CASTERS to aim at the casters instead
extern Vector shadow_eye;
extern Vector shadow_target;
#define SHADOW_TARGET_CASTERS (-1.0F)

// eye distance in multiples of the light direction's length
#define SHADOW_EYE_DISTANCE 17.0F

// write point - distance * direction and preserve to->w
inline void shadow_light_behind(Vector *to, const Vector *point,
                                const Vector *direction, float distance)
{
    to->x = point->x - direction->x * distance;
    to->y = point->y - direction->y * distance;
    to->z = point->z - direction->z * distance;
}

// aim at the casters from eye. save target in xyz even though
// SHADOW_TARGET_CASTERS ignores it
inline void shadow_light_store(const Vector *eye, const Vector *target)
{
    vector_copy3(&shadow_eye, eye);
    vector_copy3(&shadow_target, target);
    shadow_target.w = SHADOW_TARGET_CASTERS;
}

// copy point to target with the given w. place eye as in shadow_light_behind
inline void shadow_light_place(Vector *target, Vector *eye, const Vector *point,
                               const Vector *direction, float distance, float w)
{
    float at[3];
    float behind[3];
    at[0] = point->x;
    at[1] = point->y;
    at[2] = point->z;
    behind[0] = at[0] - direction->x * distance;
    behind[1] = at[1] - direction->y * distance;
    behind[2] = at[2] - direction->z * distance;
    eye->x = behind[0];
    eye->y = behind[1];
    eye->z = behind[2];
    target->x = at[0];
    target->y = at[1];
    target->z = at[2];
    target->w = w;
}

// optional receiver rules per stage. a null list accepts every piece. stage and
// mesh pairs count only in the section selected by the buffer's key
extern unsigned short *stage_shadow_rules[STAGES][SHADOW_BUFFERS];
// stage index and mesh key per buffer. focus_shadow_begin selects the focus
// rules. stages select the caster rules
extern unsigned short shadow_rule_slot_stages[SHADOW_BUFFERS];
extern unsigned short shadow_rule_slot_keys[SHADOW_BUFFERS];

// a stage's end must set null, or the next stage in its slot keeps the rules
void stage_shadow_rules_set(struct Stage *stage, unsigned short *rules,
                            unsigned char buffer);
// use the stage and mesh under the probe or STAGE_NONE and 0.
// shadow_direction_follow always probes at the player
void shadow_rule_slot_probe(struct Unit *unit, int buffer);
// the key mesh always receives shadows. STAGE_NONE and stages without rules
// allow every mesh
int shadow_rule_allows(int buffer, int stage_id, int mesh);

// rewrite the texture header as D3DFMT_LIN_D24S8. requires a valid texture and
// leaks a surface holding a reference to it
void caster_shadow_texture_set(D3DTexture *texture);
void focus_shadow_texture_set(D3DTexture *texture);

// characters inside these boxes cast no shadow volumes. boxes use map space.
// size[0] == -1 ends the list
extern const struct TurnedBox *stage_shadow_boxes[STAGES];
// a stage's end must set null, or the next stage in its slot keeps the boxes
void stage_shadow_boxes_set(struct Stage *stage, const struct TurnedBox *boxes);
// return 0 for characters inside a stage shadow box. the three faces opposite
// the corner ignore box rotation
int unit_outside_shadow_boxes(struct Unit *unit);

// the way the light shines in the world. a blend can leave it shorter than 1
extern Vector shadow_direction;
// blend duration and remaining steps freeze while paused
extern int shadow_direction_blending;
extern unsigned int shadow_direction_steps;
extern unsigned int shadow_direction_steps_left;
// shadow_direction as the scene's start found it, for shadow_scene_end
extern Vector shadow_direction_before_scene;

// tilt below horizontal, turn from -x toward +z in map space. ANGLE_TURN is a
// full turn
void shadow_direction_set(int tilt, int turn);
// the tilt and turn that a reset and a scene's start set
#define SHADOW_DIRECTION_RESET_TILT 0x3300
#define SHADOW_DIRECTION_RESET_TURN 0xe400
// blend toward a world direction. the map frame still rotates the light until
// the first step. zero steps calls shadow_direction_set with map-space angles
void shadow_direction_aim(int tilt, int turn, unsigned int steps);
// step the blend. one must be running: it divides by shadow_direction_steps
void shadow_direction_blend_step(void);
// update shadow direction and fades for player movement on poles, wires and
// edges, then place the ground probe
void shadow_direction_follow(void);

// focus shadow phases. each tracks its duration and remaining steps
#define SHADOW_FADE_AWAY 0
#define SHADOW_FADE_GONE 1
#define SHADOW_FADE_BACK 2
extern int shadow_fade_on;
extern int shadow_fade_phase;
extern unsigned int shadow_fade_away_steps;
extern unsigned int shadow_fade_away_left;
extern unsigned int shadow_fade_gone_steps; // nothing reads it
extern unsigned int shadow_fade_gone_left;
extern unsigned int shadow_fade_back_steps;
extern unsigned int shadow_fade_back_left;

#define SHADOW_FADE_FOREVER (-1) // the steps of a phase that never ends
// pause holds all three timers. zero gone skips the fade out and begins fully
// faded. zero back ends the entire fade on its first step
void shadow_fade_start(int away, int gone, int back);
void shadow_fade_step(void);

// put the light, the views' rolls and the focus buffer's texture back as they
// were before the scene
void shadow_scene_end(void);
// last frame's load in percent. use the higher of CPU and GPU load, or just CPU
// load during a cutscene
float frame_load(void);

#endif
