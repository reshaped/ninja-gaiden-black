// pulsing shade in STG_TOWER_01, thrown particles in STG_TOWER_06, and the tilt
// STG_TOWER_01 shares with STG_BOFF_03

#include <math.h>
#include <stdlib.h>
#include "game/frame.h"
#include "game/play.h"
#include "map/frame.h"
#include "map/ids.h"
#include "map/map.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model/stage_mesh.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/pass_states.h"
#include "scene/scene.h"
#include "screen/shade.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/receiver.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/piece.h"
#include "stage/set/tower.h"
#include "stage/stage.h"
#include "unit/unit.h"

// a particle every spawn place throws. its point is in the place's space
struct SpawnPoint {
    float x;
    float y;
    float z;
    short mesh;
    // 1 where the point is within INWARD_RADIUS of the place's y axis. the
    // particle then drifts toward that axis, else away from it
    short inward;
};
#define INWARD_RADIUS 6.5F

// in the map's space
struct SpawnPlace {
    float x;
    float y;
    float z;
    int angle; // its turn about y
};

#define SPAWN_POINTS 19
#define SPAWN_PLACES 28

// the mesh whose part HEIGHT_PART shows by the player's height, for up to
// SHOWN_PIECES pieces
#define HEIGHT_MESH 1
#define HEIGHT_PART 5
#define SHOWN_PIECES 28
// how far above the player a piece may stand and still show the part
#define SHOWN_ABOVE_PLAYER 12.0F

SpawnPoint tower_06_spawn_points[SPAWN_POINTS] = {
#include "stage/set/tower_spawns/tower_06_spawn_points.inc"
};

SpawnPlace tower_06_spawn_places[SPAWN_PLACES] = {
#include "stage/set/tower_spawns/tower_06_spawn_places.inc"
};

unsigned short tower_01_rules[40] = {
#include "stage/set/tower_spawns/tower_01_rules.inc"
};

Vector tower_01_shade_tint = {
#include "stage/set/tower_spawns/tower_01_shade_tint.inc"
};

Vector tower_01_shade_constant = {
#include "stage/set/tower_spawns/tower_01_shade_constant.inc"
};

// whether each piece shows its part. tower_06_part_shown_set reads them as the
// queue draws
int tower_06_parts_shown[SHOWN_PIECES];

float tower_01_pulse = 0;

// an angle, which PULSE_PHASE_STEP turns at each step. the level,
// tower_01_pulse, moves while half the angle is within a quarter turn of 0, and
// rests at 0 otherwise
int tower_01_pulse_phase = 0;

ParticleList *tower_06_spawns = 0;

int tower_end(Stage *stage, StageMessage *message)
{
    if (message->id == STG_TOWER_06) {
        if (tower_06_spawns) {
            particle_list_free(tower_06_spawns);
            tower_06_spawns = 0;
        }
        stage_signal_clear(STG_TOWER_06, TOWER_06_THROW_SIGNAL);
    }
    stage_shadow_rules_set(stage, 0, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, 0, SHADOW_BUFFER_CASTER);
    return 0;
}

// shade gray levels at zero and the increment at full strength
#define SHADE_TINT 0.4F
#define SHADE_TINT_RISE 0.6F
#define SHADE_CONSTANT 0.2F
#define SHADE_CONSTANT_RISE 0.1F

void tower_01_shade_set(void)
{
    float tint = tower_01_pulse * SHADE_TINT_RISE + SHADE_TINT;
    float constant = tower_01_pulse * SHADE_CONSTANT_RISE + SHADE_CONSTANT;
    tower_01_shade_tint.x = tower_01_shade_tint.y = tower_01_shade_tint.z =
        tint;
    tower_01_shade_constant.x = tower_01_shade_constant.y =
        tower_01_shade_constant.z = constant;
    screen_shade_set(&tower_01_shade_tint, &tower_01_shade_constant, 0, 0, 0);
}

#define PULSE_STEPS 45 // the steps of a rest, and of a move
#define PULSE_PHASE_STEP (ANGLE_TURN / PULSE_STEPS)
#define SWING_HEIGHT 0.25F

