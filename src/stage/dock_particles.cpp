// all docks share one speck pool and one puff pool

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "character/move.h"
#include "game/world.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "render/mesh_queue.h"
#include "save/saved_game.h"
#include "stage/dock.h"
#include "stage/stage.h"
#include "unit/unit.h"
#include "stage/dock_particles/values.inc"

#define POOL_PARTICLES 200 // the entries of each pool
#define FREE_LIFE (-1) // the life of a free entry
#define SPECK_COUNTDOWN_NONE (-1) // speck_countdown with nothing to count

// turn_rate and spin_rate share a sign. each magnitude ranges from
// PARTICLE_RATE to twice that
#define PARTICLE_RATE 436.5F

#define WAVER_ANGLE_MASK (ANGLE_QUARTER_TURN - 1)
#define FULL_ALPHA 0.5F // alpha while life is above FADE_STEPS
#define FADE_STEPS 30
#define DRIFT_Y 0.005F
#define SPECK_WIDTH_WAVER 0.0232F
#define SPECK_HEIGHT_WAVER 0.0171F

// the drift uses cos(turn) for x and y and sin(spin) for z
struct DockParticle {
    Vector position;
    float rise; // vertical drift for specks only
    float speed; // maximum x or z drift per step
    float speed_step; // added to speed each step
    float width;
    float height;
    float width_waver; // the most width and height change a step
    float height_waver;
    int turn; // angles, below ANGLE_TURN
    int spin;
    int turn_rate; // added to turn and spin each step
    int spin_rate;
    short life; // remaining steps minus one. negative when free
    char kind; // dock mesh selector
    char pad_3f;
};

void dock_speck_start(float scale);

// emission point relative to player part 1
Vector speck_origin = {
#include "stage/dock_particles/speck_origin.inc"
};

// repulsion points relative to their player parts
Vector speck_repel_part_1 = {
#include "stage/dock_particles/speck_repel_part_1.inc"
};
Vector speck_repel_part_0 = {
#include "stage/dock_particles/speck_repel_part_0.inc"
};

// new puffs reset the shared wind. puff_wind_decay scales it each step
float puff_wind_strength = PUFF_WIND_STRENGTH_INITIAL;
float puff_wind_decay = PUFF_WIND_DECAY_INITIAL;
Vector puff_wind_direction = {
#include "stage/dock_particles/puff_wind_direction.inc"
};

DockParticle dock_puffs[POOL_PARTICLES];

// underwater, emit specks in spells of one to four per step. running out of
// air during a spell triggers a burst of larger specks, then continuous
// emission until the player surfaces
char speck_bursting; // set from the burst until surfacing
int speck_countdown; // steps left in the spell or burst

Vector puff_wind; // what every puff moves by each step, besides its drift

DockParticle dock_specks[POOL_PARTICLES];

// unused pool. only the reset writes life
DockParticle unread_7a0340[POOL_PARTICLES];

void dock_particles_reset(Dock *dock)
{
    dock->particles_on = 0;
    dock->kind_2_mesh = 0;
    dock->kind_1_mesh = 0;
    dock->kind_0_mesh = 0;
    dock->unk_1c = 0;
    speck_bursting = 0;
    speck_countdown = SPECK_COUNTDOWN_NONE;
    DockParticle *speck = dock_specks;
    for (int i = 0; i < POOL_PARTICLES; i++, speck++) {
        speck->life = FREE_LIFE;
    }
    DockParticle *entry = unread_7a0340;
    for (int i = 0; i < POOL_PARTICLES; i++, entry++) {
        entry->life = FREE_LIFE;
    }
    DockParticle *puff = dock_puffs;
    for (int i = 0; i < POOL_PARTICLES; i++, puff++) {
        puff->life = FREE_LIFE;
    }
}

void dock_particles_set(Stage *stage, int kind_2_mesh, int kind_1_mesh,
                        int kind_0_mesh, int unk_1c)
{
    dock_particles_set_inline(stage, kind_2_mesh, kind_1_mesh, kind_0_mesh,
                              unk_1c);
}

#define SPELL_CHANCE 0.011F
#define SPELL_COUNTDOWN_LEAST 30
#define SPELL_COUNTDOWN_SPREAD 60
#define SPELL_SPECKS_LEAST 1
#define SPELL_SPECKS_SPREAD 4
#define BURST_STEPS 30
#define BURST_SPECKS_LEAST 2
#define BURST_SPECKS_SPREAD 10
#define BURST_SCALE 3.0F

