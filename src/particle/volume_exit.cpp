// the drops that fall from the player for a while after it leaves water

#include <stdlib.h>
#include "game/mode.h"
#include "game/play.h"
#include "map/volume.h"
#include "math/random.h"
#include "math/vector.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "unit/unit.h"

// the player's parts at whose points the drops start
#define WATER_EXIT_PARTS 4
int water_exit_parts[WATER_EXIT_PARTS] = {
#include "particle/volume_exit/water_exit_parts.inc"
};

// the drops' colour, for color_pack. each step takes its blue, scaled at
// random, for red, green and blue alike
Vector water_exit_color = {
#include "particle/volume_exit/water_exit_color.inc"
};

unsigned short player_water_exit_steps = 0;

#define WATER_EXIT_STEPS 240
#define WATER_EXIT_FEW_STEPS 200
// one drop per part in each row, separated vertically by WATER_EXIT_ROW_GAP
#define WATER_EXIT_ROWS 3
#define WATER_EXIT_ROW_GAP 0.02F
// the last drop of a step while WATER_EXIT_FEW_STEPS or more are left
#define WATER_EXIT_LAST (2 * WATER_EXIT_PARTS)
#define WATER_EXIT_TURN_SHIFT 2 // a part's turn lasts four steps
#define WATER_EXIT_LIFE_LEAST 15
#define WATER_EXIT_LIFE_SPREAD 15

void player_water_exit_emit(void)
{
    Unit *player = &units[0];
    int kind_now = volumes_kind_at_up_y(&player->points[0].x, 0, 0);
    int kind_before_last =
        volumes_kind_at_up_y(&player->point_history[0].before_last.x, 0, 0);
    if (kind_before_last == VOLUME_WATER && kind_now != VOLUME_WATER) {
        player_water_exit_steps = WATER_EXIT_STEPS;
    } else if (kind_now == VOLUME_WATER && kind_before_last != VOLUME_WATER) {
        player_water_exit_steps = 0;
        return;
    } else if (player_water_exit_steps == 0) {
        return;
    }
    if (play_end == PLAY_END_QUIT) {
        return;
    }
    Particle particle;
    particle_reset(&particle);
    Vector color;
    vector_copy(&color, &water_exit_color);
    color.x = color.y = color.z = random_fraction() * color.z;
    // @hack redundant: trail_count set to 1, as particle_reset leaves it
    particle.trail_count = 1;
    particle.life = rand() % WATER_EXIT_LIFE_SPREAD + WATER_EXIT_LIFE_LEAST;
    particle.color = color_pack(&color.x);
    particle.fall = 0.2F;
    particle.kind = EFFECT_WATER_DROPS;
    particle.model = default_points->model;
    particle.meshes = default_points->meshes;
    for (unsigned int i = 0; i < WATER_EXIT_PARTS * WATER_EXIT_ROWS; i++) {
        // below WATER_EXIT_FEW_STEPS, each part drips once per row for four
        // steps in turn. the cycle also includes 16 dry steps
        if (player_water_exit_steps < WATER_EXIT_FEW_STEPS) {
            if ((player_water_exit_steps >> WATER_EXIT_TURN_SHIFT) %
                    (2 * WATER_EXIT_PARTS) !=
                i % WATER_EXIT_PARTS) {
                continue;
            }
        } else if (i > WATER_EXIT_LAST) {
            continue;
        }
        vector_copy3(&particle.position,
                     &player->points[water_exit_parts[i % WATER_EXIT_PARTS]]);
        particle.position.y -= i / WATER_EXIT_PARTS * WATER_EXIT_ROW_GAP;
        Vector spread;
        vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
        // @hack redundant: velocity set to 0, as particle_reset leaves it
        particle.velocity.x = 0.0F;
        particle.velocity.y = 0.0F;
        particle.velocity.z = 0.0F;
        particle_emit(default_points, &particle, &spread.x);
    }
    if (!world_paused) {
        player_water_exit_steps--;
    }
}