// @hack redundant: the pulse already lies between least and 1
static inline void pulse_clamp(float least)
{
    if (tower_01_pulse > 1.0F) {
        tower_01_pulse = 1.0F;
    } else if (tower_01_pulse < least) {
        tower_01_pulse = least;
    }
}

void tower_01_pulse_step(StageMessage *message)
{
    if (message->id != STG_TOWER_01) {
        return;
    }
    if (stage_signal_find(STG_TOWER_01, TOWER_01_PULSE_SIGNAL)) {
        if (!world_paused) {
            tower_01_pulse_phase += PULSE_PHASE_STEP;
        }
        tower_01_pulse =
            (cos(angle_radians(tower_01_pulse_phase)) + 1.0F) * 0.5F;
        if (cos(angle_radians(tower_01_pulse_phase / 2)) <= 0.0F) {
            tower_01_pulse = 0.0F;
        } else {
            pulse_clamp(0.0F);
        }
    } else if (stage_signal_find(STG_TOWER_01, TOWER_01_SWING_SIGNAL)) {
        if (!world_paused) {
            tower_01_pulse_phase += PULSE_PHASE_STEP;
        }
        tower_01_pulse =
            sin(angle_radians(tower_01_pulse_phase)) * -SWING_HEIGHT;
        if (cos(angle_radians(tower_01_pulse_phase / 2)) <= 0.0F) {
            tower_01_pulse = 0.0F;
        } else {
            pulse_clamp(-1.0F);
        }
    } else {
        tower_01_pulse_phase = ANGLE_HALF_TURN;
        tower_01_pulse = 0.0F;
    }
    if (stage_signal_find(STG_TOWER_01, TOWER_01_SHADE_SIGNAL)) {
        tower_01_shade_set();
    }
}

// the share of TILT_DEGREES the tilt gains for each unit along z
#define TILT_PER_UNIT 0.05F
#define TILT_DEGREES 180.0F
// apply the tilt only if the sum of squared matrix differences from identity
// exceeds TILT_MOVED_LEAST
#define TILT_MOVED_LEAST 1e-6F

int tower_tilt_step(void)
{
    unsigned short map = map_current;
    // @bug memory: while player_stage_index is STAGE_NONE, the id is read past
    // the end of stages
    if (map == MAP_CORE_01) {
        if (stages[player_stage_index].id != STG_TOWER_01) {
            return 1;
        }
    } else if (map != MAP_BOFF_01 ||
               stages[player_stage_index].id != STG_BOFF_03) {
        return 1;
    }
    Vector at = units[0].positions[0];
    matrix_push_base();
    matrix_load_inverse(&map_frames[map_frame_current].to_world);
    matrix_transform_point(&matrix_current, &at.x, &at.x);
    matrix_pop(1);
    float tilt;
    if (map == MAP_CORE_01) {
        tilt = (at.z - 24.0F) * TILT_PER_UNIT;
        if (tilt > 1.0F) {
            tilt = 1.0F;
        } else if (tilt < 0.0F) {
            tilt = 0.0F;
        }
        if (at.y >= 13.0F) {
            tilt = 0.0F;
        }
    } else {
        tilt = (at.z + 98.0F) * TILT_PER_UNIT;
        if (tilt > 1.0F) {
            tilt = 1.0F;
        } else if (tilt < 0.0F) {
            tilt = 0.0F;
        }
        if (at.x > -103.0F || at.x < -113.0F || at.z > -60.0F) {
            tilt = 0.0F;
        }
    }
    float degrees = tilt * TILT_DEGREES;
    int angle = angle_from_degrees_by_reciprocal(degrees);
    matrix_push_base();
    {
        Vector pivot;
        if (map == MAP_CORE_01) {
            vector_set(&pivot, -1.1F, -3.0F, 0.0F, 0.0F);
        } else {
            vector_set(&pivot, -108.65F, 18.25F, 0.0F, 0.0F);
        }
        // @hack redundant: matrix_push_base made matrix_base current already
        matrix_copy_inline(&matrix_current, &matrix_base);
        matrix_translate(&pivot.x);
        matrix_rotate_z(angle);
        vector_scale(&pivot, &pivot, -1.0F);
        matrix_translate(&pivot.x);
    }
    // compute the change from the frame's current tilt to the requested tilt
    Matrix change;
    Matrix moved;
    matrix_copy_inline(&change, &matrix_current);
    matrix_load_inverse(&map_frames[map_frame_current].to_world_kept);
    matrix_product(&matrix_current, &map_frames[map_frame_current].to_world,
                   &matrix_current);
    matrix_copy_inline(&moved, &matrix_current);
    matrix_load_inverse(&moved);
    matrix_product(&matrix_current, &change, &matrix_current);
    matrix_copy_inline(&change, &matrix_current);
    float difference = 0.0F;
    // @hack redundant: matrix_base copied to be compared
    matrix_copy_inline(&moved, &matrix_base);
    for (int i = 0; i < 16; i++) {
        float d = change.m[i] - moved.m[i];
        difference += d * d;
    }
    if (difference > TILT_MOVED_LEAST) {
        map_frame_rebase(&change);
    }
    matrix_stack_pop();
    return 0;
}