void dock_specks_emit(void)
{
    if (units[0].move_class != MOVE_CLASS_UNDERWATER) {
        speck_countdown = SPECK_COUNTDOWN_NONE;
        speck_bursting = 0;
        return;
    }
    float air_share = saved_game.air * (1.0F / AIR_FULL);
    bool burst = false;
    if (!speck_bursting) {
        if (speck_countdown < 0) {
            if (random_fraction() * air_share < SPELL_CHANCE) {
                speck_countdown =
                    rand() % SPELL_COUNTDOWN_SPREAD + SPELL_COUNTDOWN_LEAST;
            }
            return;
        }
        speck_countdown--;
        if (saved_game.air == 0) {
            speck_bursting = 1;
            speck_countdown = BURST_STEPS;
            burst = true;
        }
    } else if (speck_countdown >= 0) {
        speck_countdown--;
        if (speck_countdown >= 0) {
            burst = true;
        }
    }
    if (burst) {
        for (int count = rand() % BURST_SPECKS_SPREAD + BURST_SPECKS_LEAST;
             count; count--) {
            dock_speck_start(BURST_SCALE);
        }
    } else {
        for (int count = rand() % SPELL_SPECKS_SPREAD + SPELL_SPECKS_LEAST;
             count; count--) {
            dock_speck_start(1.0F);
        }
    }
}

#define SPECK_KIND_0_SHARE 0.9F
#define SPECK_LIFE 27

// emit at speck_origin if a pool slot is free
void dock_speck_start(float scale)
{
    DockParticle *speck = dock_specks;
    unsigned int i;
    for (i = 0; i < POOL_PARTICLES; i++, speck++) {
        if (speck->life < 0) {
            break;
        }
    }
    if (i == POOL_PARTICLES) {
        return;
    }
    __declspec(align(16)) Matrix part;
    matrix_product(&part, &units[0].matrices[UNIT_OWN_MATRICES + 1],
                   &units[0].matrices[0]);
    part._41 = units[0].points[1].x;
    part._42 = units[0].points[1].y;
    part._43 = units[0].points[1].z;
    Vector at;
    point_transform_inline(&at.x, &speck_origin.x, &part);
    speck->position.x = at.x;
    speck->position.y = at.y;
    speck->position.z = at.z;
    float first = random_fraction();
    float second = random_fraction();
    float size;
    // @bug logic: random_fraction never reaches 1, so no speck is of kind 2
    if (first < SPECK_KIND_0_SHARE) {
        size = second * 0.75F + 0.5F;
        speck->kind = 0;
    } else if (first < 1.0F) {
        speck->kind = 1;
        float third = random_fraction();
        size = third * third * 0.9F + 0.1F;
    } else {
        speck->kind = 2;
        size = (random_fraction() + 1.0F) * 0.5F;
    }
    size *= scale;
    speck->width = size;
    speck->height = size;
    speck->width_waver = SPECK_WIDTH_WAVER;
    speck->height_waver = SPECK_HEIGHT_WAVER;
    speck->speed = 0.0F;
    speck->speed_step = 0.0001F;
    // @bug logic: turn and spin start in the first half turn, since RAND_MAX is
    // below ANGLE_HALF_TURN. the drift along z starts at 0 or more
    speck->turn = rand() & (ANGLE_TURN - 1);
    speck->spin = rand() & (ANGLE_TURN - 1);
    if (rand() & 1) {
        speck->turn_rate = (int)((first + 1.0F) * PARTICLE_RATE);
        speck->spin_rate = (int)((second + 1.0F) * PARTICLE_RATE);
    } else {
        speck->turn_rate = (int)-((first + 1.0F) * PARTICLE_RATE);
        speck->spin_rate = (int)-((second + 1.0F) * PARTICLE_RATE);
    }
    speck->rise = 0.01F;
    speck->life = SPECK_LIFE;
    speck->life += rand() % SPECK_LIFE;
}

// repulsion increases as the speck approaches a player part
#define REPEL_PART_1_RADIUS_SQUARED 0.0169F
#define REPEL_PART_0_RADIUS_SQUARED 0.0484F
#define REPEL_PUSH 0.05F
#define REPEL_PUSH_OFFSET 0.9F

