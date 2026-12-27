// the update of EFFECT_SM_SY, which is on a CHAR_S_MUR's item

#include "effect/effect.h"
#include "effect/trail.h"
#include "effect/update.h"
#include "map/map.h"
#include "math/angle.h"
#include "math/random.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "render/texture_animation.h"
#include "sound/play.h"
#include "sound/table.h"
#include "system/compiler.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// the item's move in which the effect bursts
#define EFFECT_SM_SY_BURST_MOVE 4
#define EFFECT_SM_SY_BURST_LIFE 40
#define EFFECT_SM_SY_SPRAY_STEPS 2 // from the burst
#define EFFECT_SM_SY_SPRAY_PAIRS 6

// last play_steps when EFFECT_SM_SY ticked texture animations. only the first
// effect advances textures each step, even across different models
int effect_sm_sy_animated_at = 0;

#define EFFECT_SM_SY_BURST_SOUND                                               \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_S_MUR, 0x2f)

// other is the CHAR_S_MUR, whose model the effect holds. that model must have
// the nodes of meshes 0x4d to 0x4f. an effect started during the burst move
// sprays with no burst
void effect_sm_sy_update(Effect *effect)
{
    if (!effect->unit) {
        effect_release(effect);
        return;
    }
    if (effect->unit->family == UNIT_NO_FAMILY) {
        effect_release(effect);
    } else if (!effect->model) {
        effect_release(effect);
    } else {
        if (effect->age == 1) {
            unit_trail_set(EFFECT_BAND_TRAIL, effect->unit, TRAIL_SET_HOLD, 0);
        }
        if (effect->sm_sy_words.last_move != EFFECT_SM_SY_BURST_MOVE) {
            // @hack redundant: earlier checks already tested the unit. both
            // branches issue _WriteBarrier()
            if (effect->unit) {
                _WriteBarrier();
            } else {
                _WriteBarrier();
            }
            if (effect->unit->move == EFFECT_SM_SY_BURST_MOVE) {
                effect->life = effect->age + EFFECT_SM_SY_BURST_LIFE;
                effect->sm_sy_words.burst_steps = 0;
                sound_start_once(sound_pick_variant(EFFECT_SM_SY_BURST_SOUND),
                                 0, effect->unit - units,
                                 &effect->unit->positions[0]);
                unit_trail_set(EFFECT_BAND_TRAIL, effect->unit,
                               TRAIL_SET_LET_GO, 0);
                Vector direction;
                vector_set_length(&direction, &effect->unit->velocities[2],
                                  -0.1F);
                effect_streaks_emit(effect->unit, EFFECT_STREAKS_PARRY, 1,
                                    &effect->unit->positions[0], &direction);
                effect_streaks_emit(effect->unit, EFFECT_STREAKS_PARRY, 1,
                                    &effect->unit->positions[0], &direction);
            }
        }
        if (effect->unit->move == EFFECT_SM_SY_BURST_MOVE) {
            if (effect->sm_sy_words.burst_steps < EFFECT_SM_SY_SPRAY_STEPS) {
                Particle particle;
                particle_reset(&particle);
                particle.life = 48;
                // @hack redundant: color, velocity_scale.w and size.w stored as
                // particle_reset leaves them
                particle.color = OPAQUE_WHITE;
                particle.fall = 0.0F;
                particle.velocity_scale.x = 0.92F;
                particle.velocity_scale.y = 0.92F;
                particle.velocity_scale.z = 0.92F;
                particle.model = effect->model;
                particle.meshes = 0;
                particle.faces_camera = 1;
                particle.kind = EFFECT_SM_SY;
                particle.unit = effect->other;
                particle.velocity_scale.w = 1.0F;
                Vector spread = {0.0F, 0.0F, 0.0F, 1.0F};
                for (int i = 0; i < EFFECT_SM_SY_SPRAY_PAIRS; i++) {
                    Vector offset;
                    offset.x = (random_fraction() - 0.5F) * 0.2F;
                    offset.y = (random_fraction() - 0.5F) * 0.2F;
                    offset.z = (random_fraction() - 0.5F) * 0.2F;
                    vector_add(&particle.position, &effect->unit->positions[0],
                               &offset);
                    vector_set_length(&particle.velocity, &offset, 0.08F);
                    particle.angles.z = random_fraction() * TURN_RADIANS;
                    float size = random_fraction() * 0.2F + 0.4F;
                    particle.size.x = size;
                    particle.size.y = size;
                    particle.size.z = size;
                    particle.size.w = 0.0F;
                    particle.mesh = 0x50;
                    if (!particle_emit(meshes_sohei_magic_particles, &particle,
                                       &spread.x)) {
                        particle_emit(meshes_08_particles, &particle,
                                      &spread.x);
                    }
                    particle.mesh = 0x51;
                    if (!particle_emit(meshes_sohei_magic_particles, &particle,
                                       &spread.x)) {
                        particle_emit(meshes_08_particles, &particle,
                                      &spread.x);
                    }
                }
            }
            effect->sm_sy_words.burst_steps++;
        }
        effect->sm_sy_words.last_move = effect->unit->move;
        short meshes[3] = {0x4d, 0x4e, 0x4f};
        if (effect_sm_sy_animated_at != play_steps) {
            for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0];
                 i++) {
                Model *model = effect->model;
                unsigned int mesh = meshes[i];
                ModelNode *node;
                if (!model) {
                    node = 0;
                } else {
                    ModelNode *current = model->nodes.first;
                    if (mesh > model_file_info(model->file)->mesh_count) {
                        node = 0;
                    } else if (!current) {
                        node = 0;
                    } else {
                        do {
                            if (current->mesh_index == mesh) {
                                node = current;
                                goto found;
                            }
                            current = current->first_of_next_mesh;
                        } while (current);
                        node = 0;
                    }
                }
            found:
                if (node->animations) {
                    texture_animations_tick_inline(node->animations);
                }
                texture_animations_queue(&node->states, node->animations);
            }
            effect_sm_sy_animated_at = play_steps;
        }
    }
}