// magnitude of Particle.fall. rising particles use the negative value
#define SPAWN_FALL 0.5F
// a falling particle's spin about x and about y is up to half of this either
// way, in radians a step
#define FALL_SPIN_SPAN (HALF_TURN_RADIANS / 20)
// the share of its drift that a particle keeps at each step
#define DRIFT_KEPT 0.975F
#define PUFF_MESH 0x22
#define PUFF_LIFE 60
#define PUFF_FALL 0.05F
// a puff's alpha, until the last two fifths of its life fade it out
#define PUFF_ALPHA 0.8F

extern "C" {
// hold still until fall_age, then shed a puff and fall. rise from rise_age
// onward, skipping the drop if that time has already passed
void tower_06_spawn_particle_step(ParticleList *list, Particle *particle)
{
    if (!particle->is_puff) {
        if (particle->fall_age <= particle->age && 0.0F == particle->fall) {
            particle->fall = SPAWN_FALL;
            particle->spin.x = (random_fraction() - 0.5F) * FALL_SPIN_SPAN;
            particle->spin.y = (random_fraction() - 0.5F) * FALL_SPIN_SPAN;
            particle->spin.z = 0.0F;
            particle->velocity.x = particle->vars[0].x;
            particle->velocity.z = particle->vars[0].z;
            Vector spread;
            Particle puff;
            particle_reset(&puff);
            puff.fall = PUFF_FALL;
            puff.is_puff = 1;
            puff.life = PUFF_LIFE;
            puff.trail_count = 0;
            // @hack redundant: particle_reset leaves this color
            puff.color = OPAQUE_WHITE;
            puff.model = particle->model;
            puff.meshes = 0;
            puff.kind = 0;
            puff.faces_camera = 1;
            puff.mesh = PUFF_MESH;
            vector_copy3(&puff.position, &particle->position);
            puff.size.x = puff.size.y = puff.size.z =
                random_fraction() * 3.0F + 5.0F;
            puff.angles.z = (random_fraction() - 0.5F) * HALF_TURN_RADIANS;
            puff.spin.z =
                (random_fraction() - 0.5F) * (TURN_RADIANS / TURN_DEGREES);
            // @bug uninitialized: spread is never set. particle_emit multiplies
            // it by 0, so an infinity or a NaN in it makes the velocity NaN
            particle_emit(tower_06_spawns, &puff, &spread.x);
        }
        if (particle->rise_age <= particle->age && 0.0F != particle->fall) {
            particle->fall = -SPAWN_FALL;
        }
        particle->velocity.x *= DRIFT_KEPT;
        particle->velocity.z *= DRIFT_KEPT;
        particle->alpha = 1.0F;
    } else {
        float alpha = (1.0F - (float)particle->age / particle->life) * 2.0F;
        // @hack redundant: a clamp at 0. the list drops the puff before its
        // alpha falls so low
        if (alpha > PUFF_ALPHA) {
            alpha = PUFF_ALPHA;
        } else if (alpha < 0.0F) {
            alpha = 0.0F;
        }
        particle->alpha = alpha;
    }
}
}