void dock_specks_step(void)
{
    DockParticle *speck = dock_specks;
    for (int i = 0; i < POOL_PARTICLES; i++, speck++) {
        if (speck->life < 0) {
            continue;
        }
        float turn_cos = cos(angle_radians(speck->turn));
        float spin_sin = sin(angle_radians(speck->spin));
        float waver_cos =
            cos(angle_radians((speck->turn & WAVER_ANGLE_MASK) * 4));
        float waver_sin =
            sin(angle_radians((speck->spin & WAVER_ANGLE_MASK) * 4));
        Vector move;
        move.x = speck->speed * turn_cos;
        move.y = (turn_cos + 1.0F) * DRIFT_Y + speck->rise;
        move.z = spin_sin * speck->speed;
        speck->position.x += move.x;
        speck->position.y += move.y;
        speck->position.z += move.z;
        speck->speed += speck->speed_step;
        speck->width += waver_cos * speck->width_waver;
        speck->height += waver_sin * speck->height_waver;
        speck->turn = (speck->turn + speck->turn_rate) & (ANGLE_TURN - 1);
        speck->spin = (speck->spin + speck->spin_rate) & (ANGLE_TURN - 1);
        speck->life--;
        __declspec(align(16)) Matrix part;
        Vector point_1;
        Vector away;
        matrix_product(&part, &units[0].matrices[UNIT_OWN_MATRICES + 1],
                       &units[0].matrices[0]);
        part._41 = units[0].points[1].x;
        part._42 = units[0].points[1].y;
        part._43 = units[0].points[1].z;
        point_transform_inline(&point_1.x, &speck_repel_part_1.x, &part);
        float distance_squared_1 =
            vector_distance_squared_inline(&point_1, &speck->position);
        if (distance_squared_1 < REPEL_PART_1_RADIUS_SQUARED) {
            away.x = speck->position.x - point_1.x;
            away.y = speck->position.y - point_1.y;
            away.z = speck->position.z - point_1.z;
            vector_set_length(
                &away, &away,
                (REPEL_PART_1_RADIUS_SQUARED / distance_squared_1 -
                 REPEL_PUSH_OFFSET) *
                    REPEL_PUSH);
            speck->position.x += away.x;
            speck->position.y += away.y;
            speck->position.z += away.z;
        }
        Vector point_0;
        matrix_product(&part, &units[0].matrices[UNIT_OWN_MATRICES + 0],
                       &units[0].matrices[0]);
        part._41 = units[0].points[0].x;
        part._42 = units[0].points[0].y;
        part._43 = units[0].points[0].z;
        point_transform_inline(&point_0.x, &speck_repel_part_0.x, &part);
        float distance_squared_0 =
            vector_distance_squared_inline(&point_0, &speck->position);
        if (distance_squared_0 < REPEL_PART_0_RADIUS_SQUARED) {
            away.x = speck->position.x - point_0.x;
            away.y = speck->position.y - point_0.y;
            away.z = speck->position.z - point_0.z;
            vector_set_length(
                &away, &away,
                (REPEL_PART_0_RADIUS_SQUARED / distance_squared_0 -
                 REPEL_PUSH_OFFSET) *
                    REPEL_PUSH);
            speck->position.x += away.x;
            speck->position.y += away.y;
            speck->position.z += away.z;
        }
    }
}

void dock_specks_queue(Dock *dock, Stage *stage)
{
    // @hack spelling: matrix_current goes into saved before the test of shown.
    // the test and its return can come first
    __declspec(align(16)) Matrix saved;
    matrix_copy_inline(&saved, &matrix_current);
    if (!units[0].shown) {
        return;
    }
    DockParticle *speck = dock_specks;
    for (int i = 0; i < POOL_PARTICLES; i++, speck++) {
        if (speck->life < 0) {
            continue;
        }
        matrix_copy_inline(&matrix_current, &matrix_base);
        matrix_translate_xyz_paired(speck->position.x, speck->position.y,
                                    speck->position.z);
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        matrix_scale(speck->width, speck->height, 1.0F);
        float alpha;
        if (speck->life > FADE_STEPS) {
            alpha = FULL_ALPHA;
        } else {
            alpha = speck->life * (FULL_ALPHA / FADE_STEPS);
        }
        alpha = units[0].alpha * alpha;
        // @hack redundant: case 2 repeats the default branch
        switch (speck->kind) {
        case 0:
            mesh_queue(stage->model, 0, dock->kind_0_mesh, &matrix_current,
                       alpha, DRAW_GROUP_FRAME);
            break;
        case 1:
            mesh_queue(stage->model, 0, dock->kind_1_mesh, &matrix_current,
                       alpha, DRAW_GROUP_FRAME);
            break;
        case 2:
            mesh_queue(stage->model, 0, dock->kind_2_mesh, &matrix_current,
                       alpha, DRAW_GROUP_FRAME);
            break;
        default:
            mesh_queue(stage->model, 0, dock->kind_2_mesh, &matrix_current,
                       alpha, DRAW_GROUP_FRAME);
            break;
        }
    }
    matrix_copy_inline(&matrix_current, &saved);
}

// a puff is sized as a speck of its kind at scale 1, times PUFF_SCALE
#define PUFF_SCALE 5.0F
#define PUFF_LIFE 135

