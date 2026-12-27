// step, queue and reset the effect systems

#include <string.h>
#include "actor/actor.h"
#include "effect/afterimage.h"
#include "effect/arc.h"
#include "effect/decal.h"
#include "effect/effect.h"
#include "effect/pending.h"
#include "effect/player_overlay.h"
#include "effect/puff.h"
#include "effect/record.h"
#include "effect/request.h"
#include "effect/run.h"
#include "effect/scene.h"
#include "effect/slot.h"
#include "effect/splash.h"
#include "effect/trail.h"
#include "game/play.h"
#include "game/requests.h"
#include "item/drop.h"
#include "map/map.h"
#include "math/matrix_stack.h"
#include "particle/draw.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/distortion.h"
#include "render/graphics.h"
#include "render/shader.h"
#include "render/skinned_shader.h"
#include "screen/buffer.h"
#include "screen/freeze.h"
#include "screen/grid.h"
#include "screen/ripple.h"
#include "screen/screen.h"
#include "screen/spin.h"
#include "stage/dock.h"
#include "system/main.h"
#include "ui/draw_list.h"
#include "unit/fade.h"
#include "unit/unit.h"
#include "effect/run/values.inc"

int effect_shell_casing_sound_on = EFFECT_SHELL_CASING_SOUND_ON_INITIAL;
int effect_blade_sparks_sound_on = EFFECT_BLADE_SPARKS_SOUND_ON_INITIAL;
int water_sounds_on = WATER_SOUNDS_ON_INITIAL;
int effect_bullet_hit_sound_on = EFFECT_BULLET_HIT_SOUND_ON_INITIAL;
short water_sound_wait = WATER_SOUND_WAIT_INITIAL;
// 1 until effect_systems_reset has run once
int effects_first_reset = EFFECTS_FIRST_RESET_INITIAL;
int heavy_hit_wait;
PendingEffect pending_effects[PENDING_EFFECTS];
// effect_systems_queue_late sets it to player_stage_index. nothing reads it
unsigned char player_stage_index_late;
unsigned char map_state_late;
unsigned char effects_held;
Trail trails[TRAILS];
int effect_syuri_copies_on = 0;
int effects_frame_slow;

void effect_systems_end(void)
{
    effects_end_but_item_glows();
    particle_lists_clear();
    unit_fades_reset();
    decals_reset();
    puffs_reset();
    arcs_reset();
    effects_frame_slow = 0;
    buffer_pass_on = 1;
}

void effect_systems_step(void)
{
    effects_held = 0;
    memset(unit_used_by_effects, 0, sizeof(unit_used_by_effects));
    pending_effects_run();
    units_near_camera_splash();
    effects_update();
    trails_step();
    actor_pending_takes_run();
    actor_scripts_step();
    actors_step();
    if (water_sound_wait != 0) {
        water_sound_wait--;
    }
    scene_effects_step();
    part_afterimages_step();
    if (!world_paused) {
        frozen_afterimages_step();
        posed_afterimages_step();
    }
    decals_step();
    arc_sources_step();
    player_overlay_step();
    ripples_step();
    puffs_step();
    particle_lists_step();
    drops_step();
}

// cpu or gpu load above which effects_frame_slow is 1, in percent of a frame
#define LOAD_SLOW 95.0F

void effect_systems_queue(void)
{
    effects_frame_slow =
        system_state.cpu_load > LOAD_SLOW || system_state.gpu_load > LOAD_SLOW;
    matrix_stack_push();
    trails_queue();
    actors_queue_meshes();
    effects_queue();
    particle_lists_queue();
    decals_queue();
    arcs_queue();
    ripples_queue();
    puff_meshes_queue();
    drops_queue();
    matrix_pop(1);
}

void effect_systems_queue_late(void)
{
    matrix_stack_push();
    point_sprites_queue();
    particle_list_queue_points(default_points);
    particle_list_queue_points(trail_points);
    particle_list_queue_points(flicker_points);
    particle_list_queue_points(meshes_31_points);
    buffer_pass_queue();
    matrix_pop(1);
    distortion_count.count = 0;
    map_state_late = map_state;
    player_stage_index_late = player_stage_index;
    effects_queued_late = 1;
}

void effect_systems_reset(void)
{
    actors_reset();
    screen_spin_ticks = SCREEN_CLOCK_STOPPED;
    screen_spin_steps_unqueued = 0;
    screen_spin_time = 0.0F;
    screen_spin_angle = 0;
    screen_spin_time_released = 0;
    screen_grid_ticks = SCREEN_CLOCK_STOPPED;
    screen_grid_steps_unqueued = 0;
    screen_grid_time = 0.0F;
    screen_grid_reset();
    screen_freeze_time = 0.0F;
    screen_freeze_steps = SCREEN_CLOCK_STOPPED;
    screen_freeze_steps_unqueued = 0;
    screen_freeze_capture_off = 0;
    screen_freeze_inset_u = screen_aspect() * SCREEN_FREEZE_START_INSET;
    screen_freeze_inset_v = SCREEN_FREEZE_START_INSET;
    screen_freeze_tint &= SCREEN_FREEZE_TINT_RGB;
    player_water_exit_steps = 0;
    memset(particles, 0, sizeof(particles));
    for (int i = 0; i < EFFECTS; i++) {
        effect_reset(&effects[i]);
    }
    Trail *trail = trails;
    for (int i = 0; i < TRAILS; i++, trail++) {
        trail->used = 0;
    }
    unsigned char *bytes = unit_effect_records[0];
    for (int i = 0; i < UNITS; i++, bytes += EFFECT_RECORD_KINDS) {
        unit_effect_records_release_all(bytes);
    }
    // the releases above restored particle_reset's defaults in the first
    // particle of each freed list
    memset(particles, 0, sizeof(particles));
    ParticleList *list = particle_lists;
    for (int i = 0; i < PARTICLE_LISTS; i++, list++) {
        particle_list_release(list);
    }
    effect_lists_take();
    if (effects_first_reset) {
        depth_replace_shader_reset();
        skinned_shaders_init();
        effect_records_release_all();
        ripples_init();
        docks_reset();
        drops_and_ripples_reset();
        effects_first_reset = 0;
    }
}

void effect_systems_map_start(void)
{
    effect_shell_casing_sound_on = 1;
    effect_blade_sparks_sound_on = 1;
    water_sounds_on = 1;
    effect_bullet_hit_sound_on = 1;
    decals_age = 1;
    effect_syuri_copies_on = 0;
    arcs_reset();
    afterimages_reset();
    unit_fades_reset();
    // @hack link: both loops use while instead of for to keep
    // effect_slots_reset out of line
    int i = 0;
    while (i < UNITS) {
        unit_held_effect_done[i] = HELD_EFFECT_DONE;
        i++;
    }
    drops_reset();
    PendingEffect *pending = pending_effects;
    int j = 0;
    while (j < PENDING_EFFECTS) {
        pending->used = 0;
        pending->delay = 0;
        pending->waited = 0;
        j++;
        pending++;
    }
    effect_slots_reset();
    heavy_hit_wait = 0;
}