// the meshes whose pieces the throw hides
#define THROWN_FIRST_MESH 1
#define THROWN_SECOND_MESH 0x19
// the first particle's fall_age. each after it falls a step later
#define FIRST_FALL 20
#define SPAWN_LIFE 1200
#define THROW_ALPHA 0.99999952F // the first step makes it 1
#define DRIFT_SPEED 0.125F

// @hack link: message, unused, which keeps tower_step passing it to
// tower_06_spawns_step
int tower_06_spawns_emit(Stage *stage, StageMessage *message)
{
    for (int i = 0; i < stage->count; i++) {
        StagePiece *piece = &stage->pieces[i];
        if (piece->mesh == THROWN_FIRST_MESH && piece->node) {
            piece->node->shown = 0;
        }
        if (piece->mesh == THROWN_SECOND_MESH && piece->node) {
            piece->node->shown = 0;
        }
    }
    matrix_stack_push();
    for (int pass = 0; pass != 1; ++pass) {
        Matrix placed;
        Particle particle;
        unsigned int place_fall = FIRST_FALL;
        SpawnPlace *place = tower_06_spawn_places;
        for (int n = SPAWN_PLACES; n; n--, place++) {
            matrix_copy_inline(&matrix_current,
                               &map_frames[stage->map_frame].to_world);
            matrix_translate_xyz_in_grouped(place->x, place->y, place->z,
                                            &matrix_current);
            matrix_rotate_y(place->angle);
            // @hack redundant: a copy that nothing reads
            matrix_copy_inline(&placed, &matrix_current);
            unsigned int fall = place_fall;
            for (unsigned int j = 0; j < SPAWN_POINTS; j++, fall++) {
                Vector point;
                Vector toward;
                Vector spread = {0.0F};
                point.x = tower_06_spawn_points[j].x;
                point.y = tower_06_spawn_points[j].y;
                point.z = tower_06_spawn_points[j].z;
                point_transform_inline(&point.x, &point.x, &matrix_current);
                // the way out from the place's y axis past the point, scattered
                // by up to 2 along x and z
                toward.x =
                    ((rand() * (1.0F / (RAND_MAX + 1)) - 0.5F) * 2.0F) * 2.0F +
                    tower_06_spawn_points[j].x;
                toward.y = 0.0F;
                toward.z =
                    ((rand() * (1.0F / (RAND_MAX + 1)) - 0.5F) * 2.0F) * 2.0F +
                    tower_06_spawn_points[j].z;
                matrix_transform_direction(&matrix_current, &toward.x,
                                           &toward.x);
                particle_reset(&particle);
                particle.alpha = THROW_ALPHA;
                particle.position.x = point.x;
                particle.position.y = point.y;
                particle.position.z = point.z;
                particle.life = SPAWN_LIFE;
                particle.trail_count = 0;
                // @hack redundant: particle_reset leaves this color, and
                // faces_camera and the angles' x and z as they are set below
                particle.color = OPAQUE_WHITE;
                particle.fall = 0.0F;
                particle.model = stage->model;
                particle.meshes = 0;
                particle.kind = 0;
                particle.faces_camera = 0;
                particle.mesh = tower_06_spawn_points[j].mesh;
                particle.angles.x = 0.0F;
                // @hack type: cast place->angle to short instead of multiplying
                // the int directly
                particle.angles.y = (short)place->angle * ANGLE_TO_RADIANS;
                particle.angles.z = 0.0F;
                // @hack redundant: a nudge to angles of 0, which would face the
                // camera only in particle_list_queue_meshes. this list doesn't
                // draw by it
                if (vector_dot_inline(&particle.angles, &particle.angles) <=
                    0.0F) {
                    particle.angles.z = 0.00001F;
                }
                particle.fall_age = fall;
                particle.rise_age =
                    steps_per_second * 9 - (steps_per_second >> 1);
                particle.is_puff = 0;
                particle.vars[0].x = toward.x;
                particle.vars[0].y = toward.y;
                particle.vars[0].z = toward.z;
                vector_set_length(&particle.vars[0], &particle.vars[0],
                                  DRIFT_SPEED);
                if (tower_06_spawn_points[j].inward) {
                    vector_scale(&particle.vars[0], &particle.vars[0], -1.0F);
                }
                particle_emit(tower_06_spawns, &particle, &spread.x);
            }
            place_fall = fall;
        }
    }
    matrix_stack_pop();
    return 0;
}