void dock_puff_start(const float *point)
{
    DockParticle *puff = dock_puffs;
    unsigned int i;
    for (i = 0; i < POOL_PARTICLES; i++, puff++) {
        if (puff->life < 0) {
            break;
        }
    }
    if (i == POOL_PARTICLES) {
        return;
    }
    puff->position.x = point[0];
    puff->position.y = point[1];
    puff->position.z = point[2];
    float first = rand() / (RAND_MAX + 1.0F);
    float second = rand() / (RAND_MAX + 1.0F);
    float size;
    // @bug logic: first is always below 1. every puff is of kind 0
    if (first <= 1.0F) {
        size = second * 0.75F + 0.5F;
        puff->kind = 0;
    } else {
        puff->kind = 2;
        size = (rand() / (RAND_MAX + 1.0F) + 1.0F) * 0.5F;
    }
    size *= PUFF_SCALE;
    puff->width = size;
    puff->height = size;
    puff->width_waver = PUFF_SCALE * SPECK_WIDTH_WAVER;
    puff->height_waver = PUFF_SCALE * SPECK_HEIGHT_WAVER;
    puff->speed = 0.0F;
    puff->speed_step = 0.0001F;
    // @bug logic: turn and spin start in the first half turn, as a speck's
    puff->turn = rand() & (ANGLE_TURN - 1);
    puff->spin = rand() & (ANGLE_TURN - 1);
    if (rand() & 1) {
        puff->turn_rate = (int)((first + 1.0F) * PARTICLE_RATE);
        puff->spin_rate = (int)((second + 1.0F) * PARTICLE_RATE);
    } else {
        puff->turn_rate = (int)-((first + 1.0F) * PARTICLE_RATE);
        puff->spin_rate = (int)-((second + 1.0F) * PARTICLE_RATE);
    }
    puff->rise = 0.01F;
    puff->life = PUFF_LIFE;
    puff->life += rand() % PUFF_LIFE;
    vector_scale(&puff_wind, &puff_wind_direction, puff_wind_strength);
}

void dock_puffs_step(void)
{
    DockParticle *puff = dock_puffs;
    for (int i = 0; i < POOL_PARTICLES; i++, puff++) {
        if (puff->life < 0) {
            continue;
        }
        float turn_cos = cosf(angle_radians(puff->turn));
        float spin_sin = sinf(angle_radians(puff->spin));
        Vector move;
        move.x = puff->speed * turn_cos;
        move.y = turn_cos * DRIFT_Y;
        move.z = spin_sin * puff->speed;
        vector_add(&move, &move, &puff_wind);
        puff->position.x += move.x;
        puff->position.y += move.y;
        puff->position.z += move.z;
        puff->width += cos(angle_radians((puff->turn & WAVER_ANGLE_MASK) * 4)) *
                       puff->width_waver;
        puff->height +=
            sin(angle_radians((puff->spin & WAVER_ANGLE_MASK) * 4)) *
            puff->height_waver;
        puff->speed += puff->speed_step;
        puff->turn = (puff->turn + puff->turn_rate) & (ANGLE_TURN - 1);
        puff->spin = (puff->spin + puff->spin_rate) & (ANGLE_TURN - 1);
        puff->life--;
    }
    vector_scale(&puff_wind, &puff_wind, puff_wind_decay);
}

void dock_puffs_queue(Dock *dock, Stage *stage)
{
    __declspec(align(16)) Matrix saved;
    matrix_copy_inline(&saved, &matrix_current);
    DockParticle *puff = dock_puffs;
    for (int i = 0; i < POOL_PARTICLES; i++, puff++) {
        if (puff->life < 0) {
            continue;
        }
        matrix_copy_inline(&matrix_current, &matrix_base);
        matrix_translate_xyz_paired(puff->position.x, puff->position.y,
                                    puff->position.z);
        matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                 camera_matrices.rotation.m);
        matrix_scale(puff->width, puff->height, 1.0F);
        float alpha;
        if (puff->life > FADE_STEPS) {
            alpha = FULL_ALPHA;
        } else {
            alpha = puff->life * (FULL_ALPHA / FADE_STEPS);
        }
        // @hack redundant: case 2 repeats the default branch
        switch (puff->kind) {
        case 0:
            mesh_queue(stage->model, 0, dock->kind_0_mesh, &matrix_current,
                       alpha, DRAW_GROUP_FRAME);
            break;
        case 1:
            mesh_queue(stage->model, 0, dock->kind_1_mesh, &matrix_current,
                       alpha, DRAW_GROUP_FRAME);
            break;
        case 2:
            mesh_queue(stage->model, 0, dock->kind_2_mesh, &matrix_current,
                       alpha, DRAW_GROUP_FRAME);
            break;
        default:
            mesh_queue(stage->model, 0, dock->kind_2_mesh, &matrix_current,
                       alpha, DRAW_GROUP_FRAME);
            break;
        }
    }
    matrix_copy_inline(&matrix_current, &saved);
}