int tower_06_spawns_step(Stage *stage, StageMessage *message)
{
    if (stage_signal_find(STG_TOWER_06, TOWER_06_THROW_SIGNAL)) {
        tower_06_spawns_emit(stage, message);
        stage_signal_clear(STG_TOWER_06, TOWER_06_THROW_SIGNAL);
    }
    return 0;
}

#define SPAWNS_DEPTH 10.0F

int tower_06_spawns_start(Stage *stage)
{
    ParticleList *list = particle_list_take(stage->model, PARTICLE_DRAW_QUEUED,
                                            tower_06_spawn_particle_step, 0);
    tower_06_spawns = list;
    if (list) {
        list->last_index_limit += SPAWN_PLACES * SPAWN_POINTS;
        // @hack redundant: only a particle with meshes reads meshes_end, and
        // none here has any
        list->meshes_end = PARTICLE_MESHES_REMOVE;
        list->key.depth = SPAWNS_DEPTH;
    }
    for (unsigned int i = 0; i < SPAWN_POINTS; i++) {
        tower_06_spawn_points[i].inward =
            sqrt(tower_06_spawn_points[i].x * tower_06_spawn_points[i].x +
                 tower_06_spawn_points[i].z * tower_06_spawn_points[i].z) <
            INWARD_RADIUS;
    }
    return 0;
}

// the call of a STATE_CALL_WITH_MATERIAL command: show the part that has
// material where *shown is 1, else hide it
void tower_06_part_shown_set(const int *shown, Material *material)
{
    if (material && shown) {
        material->shown = *shown;
    }
}

int tower_06_parts_shown_update(Stage *stage)
{
    int queued = 0;
    int forced = scene_current != SCENE_NONE;
    matrix_stack_push();
    matrix_load_inverse(&map_frames[stage->map_frame].to_world);
    Vector player;
    matrix_transform_point(&matrix_current, &player.x,
                           &units[0].positions[0].x);
    int *shown = tower_06_parts_shown;
    // @hack spelling: break when stage->count <= i. the loop condition could
    // include i < stage->count instead
    for (int i = 0; i < STAGE_PIECES; i++) {
        if (stage->count <= i) {
            break;
        }
        StagePiece *piece = &stage->pieces[i];
        if (!piece->used || !piece->shown || piece->mesh != HEIGHT_MESH) {
            continue;
        }
        ModelNode *node = piece->node;
        if (!node || !node->shown) {
            continue;
        }
        Vector at;
        matrix_current_transform_point(&at.x, &piece->position.x);
        *shown = (player.y + SHOWN_ABOVE_PLAYER > at.y) | forced;
        PassStates *states =
            pass_states_find_or_add(&node->states, HEIGHT_PART);
        if (!states) {
            continue;
        }
        StateCommand *command = state_commands_take(1);
        if (!command) {
            continue;
        }
        command->second = (StateWord)shown;
        command->kind = STATE_CALL_WITH_MATERIAL;
        command->stage = STATE_STAGE_MATERIAL;
        command->first =
            (StateWord)STATE_MATERIAL_CALLBACK(tower_06_part_shown_set);
        command->next = states->draw;
        states->draw = command;
        shown++;
        queued++;
        if (queued >= SHOWN_PIECES) {
            break;
        }
    }
    matrix_stack_pop();
    return 0;
}

#define TOWER_01_MARKED_MESHES 4

int tower_01_receivers_start(Stage *stage, StageMessage *message)
{
    if (message->id == STG_TOWER_01) {
        stage_shadow_rules_set(stage, tower_01_rules, SHADOW_BUFFER_FOCUS);
        stage_shadow_rules_set(stage, tower_01_rules, SHADOW_BUFFER_CASTER);
        // @hack redundant: meshes[i] equals i for every mesh
        unsigned short meshes[TOWER_01_MARKED_MESHES] = {0, 1, 2, 3};
        for (unsigned int i = 0; i < TOWER_01_MARKED_MESHES; i++) {
            stage_mesh_stencil_set(stage, meshes[i], STENCIL_RECEIVES_SHADOW);
        }
    }
    return 0;
}
