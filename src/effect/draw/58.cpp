// impact flashes, mesh sequences and distortion

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "file/loaded.h"
#include "game/play.h"
#include "lighting/effect_light.h"
#include "math/angle.h"
#include "math/float_quotient.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/color.h"
#include "render/distortion.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/texture_animation.h"
#include "system/main.h"
#include "unit/unit.h"
#include "effect/draw/58/values.inc"

// @hack spelling: vector_x exposes the x component by reference
static inline float &vector_x(Vector &v)
{
    return v.x;
}

// tint for the crossed parry flash. RGB ranges from 0 to 255. the draw scales
// the mesh alpha to the same range in w
Vector effect_impact_tint = {
#include "effect/draw/58/effect_impact_tint.inc"
};

// growth per step along x and y for the four lit flash meshes
float effect_impact_lit_growth = EFFECT_IMPACT_LIT_GROWTH_INITIAL;

// growth per step along x and y for the lit flash distortion
float effect_impact_distortion_growth = EFFECT_IMPACT_DISTORTION_GROWTH_INITIAL;

// duration of the lit flash distortion
unsigned int effect_impact_distortion_steps =
    EFFECT_IMPACT_DISTORTION_STEPS_INITIAL;

// alpha multiplier for variant_mesh
float effect_impact_variant_mesh_alpha =
    EFFECT_IMPACT_VARIANT_MESH_ALPHA_INITIAL;

// alpha multiplier for the rising mesh sequence
float effect_impact_rising_run_alpha = EFFECT_IMPACT_RISING_RUN_ALPHA_INITIAL;

// alpha multiplier for the ground burst
float effect_impact_ground_burst_alpha =
    EFFECT_IMPACT_GROUND_BURST_ALPHA_INITIAL;

// a paired run holds each mesh for two steps
#define EFFECT_IMPACT_RUN_STEPS (EFFECT_RUN_LAST_MESH - EFFECT_RUN_FIRST_MESH)
#define EFFECT_IMPACT_RUN_PAIRED_STEPS (EFFECT_IMPACT_RUN_STEPS * 2)
#define EFFECT_IMPACT_EARLIER_RUN_PAIRED_STEPS                                 \
    ((EFFECT_EARLIER_RUN_LAST_MESH - EFFECT_EARLIER_RUN_FIRST_MESH) * 2)

// the lit flash times its distortion by effect_impact_distortion_steps instead
#define EFFECT_IMPACT_SHOWN_STEPS 15
// age at which the run starts to fade
#define EFFECT_IMPACT_FULL_STEPS 9
// alpha lost per step
#define EFFECT_IMPACT_FADE_STEP 0.167F
// the two long flashes fade more slowly
#define EFFECT_IMPACT_LONG_SHOWN_STEPS 30
#define EFFECT_IMPACT_LONG_FADE_STEP (1.0F / 21.0F)
// distance from the moving point toward the camera
#define EFFECT_IMPACT_TOWARD_CAMERA 0.1F
#define EFFECT_IMPACT_EARLIER_RUN_STEPS 17
// delay between the two moving meshes in the ground burst
#define EFFECT_IMPACT_SECOND_BURST_DELAY 8
// a sixteenth of a turn back, one float short of -TURN_RADIANS / 16
#define EFFECT_IMPACT_TURN_BACK (-0.39269906F)

// Doku, S_MUR and Titan use meshes from the unit's own model. the rest come
// from the effects file. charge and full refer to meshes 0x3b and 0x3c, also
// used outside the charge sequence
void effect_impact_draw(Effect *effect)
{
    int distort = 1;
    // @hack redundant: each case sets scale before it reads it
    Vector scale = {1.0F, 1.0F, 1.0F, 1.0F};
    Model *effects_model = (Model *)loaded_files[LOADED_MODEL].data;
    short variant_mesh = 0x7c;
    if (system_state.unk_f4) {
        distort = 0;
    }
    if (effect->variant == EFFECT_IMPACT_CHARGE_CROSSED ||
        effect->variant == EFFECT_IMPACT_CHARGE_TILTED ||
        effect->variant == EFFECT_IMPACT_LONG_CHARGE_CROSSED ||
        effect->variant == EFFECT_IMPACT_LONG_CHARGE_TILTED ||
        effect->variant == EFFECT_IMPACT_CHARGE_FLAT ||
        effect->variant == EFFECT_IMPACT_SMALL_CROSSED ||
        effect->variant == EFFECT_IMPACT_SMALL_TILTED ||
        effect->variant == EFFECT_IMPACT_PLAYER_CROSSED) {
        variant_mesh = 0x3b;
    } else if (effect->variant == EFFECT_IMPACT_FULL_CROSSED ||
               effect->variant == EFFECT_IMPACT_LONG_FULL_CROSSED ||
               effect->variant == EFFECT_IMPACT_FULL_TILTED ||
               effect->variant == EFFECT_IMPACT_LONG_FULL_TILTED ||
               effect->variant == EFFECT_IMPACT_FULL_FLAT) {
        variant_mesh = 0x3c;
    } else if (effect->variant == EFFECT_IMPACT_DOKU_CROSSED ||
               effect->variant == EFFECT_IMPACT_DOKU_TILTED) {
        variant_mesh = 0x41;
    } else if (effect->variant == EFFECT_IMPACT_S_MUR_CROSSED ||
               effect->variant == EFFECT_IMPACT_S_MUR_TILTED) {
        variant_mesh = 0x4b;
    } else if (effect->variant == EFFECT_IMPACT_TITAN_CROSSED ||
               effect->variant == EFFECT_IMPACT_TITAN_TILTED) {
        variant_mesh = 0x50;
    }
    float alpha;
    short life_tenth;
    __declspec(align(16)) Matrix matrix;
    __declspec(align(16)) Matrix turned;
    switch (effect->variant) {
    // light intensity falls as 1 / (age + 1) squared. offset the meshes toward
    // the camera so the distortion sits behind them
    case EFFECT_IMPACT_LIT_FLASH: {
        int lease = effect->light;
        int elapsed = effect->life - effect_light_steps_left(lease) + 1;
        float brightness = (1.0F / (elapsed * elapsed)) * 6.0F;
        Vector color;
        color.x = brightness * 0.678F;
        color.y = brightness * 0.824F;
        color.z = brightness * 0.988F;
        effect_light_set_color(lease, color.x, color.y, color.z);
        if (effect->age < EFFECT_IMPACT_SHOWN_STEPS) {
            Vector toward;
            vector_subtract(&toward, &camera.position, &camera.target);
            vector_set_length(&toward, &toward, EFFECT_IMPACT_TOWARD_CAMERA);
            unsigned short frame = effect->age;
            if (frame < EFFECT_IMPACT_FULL_STEPS) {
                alpha = 1.0F;
            } else {
                alpha = 1.0F - (frame - EFFECT_IMPACT_FULL_STEPS) *
                                   EFFECT_IMPACT_FADE_STEP;
            }
            float size = effect->age * effect_impact_lit_growth;
            float reach = effect->age * 0.1F;
            vector_set(&scale, size, size, 1.0F, 1.0F);
            Vector offset;
            vector_scale(&offset, &effect->impact.direction, reach);
            Vector point;
            vector_add(&point, &offset, &effect->position);
            vector_add(&point, &point, &toward);
            matrix_load_base();
            matrix_rotate_z_radians(effect->angles[2]);
            matrix_rotate_y_radians(effect->angles[1]);
            matrix_rotate_x_radians(effect->angles[0]);
            matrix_move(&point.x);
            matrix_scale_by(&scale.x);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, 0, 0xb7, &matrix, alpha * 0.22F);
            mesh_queue_unculled(effect->model, 0, 0xb9, &matrix, alpha * 0.22F);
            mesh_queue_unculled(effect->model, 0, 0xbb, &matrix, alpha * 0.22F);
            mesh_queue_unculled(effect->model, 0, 0xb8, &matrix, alpha * 0.22F);
        }
        if (!distort) {
            break;
        }
        // @bug logic: this and the other flashes reserve a distortion slot
        // before checking age. after the mesh disappears the effect still
        // consumes a slot each frame
        Distortion *distortion = distortion_new();
        if (!distortion) {
            break;
        }
        unsigned short frame = effect->age;
        if (frame < effect_impact_distortion_steps) {
            if (frame < EFFECT_IMPACT_FULL_STEPS) {
                alpha = 1.0F;
            } else {
                alpha = 1.0F - (frame - EFFECT_IMPACT_FULL_STEPS) *
                                   EFFECT_IMPACT_FADE_STEP;
            }
            float size = effect->age * effect_impact_distortion_growth;
            float reach = effect->age * 0.1F;
            vector_set(&scale, size, size, 1.0F, 1.0F);
            Vector offset;
            vector_scale(&offset, &effect->impact.direction, reach);
            Vector point;
            vector_add(&point, &offset, &effect->position);
            matrix_load_base();
            matrix_rotate_z_radians(effect->angles[2]);
            matrix_rotate_y_radians(effect->angles[1]);
            matrix_rotate_x_radians(effect->angles[0]);
            matrix_move(&point.x);
            matrix_scale_by(&scale.x);
            matrix_current_get(&matrix);
            distortion->alpha = alpha;
            ModelNode *node = model_node_distortion_queue(
                effects_model, EFFECT_DISTORTED_MESH, distortion);
            if (node && node->states) {
                mesh_queue_unculled(effects_model, node->states,
                                    EFFECT_DISTORTED_MESH, &matrix, alpha);
            }
        }
        break;
    }
    // offset the run toward the camera, in front of the distortion
    case EFFECT_IMPACT_UNIT_FLASH: {
        if (effect->age < EFFECT_IMPACT_SHOWN_STEPS) {
            Vector toward;
            vector_subtract(&toward, &camera.position, &camera.target);
            vector_set_length(&toward, &toward, EFFECT_IMPACT_TOWARD_CAMERA);
            short mesh;
            unsigned short frame = effect->age;
            // @hack spelling: both alpha branches select the same mesh here and
            // in the directed, long and facing flashes
            if (frame < EFFECT_IMPACT_FULL_STEPS) {
                mesh = frame + EFFECT_RUN_FIRST_MESH;
                if (frame >= EFFECT_IMPACT_RUN_STEPS) {
                    mesh = EFFECT_RUN_LAST_MESH;
                }
                alpha = 1.0F;
            } else {
                mesh = EFFECT_RUN_LAST_MESH;
                alpha = 1.0F - (frame - EFFECT_IMPACT_FULL_STEPS) *
                                   EFFECT_IMPACT_FADE_STEP;
            }
            // @hack redundant: mesh is already in range
            mesh = mesh > EFFECT_RUN_LAST_MESH ? EFFECT_RUN_LAST_MESH : mesh;
            mesh = mesh < EFFECT_RUN_FIRST_MESH ? EFFECT_RUN_FIRST_MESH : mesh;
            float size = effect->age * 0.41F;
            float reach = effect->age * 0.1F;
            vector_set(&scale, size, size, 1.0F, 1.0F);
            Vector offset;
            vector_scale(&offset, &effect->impact.direction, reach);
            Vector point;
            vector_add(&point, &offset, &effect->position);
            vector_add(&point, &point, &toward);
            matrix_load_base();
            matrix_rotate_z_radians(effect->angles[2]);
            matrix_rotate_y_radians(effect->angles[1]);
            matrix_rotate_x_radians(effect->angles[0]);
            matrix_move(&point.x);
            matrix_scale_by(&scale.x);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, 0, mesh, &matrix, alpha * 0.22F);
        }
        if (!distort) {
            break;
        }
        Distortion *distortion = distortion_new();
        if (!distortion) {
            break;
        }
        if (effect->age < EFFECT_IMPACT_SHOWN_STEPS) {
            float size = effect->age * 0.145F;
            float reach = effect->age * 0.1F;
            vector_set(&scale, size, size, 1.0F, 1.0F);
            Vector offset;
            vector_scale(&offset, &effect->impact.direction, reach);
            Vector point;
            vector_add(&point, &offset, &effect->position);
            matrix_load_base();
            matrix_rotate_z_radians(effect->angles[2]);
            matrix_rotate_y_radians(effect->angles[1]);
            matrix_rotate_x_radians(effect->angles[0]);
            matrix_move(&point.x);
            matrix_scale_by(&scale.x);
            matrix_current_get(&matrix);
            distortion->alpha = 1.0F;
            ModelNode *node = model_node_distortion_queue(
                effects_model, EFFECT_DISTORTED_MESH, distortion);
            if (node && node->states) {
                mesh_queue_unculled(effects_model, node->states,
                                    EFFECT_DISTORTED_MESH, &matrix, 1.0F);
            }
        }
        break;
    }
    // two copies of the earlier run, a quarter turn apart about x
    case EFFECT_IMPACT_PERPENDICULAR_RUNS: {
        unsigned short frame = effect->age;
        if (frame >= EFFECT_IMPACT_EARLIER_RUN_STEPS) {
            break;
        }
        short mesh;
        float fade;
        if (frame < EFFECT_IMPACT_EARLIER_RUN_PAIRED_STEPS) {
            mesh = (frame >> 1) + EFFECT_EARLIER_RUN_FIRST_MESH;
            fade = 1.0F;
        } else {
            mesh = EFFECT_EARLIER_RUN_LAST_MESH;
            fade =
                1.0F - (frame - EFFECT_IMPACT_EARLIER_RUN_PAIRED_STEPS) * 0.2F;
        }
        // @hack redundant: the unit flash test always fails here and in the
        // layered and blade runs
        if (effect->variant == EFFECT_IMPACT_UNIT_FLASH) {
            vector_set(&scale,
                       frame * (2.0F / EFFECT_IMPACT_EARLIER_RUN_STEPS) + 1.0F,
                       1.0F, 1.0F, 1.0F);
        } else {
            vector_set(&scale,
                       frame * (4.0F / EFFECT_IMPACT_EARLIER_RUN_STEPS) + 2.0F,
                       2.0F, 1.0F, 1.0F);
        }
        alpha = fade * 0.4F;
        matrix_load_base();
        // @hack redundant: the blade tests here and below, as this case is
        // never EFFECT_IMPACT_BLADE_RUNS
        if (effect->variant != EFFECT_IMPACT_BLADE_RUNS) {
            matrix_rotate_y_radians(effect->angles[1]);
            matrix_rotate_x_radians(effect->angles[0]);
        } else {
            matrix_rotate_z_radians(effect->angles[2]);
            matrix_rotate_y_radians(effect->angles[1]);
            matrix_rotate_x_radians(effect->angles[0]);
        }
        matrix_move(&effect->impact_runs.point_ahead.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, 0, mesh, &matrix, alpha);
        if (effect->variant == EFFECT_IMPACT_BLADE_RUNS) {
            break;
        }
        matrix_load_base();
        matrix_rotate_y_radians(effect->angles[1]);
        matrix_rotate_x_radians(effect->angles[0] + QUARTER_TURN_RADIANS);
        matrix_move(&effect->impact_runs.point_ahead.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, 0, mesh, &matrix, alpha);
        break;
    }
    // the second camera-facing run starts a tenth of a lifetime late. blade
    // runs add one sequence from the earlier mesh range. layered runs add two
    // and put another run behind them
    case EFFECT_IMPACT_LAYERED_RUNS:
    case EFFECT_IMPACT_BLADE_RUNS: {
        life_tenth = effect->life / 10;
        unsigned short frame = effect->age;
        if (frame > 0 && frame < life_tenth * 8) {
            short mesh;
            float grow;
            if (frame < life_tenth * 3) {
                mesh = (effect->age >> 1) + EFFECT_RUN_FIRST_MESH;
                alpha = 1.0F;
                grow = effect->age * 0.1F + 1.0F;
            } else {
                mesh = EFFECT_RUN_LAST_MESH;
                float late = (frame - life_tenth * 3) * 0.1F;
                alpha = 1.0F - late;
                grow = late + 2.2F;
            }
            mesh = mesh > EFFECT_RUN_LAST_MESH ? EFFECT_RUN_LAST_MESH : mesh;
            mesh = mesh < EFFECT_RUN_FIRST_MESH ? EFFECT_RUN_FIRST_MESH : mesh;
            float size = effect->impact_runs.run_scale * grow;
            vector_set(&scale, size, size, 1.0F, 1.0F);
            matrix_load_base();
            matrix_product(&matrix_current, &camera_matrices.rotation,
                           &matrix_current);
            // @hack redundant: the unit flash test always passes in both copies
            // and in the facing runs
            if (effect->variant != EFFECT_IMPACT_UNIT_FLASH) {
                matrix_rotate_x_radians(-TURN_RADIANS * 3 / 16);
            }
            matrix_move(&effect->position.x);
            matrix_scale_by(&scale.x);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, 0, mesh, &matrix, alpha * 0.35F);
        }
        if (effect->age >= life_tenth && effect->age < life_tenth * 9) {
            short mesh;
            float grow;
            if (effect->age < life_tenth * 4) {
                mesh = (effect->age >> 1) + (EFFECT_RUN_FIRST_MESH - 2);
                alpha = 1.0F;
                grow = (effect->age - 2) * 0.1F + 1.0F;
            } else {
                mesh = EFFECT_RUN_LAST_MESH;
                float late = (effect->age - life_tenth * 4) * 0.1F;
                alpha = 1.0F - late;
                grow = late + 2.4F;
            }
            mesh = mesh > EFFECT_RUN_LAST_MESH ? EFFECT_RUN_LAST_MESH : mesh;
            mesh = mesh < EFFECT_RUN_FIRST_MESH ? EFFECT_RUN_FIRST_MESH : mesh;
            float size = effect->impact_runs.run_scale * grow;
            vector_set(&scale, size, size, 1.0F, 1.0F);
            matrix_load_base();
            matrix_product(&matrix_current, &camera_matrices.rotation,
                           &matrix_current);
            if (effect->variant != EFFECT_IMPACT_UNIT_FLASH) {
                matrix_rotate_x_radians(-TURN_RADIANS * 3 / 16);
            }
            matrix_rotate_y_radians(TURN_RADIANS / 16);
            matrix_move(&effect->impact_runs.second_point[0]);
            matrix_scale_by(&scale.x);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, 0, mesh, &matrix, alpha * 0.35F);
        }
        // @hack redundant: frame already holds the age here and in the
        // staggered runs
        frame = effect->age;
        if (frame >= EFFECT_IMPACT_EARLIER_RUN_STEPS) {
            break;
        }
        short mesh;
        float fade;
        if (frame < EFFECT_IMPACT_EARLIER_RUN_PAIRED_STEPS) {
            mesh = (frame >> 1) + EFFECT_EARLIER_RUN_FIRST_MESH;
            fade = 1.0F;
        } else {
            mesh = EFFECT_EARLIER_RUN_LAST_MESH;
            fade =
                1.0F - (frame - EFFECT_IMPACT_EARLIER_RUN_PAIRED_STEPS) * 0.2F;
        }
        if (effect->variant == EFFECT_IMPACT_UNIT_FLASH) {
            vector_set(&scale,
                       frame * (2.0F / EFFECT_IMPACT_EARLIER_RUN_STEPS) + 1.0F,
                       1.0F, 1.0F, 1.0F);
        } else {
            vector_set(&scale,
                       frame * (4.0F / EFFECT_IMPACT_EARLIER_RUN_STEPS) + 2.0F,
                       2.0F, 1.0F, 1.0F);
        }
        alpha = fade * 0.4F;
        matrix_load_base();
        if (effect->variant != EFFECT_IMPACT_BLADE_RUNS) {
            matrix_rotate_y_radians(effect->angles[1]);
            matrix_rotate_x_radians(effect->angles[0]);
        } else {
            matrix_rotate_z_radians(effect->angles[2]);
            matrix_rotate_y_radians(effect->angles[1]);
            matrix_rotate_x_radians(effect->angles[0]);
        }
        matrix_move(&effect->impact_runs.point_ahead.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, 0, mesh, &matrix, alpha);
        if (effect->variant != EFFECT_IMPACT_BLADE_RUNS) {
            matrix_load_base();
            matrix_rotate_y_radians(effect->angles[1]);
            matrix_rotate_x_radians(effect->angles[0] + QUARTER_TURN_RADIANS);
            matrix_move(&effect->impact_runs.point_ahead.x);
            matrix_scale_by(&scale.x);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, 0, mesh, &matrix, alpha);
        }
        if (effect->variant != EFFECT_IMPACT_LAYERED_RUNS) {
            break;
        }
        frame = effect->age;
        if (frame < EFFECT_IMPACT_RUN_PAIRED_STEPS) {
            mesh = (frame >> 1) + EFFECT_RUN_FIRST_MESH;
        } else {
            mesh = EFFECT_RUN_LAST_MESH;
        }
        mesh = mesh > EFFECT_RUN_LAST_MESH ? EFFECT_RUN_LAST_MESH : mesh;
        mesh = mesh < EFFECT_RUN_FIRST_MESH ? EFFECT_RUN_FIRST_MESH : mesh;
        float size = frame * (4.0F / EFFECT_IMPACT_EARLIER_RUN_STEPS) + 2.0F;
        vector_set(&scale, size, size, 1.0F, 1.0F);
        Vector offset;
        vector_scale(&offset, &effect->impact_runs.direction,
                     (frame - EFFECT_IMPACT_EARLIER_RUN_STEPS) * 0.02F);
        Vector point;
        vector_add(&point, &offset, &effect->impact_runs.point_ahead);
        // @bug logic: resetting the scale discards the size just computed. the
        // run always draws at scale 1
        vector_set(&scale, 1.0F, 1.0F, 1.0F, 1.0F);
        matrix_load_base();
        matrix_rotate_y_radians(effect->angles[1]);
        matrix_rotate_x_radians(effect->angles[0]);
        matrix_rotate_y_radians(QUARTER_TURN_RADIANS);
        matrix_move(&point.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, 0, mesh, &matrix, alpha);
        break;
    }
    // the first copy tips about x, and the second stays upright
    case EFFECT_IMPACT_TIPPED_RUNS: {
        life_tenth = effect->life / 10;
        unsigned short frame = effect->age;
        if (frame <= 0 || frame >= life_tenth * 8) {
            break;
        }
        short mesh;
        float grow;
        if (frame < life_tenth * 3) {
            mesh = (effect->age >> 1) + EFFECT_RUN_FIRST_MESH;
            alpha = 1.0F;
            grow = effect->age * 0.1F + 1.0F;
        } else {
            mesh = EFFECT_RUN_LAST_MESH;
            float late = (frame - life_tenth * 3) * 0.1F;
            alpha = 1.0F - late;
            grow = late + 2.2F;
        }
        mesh = mesh > EFFECT_RUN_LAST_MESH ? EFFECT_RUN_LAST_MESH : mesh;
        mesh = mesh < EFFECT_RUN_FIRST_MESH ? EFFECT_RUN_FIRST_MESH : mesh;
        float size = effect->impact_runs.run_scale * grow;
        vector_set(&scale, size, size, 1.0F, 1.0F);
        matrix_load_base();
        matrix_product(&matrix_current, &camera_matrices.rotation,
                       &matrix_current);
        matrix_rotate_x_radians(TURN_RADIANS / 5);
        matrix_move(&effect->position.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        // @hack link: these calls keep mesh_queue_unculled_ignoring_scale in
        // the link. the player flash and the cases that share its tail compute
        // alpha in the unused scale argument
        mesh_queue_unculled_ignoring_scale(effect->model, 0, mesh, &matrix,
                                           alpha * 0.35F, 1.0F);
        matrix_load_base();
        matrix_product(&matrix_current, &camera_matrices.rotation,
                       &matrix_current);
        matrix_move(&effect->position.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled_ignoring_scale(effect->model, 0, mesh, &matrix,
                                           alpha * 0.35F, 1.0F);
        break;
    }
    // two camera-facing runs, as in the blade and layered cases
    case EFFECT_IMPACT_FACING_RUNS: {
        life_tenth = effect->life / 10;
        unsigned short frame = effect->age;
        if (frame > 0 && frame < life_tenth * 8) {
            short mesh;
            float grow;
            if (frame < life_tenth * 3) {
                mesh = (effect->age >> 1) + EFFECT_RUN_FIRST_MESH;
                alpha = 1.0F;
                grow = effect->age * 0.1F + 1.0F;
            } else {
                mesh = EFFECT_RUN_LAST_MESH;
                float late = (frame - life_tenth * 3) * 0.1F;
                alpha = 1.0F - late;
                grow = late + 2.2F;
            }
            mesh = mesh > EFFECT_RUN_LAST_MESH ? EFFECT_RUN_LAST_MESH : mesh;
            mesh = mesh < EFFECT_RUN_FIRST_MESH ? EFFECT_RUN_FIRST_MESH : mesh;
            float size = effect->impact_runs.run_scale * grow;
            vector_set(&scale, size, size, 1.0F, 1.0F);
            matrix_load_base();
            matrix_product(&matrix_current, &camera_matrices.rotation,
                           &matrix_current);
            if (effect->variant != EFFECT_IMPACT_UNIT_FLASH) {
                matrix_rotate_x_radians(-TURN_RADIANS * 3 / 16);
            }
            matrix_move(&effect->position.x);
            matrix_scale_by(&scale.x);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, 0, mesh, &matrix, alpha * 0.35F);
        }
        if (effect->age < life_tenth || effect->age >= life_tenth * 9) {
            break;
        }
        short mesh;
        float grow;
        if (effect->age < life_tenth * 4) {
            mesh = (effect->age >> 1) + (EFFECT_RUN_FIRST_MESH - 2);
            alpha = 1.0F;
            grow = (effect->age - 2) * 0.1F + 1.0F;
        } else {
            mesh = EFFECT_RUN_LAST_MESH;
            float late = (effect->age - life_tenth * 4) * 0.1F;
            alpha = 1.0F - late;
            grow = late + 2.4F;
        }
        mesh = mesh > EFFECT_RUN_LAST_MESH ? EFFECT_RUN_LAST_MESH : mesh;
        mesh = mesh < EFFECT_RUN_FIRST_MESH ? EFFECT_RUN_FIRST_MESH : mesh;
        float size = effect->impact_runs.run_scale * grow;
        vector_set(&scale, size, size, 1.0F, 1.0F);
        matrix_load_base();
        matrix_product(&matrix_current, &camera_matrices.rotation,
                       &matrix_current);
        if (effect->variant != EFFECT_IMPACT_UNIT_FLASH) {
            matrix_rotate_x_radians(-TURN_RADIANS * 3 / 16);
        }
        matrix_rotate_y_radians(TURN_RADIANS / 16);
        matrix_move(&effect->impact_runs.second_point[0]);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, 0, mesh, &matrix, alpha * 0.35F);
        break;
    }
    // a pair of copies faces the camera, turned apart about y
    case EFFECT_IMPACT_CROSSED_ALT:
    case EFFECT_IMPACT_LONG_CHARGE_CROSSED:
    case EFFECT_IMPACT_LONG_FULL_CROSSED: {
        float ratio = (float)(effect->age - 1) / effect->life;
        float mesh_alpha;
        if (effect->age - 1 < effect->life * 0.5F) {
            mesh_alpha = effect_impact_variant_mesh_alpha;
        } else {
            mesh_alpha = (1.0F - ratio) * effect_impact_variant_mesh_alpha /
                         (1.0F - 0.5F);
        }
        float size;
        if (effect->variant == EFFECT_IMPACT_LONG_CHARGE_CROSSED ||
            effect->variant == EFFECT_IMPACT_LONG_FULL_CROSSED) {
            mesh_alpha = mesh_alpha * 0.7F;
            size = effect->age * 0.18F;
        } else {
            mesh_alpha = mesh_alpha * 0.7F * 1.2F;
            size = ratio * 6.0F;
        }
        vector_set(&scale, size, size, 1.0F, 1.0F);
        matrix_load_base();
        matrix_product(&matrix_current, &camera_matrices.rotation,
                       &matrix_current);
        matrix_rotate_y_radians(TURN_RADIANS * 3 / 16);
        matrix_rotate_x_radians(-TURN_RADIANS * 3 / 32);
        matrix_move(&effect->position.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled_ignoring_scale(effect->model, 0, variant_mesh,
                                           &matrix, mesh_alpha, 1.0F);
        matrix_load_base();
        matrix_product(&matrix_current, &camera_matrices.rotation,
                       &matrix_current);
        matrix_rotate_y_radians(EFFECT_IMPACT_TURN_BACK);
        matrix_rotate_x_radians(-TURN_RADIANS * 3 / 32);
        matrix_move(&effect->position.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled_ignoring_scale(effect->model, 0, variant_mesh,
                                           &matrix, mesh_alpha, 1.0F);
        break;
    }
    // the tinted parry flash uses the same pair with a colour multiplier
    case EFFECT_IMPACT_CROSSED:
    case EFFECT_IMPACT_CHARGE_CROSSED:
    case EFFECT_IMPACT_FULL_CROSSED:
    case EFFECT_IMPACT_DOKU_CROSSED:
    case EFFECT_IMPACT_S_MUR_CROSSED:
    case EFFECT_IMPACT_SMALL_CROSSED:
    case EFFECT_IMPACT_TINTED_CROSSED:
    case EFFECT_IMPACT_TITAN_CROSSED: {
        float ratio = (float)(effect->age - 1) / effect->life;
        PassStates *states = 0;
        float mesh_alpha;
        if (effect->age - 1 < effect->life * 0.5F) {
            mesh_alpha = effect_impact_variant_mesh_alpha;
        } else {
            mesh_alpha = (1.0F - ratio) * effect_impact_variant_mesh_alpha /
                         (1.0F - 0.5F);
        }
        float size;
        if (effect->variant == EFFECT_IMPACT_CHARGE_CROSSED ||
            effect->variant == EFFECT_IMPACT_FULL_CROSSED ||
            effect->variant == EFFECT_IMPACT_TITAN_CROSSED ||
            effect->variant == EFFECT_IMPACT_DOKU_CROSSED ||
            effect->variant == EFFECT_IMPACT_S_MUR_CROSSED) {
            mesh_alpha = mesh_alpha * 0.7F;
            size = effect->age * 0.36F;
        } else {
            mesh_alpha = mesh_alpha * 0.7F * 1.2F;
            size = ratio * 6.0F;
        }
        if (effect->variant == EFFECT_IMPACT_SMALL_CROSSED) {
            size = size * 0.4F;
        }
        if (effect->variant == EFFECT_IMPACT_TINTED_CROSSED) {
            effect_impact_tint.w = mesh_alpha * 255.0F;
            states =
                pass_states_factor_queue(0, color_pack(&effect_impact_tint.x));
        }
        vector_set(&scale, size, size, 1.0F, 1.0F);
        matrix_load_base();
        matrix_product(&matrix_current, &camera_matrices.rotation,
                       &matrix_current);
        matrix_rotate_y_radians(TURN_RADIANS * 3 / 16);
        matrix_rotate_x_radians(-TURN_RADIANS * 3 / 32);
        matrix_move(&effect->position.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, states, variant_mesh, &matrix,
                            mesh_alpha);
        matrix_load_base();
        matrix_product(&matrix_current, &camera_matrices.rotation,
                       &matrix_current);
        matrix_rotate_y_radians(EFFECT_IMPACT_TURN_BACK);
        matrix_rotate_x_radians(-TURN_RADIANS * 3 / 32);
        matrix_move(&effect->position.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, states, variant_mesh, &matrix,
                            mesh_alpha);
        break;
    }
    // one mesh, lying level
    case EFFECT_IMPACT_FLAT:
    case EFFECT_IMPACT_CHARGE_FLAT:
    case EFFECT_IMPACT_FULL_FLAT: {
        float ratio = (float)(effect->age - 1) / effect->life;
        // @hack redundant: none of the flat cases can match
        // EFFECT_IMPACT_TILTED
        float start = 0.5F;
        if (effect->variant != EFFECT_IMPACT_TILTED) {
            start = 0.13F;
        }
        if (effect->age - 1 < effect->life * start) {
            alpha = 1.0F;
        } else {
            alpha = (1.0F - ratio) / (1.0F - start);
        }
        float size;
        if (effect->variant == EFFECT_IMPACT_CHARGE_FLAT) {
            size = ratio * 6.5F;
        } else if (effect->variant == EFFECT_IMPACT_FULL_FLAT) {
            size = ratio * 24.0F + 2.0F;
        } else {
            alpha = (alpha * 1.4F) * effect_impact_variant_mesh_alpha;
            size = ratio * 6.5F;
        }
        vector_set(&scale, size, size, 1.0F, 1.0F);
        matrix_load_base();
        matrix_rotate_x_radians(QUARTER_TURN_RADIANS);
        matrix_move(&effect->position.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled_ignoring_scale(effect->model, 0, variant_mesh,
                                           &matrix, alpha, 1.0F);
        break;
    }
    // a pair a sixteenth of a turn apart about y
    case EFFECT_IMPACT_TILTED_ALT:
    case EFFECT_IMPACT_LONG_CHARGE_TILTED:
    case EFFECT_IMPACT_LONG_FULL_TILTED: {
        float ratio = (float)(effect->age - 1) / effect->life;
        float start = 0.5F;
        if (effect->variant != EFFECT_IMPACT_TILTED_ALT) {
            start = 0.13F;
        }
        if (effect->age - 1 < effect->life * start) {
            alpha = 1.0F;
        } else {
            alpha = (1.0F - ratio) / (1.0F - start);
        }
        if (effect->variant != EFFECT_IMPACT_LONG_CHARGE_TILTED &&
            effect->variant != EFFECT_IMPACT_LONG_FULL_TILTED) {
            alpha = (alpha * 1.4F) * effect_impact_variant_mesh_alpha;
        }
        float size = ratio * 6.5F;
        vector_set(&scale, size, size, 1.0F, 1.0F);
        matrix_load_base();
        matrix_product(&matrix_current, &camera_matrices.rotation,
                       &matrix_current);
        matrix_rotate_x_radians(effect->angles[0]);
        matrix_move(&effect->position.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled_ignoring_scale(effect->model, 0, variant_mesh,
                                           &matrix, alpha, 1.0F);
        matrix_load_base();
        matrix_product(&matrix_current, &camera_matrices.rotation,
                       &matrix_current);
        matrix_rotate_x_radians(effect->angles[0]);
        matrix_rotate_y_radians(TURN_RADIANS / 16);
        matrix_move(&effect->position.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled_ignoring_scale(effect->model, 0, variant_mesh,
                                           &matrix, alpha, 1.0F);
        break;
    }
    // unlike the case above, this tilted pair uses mesh_queue_unculled
    case EFFECT_IMPACT_TILTED:
    case EFFECT_IMPACT_CHARGE_TILTED:
    case EFFECT_IMPACT_FULL_TILTED:
    case EFFECT_IMPACT_DOKU_TILTED:
    case EFFECT_IMPACT_S_MUR_TILTED:
    case EFFECT_IMPACT_SMALL_TILTED:
    case EFFECT_IMPACT_TITAN_TILTED: {
        float ratio = (float)(effect->age - 1) / effect->life;
        float start = 0.5F;
        if (effect->variant != EFFECT_IMPACT_TILTED) {
            start = 0.13F;
        }
        if (effect->age - 1 < effect->life * start) {
            alpha = 1.0F;
        } else {
            alpha = (1.0F - ratio) / (1.0F - start);
        }
        if (effect->variant != EFFECT_IMPACT_CHARGE_TILTED &&
            effect->variant != EFFECT_IMPACT_FULL_TILTED &&
            effect->variant != EFFECT_IMPACT_TITAN_TILTED &&
            effect->variant != EFFECT_IMPACT_DOKU_TILTED &&
            effect->variant != EFFECT_IMPACT_S_MUR_TILTED) {
            alpha = (alpha * 1.4F) * effect_impact_variant_mesh_alpha;
        }
        float size = ratio * 6.5F;
        if (effect->variant == EFFECT_IMPACT_SMALL_TILTED) {
            size = size * 0.4F;
        }
        vector_set(&scale, size, size, 1.0F, 1.0F);
        matrix_load_base();
        matrix_product(&matrix_current, &camera_matrices.rotation,
                       &matrix_current);
        matrix_rotate_x_radians(effect->angles[0]);
        matrix_move(&effect->position.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, 0, variant_mesh, &matrix, alpha);
        matrix_load_base();
        matrix_product(&matrix_current, &camera_matrices.rotation,
                       &matrix_current);
        matrix_rotate_x_radians(effect->angles[0]);
        matrix_rotate_y_radians(TURN_RADIANS / 16);
        matrix_move(&effect->position.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, 0, variant_mesh, &matrix, alpha);
        break;
    }
    case EFFECT_IMPACT_DIRECTED_FLASH:
    case EFFECT_IMPACT_HALF_FLASH: {
        if (effect->age < EFFECT_IMPACT_SHOWN_STEPS) {
            Vector toward;
            vector_subtract(&toward, &camera.position, &camera.target);
            vector_set_length(&toward, &toward, EFFECT_IMPACT_TOWARD_CAMERA);
            short mesh;
            unsigned short frame = effect->age;
            if (frame < EFFECT_IMPACT_FULL_STEPS) {
                mesh = frame + EFFECT_RUN_FIRST_MESH;
                if (frame >= EFFECT_IMPACT_RUN_STEPS) {
                    mesh = EFFECT_RUN_LAST_MESH;
                }
                alpha = 1.0F;
            } else {
                mesh = EFFECT_RUN_LAST_MESH;
                alpha = 1.0F - (frame - EFFECT_IMPACT_FULL_STEPS) *
                                   EFFECT_IMPACT_FADE_STEP;
            }
            mesh = mesh > EFFECT_RUN_LAST_MESH ? EFFECT_RUN_LAST_MESH : mesh;
            mesh = mesh < EFFECT_RUN_FIRST_MESH ? EFFECT_RUN_FIRST_MESH : mesh;
            float steps = frame;
            float size = steps * 0.41F;
            if (effect->variant == EFFECT_IMPACT_HALF_FLASH) {
                size = size * 0.5F;
            }
            vector_set(&scale, size, size, 1.0F, 1.0F);
            Vector offset;
            vector_scale(&offset, &effect->impact.direction, steps * 0.1F);
            Vector point;
            vector_add(&point, &offset, &effect->position);
            vector_add(&point, &point, &toward);
            matrix_load_base();
            matrix_rotate_z_radians(effect->angles[2]);
            matrix_rotate_y_radians(effect->angles[1]);
            matrix_rotate_x_radians(effect->angles[0]);
            matrix_move(&point.x);
            matrix_scale_by(&scale.x);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, 0, mesh, &matrix, alpha * 0.7F);
        }
        if (!distort) {
            break;
        }
        Distortion *distortion = distortion_new();
        if (!distortion) {
            break;
        }
        unsigned short frame = effect->age;
        if (frame < EFFECT_IMPACT_SHOWN_STEPS) {
            if (frame < EFFECT_IMPACT_FULL_STEPS) {
                alpha = 1.0F;
            } else {
                alpha = 1.0F - (frame - EFFECT_IMPACT_FULL_STEPS) *
                                   EFFECT_IMPACT_FADE_STEP;
            }
            float steps = frame;
            float size = steps * 0.24F;
            if (effect->variant == EFFECT_IMPACT_HALF_FLASH) {
                size = size * 0.5F;
            }
            vector_set(&scale, size, size, 1.0F, 1.0F);
            Vector offset;
            vector_scale(&offset, &effect->impact.direction, steps * 0.1F);
            Vector point;
            vector_add(&point, &offset, &effect->position);
            matrix_load_base();
            matrix_rotate_z_radians(effect->angles[2]);
            matrix_rotate_y_radians(effect->angles[1]);
            matrix_rotate_x_radians(effect->angles[0]);
            matrix_move(&point.x);
            matrix_scale_by(&scale.x);
            matrix_current_get(&matrix);
            distortion->alpha = alpha;
            ModelNode *node = model_node_distortion_queue(
                effects_model, EFFECT_DISTORTED_MESH, distortion);
            if (node && node->states) {
                mesh_queue_unculled(effects_model, node->states,
                                    EFFECT_DISTORTED_MESH, &matrix, alpha);
            }
        }
        break;
    }
    // two runs move the same way from different points. the second is two steps
    // behind in mesh and size, but not in reach
    case EFFECT_IMPACT_STAGGERED_RUNS: {
        unsigned short frame = effect->age;
        if (frame < EFFECT_IMPACT_SHOWN_STEPS) {
            short mesh;
            if (frame < EFFECT_IMPACT_RUN_STEPS) {
                mesh = frame + EFFECT_RUN_FIRST_MESH;
                alpha = 1.0F;
            } else {
                mesh = EFFECT_RUN_LAST_MESH;
                alpha = 1.0F - (frame - EFFECT_IMPACT_RUN_STEPS) * 0.125F;
            }
            float size = effect->age * 0.45F;
            float reach = effect->age * 0.6F;
            vector_set(&scale, size, size, 1.0F, 1.0F);
            Vector offset;
            vector_scale(&offset, &effect->impact_staggered_runs.direction,
                         reach);
            Vector point;
            vector_add(&point, &offset, &effect->position);
            matrix_load_base();
            matrix_rotate_z_radians(effect->angles[2]);
            matrix_rotate_y_radians(effect->angles[1]);
            matrix_rotate_x_radians(effect->angles[0]);
            matrix_current_get(&turned);
            matrix_move(&point.x);
            matrix_scale_by(&scale.x);
            matrix_current_get(&matrix);
            mesh_queue_unculled_ignoring_scale(effect->model, 0, mesh, &matrix,
                                               alpha, 1.0F);
        }
        frame = effect->age;
        int delay = 2;
        if (frame > delay && frame < delay + EFFECT_IMPACT_SHOWN_STEPS) {
            short mesh;
            if (frame < delay + EFFECT_IMPACT_RUN_STEPS) {
                mesh = frame - delay + EFFECT_RUN_FIRST_MESH;
                alpha = 1.0F;
            } else {
                mesh = EFFECT_RUN_LAST_MESH;
                alpha =
                    1.0F - (frame - delay - EFFECT_IMPACT_RUN_STEPS) * 0.125F;
            }
            float size = (effect->age - delay) * 0.45F;
            float reach = effect->age * 0.6F;
            vector_set(&scale, size, size, 1.0F, 1.0F);
            Vector offset;
            vector_scale(&offset, &effect->impact_staggered_runs.direction,
                         reach);
            Vector point;
            vector_add(&point, &offset,
                       &effect->impact_staggered_runs.second_point);
            // @bug uninitialized: the first run sets turned only before age 15.
            // the second still loads it at ages 15 and 16. at age 15 the draw
            // queues the mesh at alpha 0.125
#ifdef NGB_ARM64
            // the xbox value is unknown there. choose the first run's turn
            if (effect->age >= EFFECT_IMPACT_SHOWN_STEPS) {
                matrix_load_base();
                matrix_rotate_z_radians(effect->angles[2]);
                matrix_rotate_y_radians(effect->angles[1]);
                matrix_rotate_x_radians(effect->angles[0]);
                matrix_current_get(&turned);
            }
#endif
            matrix_load(&turned);
            matrix_move(&point.x);
            matrix_scale_by(&scale.x);
            matrix_current_get(&matrix);
            mesh_queue_unculled_ignoring_scale(effect->model, 0, mesh, &matrix,
                                               alpha, 1.0F);
        }
        break;
    }
    case EFFECT_IMPACT_RISE_EACH_STEP: {
        unsigned short frame = effect->age;
        short mesh;
        if (frame < EFFECT_IMPACT_RUN_STEPS) {
            mesh = frame + EFFECT_RUN_FIRST_MESH;
            alpha = 1.0F;
        } else {
            mesh = EFFECT_RUN_LAST_MESH;
            alpha = 1.0F - (frame - EFFECT_IMPACT_RUN_STEPS) * 0.1F;
            if (alpha < 0.0F) {
                alpha = 0.0F;
            }
        }
        mesh = mesh > EFFECT_RUN_LAST_MESH ? EFFECT_RUN_LAST_MESH : mesh;
        mesh = mesh < EFFECT_RUN_FIRST_MESH ? EFFECT_RUN_FIRST_MESH : mesh;
        float size = effect->age * 0.5F;
        float reach = effect->age * 0.6F;
        vector_set(&scale, size, size, 1.0F, 1.0F);
        Vector offset;
        vector_scale(&offset, &effect->impact.direction, reach);
        Vector point;
        // @hack spelling: here and below, sums go through vector_x and
        // references rather than vector_add and vector_subtract
        vector_x(point) = offset.x + effect->position.x;
        point.y = offset.y + effect->position.y;
        point.z = offset.z + effect->position.z;
        matrix_load_base();
        matrix_rotate_z_radians(effect->angles[2]);
        matrix_rotate_y_radians(effect->angles[1]);
        matrix_rotate_x_radians(effect->angles[0]);
        // @hack redundant: nothing reads the saved rotation
        matrix_current_get(&turned);
        matrix_move(&point.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, 0, mesh, &matrix, alpha * 0.5F);
        break;
    }
    // double and circle rises add a larger copy ten steps ahead
    case EFFECT_IMPACT_RISE:
    case EFFECT_IMPACT_DOUBLE_RISE:
    case EFFECT_IMPACT_FAINT_RISE:
    case EFFECT_IMPACT_CIRCLE_RISE:
    case EFFECT_IMPACT_SMOKE_RISE: {
        unsigned short frame = effect->age;
        short mesh;
        if (frame < EFFECT_IMPACT_RUN_PAIRED_STEPS) {
            mesh = (frame >> 1) + EFFECT_RUN_FIRST_MESH;
            alpha = 1.0F;
        } else {
            mesh = EFFECT_RUN_LAST_MESH;
            alpha = 1.0F - (frame - EFFECT_IMPACT_RUN_PAIRED_STEPS) * 0.1F;
            if (alpha > 1.0F) {
                alpha = 1.0F;
            } else if (alpha < 0.0F) {
                alpha = 0.0F;
            }
        }
        mesh = mesh > EFFECT_RUN_LAST_MESH ? EFFECT_RUN_LAST_MESH : mesh;
        mesh = mesh < EFFECT_RUN_FIRST_MESH ? EFFECT_RUN_FIRST_MESH : mesh;
        if (effect->variant == EFFECT_IMPACT_FAINT_RISE ||
            effect->variant == EFFECT_IMPACT_SMOKE_RISE) {
            alpha = alpha * 0.65F;
        }
        float size = effect->age * 0.5F;
        Vector offset;
        vector_scale(&offset, &effect->impact.direction, effect->age);
        Vector point;
        const Vector &offset_alias = offset;
        vector_x(point) = vector_x(offset) + effect->position.x;
        point.y = offset_alias.y + effect->position.y;
        point.z = offset_alias.z + effect->position.z;
        vector_set(&scale, size, size, 1.0F, 1.0F);
        matrix_load_base();
        matrix_rotate_z_radians(effect->angles[2]);
        matrix_rotate_y_radians(effect->angles[1]);
        matrix_rotate_x_radians(effect->angles[0]);
        matrix_current_get(&turned);
        matrix_move(&point.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, 0, mesh, &matrix,
                            effect_impact_rising_run_alpha * alpha);
        if (effect->variant != EFFECT_IMPACT_DOUBLE_RISE &&
            effect->variant != EFFECT_IMPACT_CIRCLE_RISE) {
            break;
        }
        vector_scale(&scale, &scale, 1.2F);
        vector_scale(&offset, &effect->impact.direction, 10.0F);
        vector_x(point) += vector_x(offset);
        point.y += offset.y;
        point.z += offset.z;
        matrix_load(&turned);
        matrix_move(&point.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, 0, mesh, &matrix,
                            effect_impact_rising_run_alpha * alpha);
        break;
    }
    case EFFECT_IMPACT_LONG_FLASH_DISTORTED:
    case EFFECT_IMPACT_LONG_FLASH: {
        if (effect->age < EFFECT_IMPACT_LONG_SHOWN_STEPS) {
            Vector toward;
            Vector &toward_alias = toward;
            toward_alias.x = camera.position.x - camera.target.x;
            toward.y = camera.position.y - camera.target.y;
            toward.z = camera.position.z - camera.target.z;
            vector_set_length(&toward, &toward, EFFECT_IMPACT_TOWARD_CAMERA);
            short mesh;
            unsigned short frame = effect->age;
            if (frame < EFFECT_IMPACT_FULL_STEPS) {
                mesh = frame + EFFECT_RUN_FIRST_MESH;
                if (frame >= EFFECT_IMPACT_RUN_STEPS) {
                    mesh = EFFECT_RUN_LAST_MESH;
                }
                alpha = 1.0F;
            } else {
                mesh = EFFECT_RUN_LAST_MESH;
                alpha = 1.0F - (frame - EFFECT_IMPACT_FULL_STEPS) *
                                   EFFECT_IMPACT_LONG_FADE_STEP;
            }
            float size = effect->age * 0.5F;
            float reach = effect->age * 0.1F;
            vector_set(&scale, size, size, 1.0F, 1.0F);
            Vector offset;
            vector_scale(&offset, &effect->impact.direction, reach);
            Vector point;
            Vector &point_alias = point;
            point_alias.x = offset.x + effect->position.x;
            point.y = offset.y + effect->position.y;
            point.z = offset.z + effect->position.z;
            point_alias.x += vector_x(toward);
            point.y += toward.y;
            point.z += toward.z;
            matrix_load_base();
            matrix_rotate_z_radians(effect->angles[2]);
            matrix_rotate_y_radians(effect->angles[1]);
            matrix_rotate_x_radians(effect->angles[0]);
            matrix_move(&point.x);
            matrix_scale_by(&scale.x);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, 0, mesh, &matrix, alpha * 0.7F);
        }
        if (effect->variant == EFFECT_IMPACT_LONG_FLASH) {
            break;
        }
        if (!distort) {
            break;
        }
        Distortion *distortion = distortion_new();
        if (!distortion) {
            break;
        }
        unsigned short frame = effect->age;
        if (frame < EFFECT_IMPACT_LONG_SHOWN_STEPS) {
            float fade = 1.0F;
            if (frame >= EFFECT_IMPACT_FULL_STEPS) {
                fade = 1.0F - (frame - EFFECT_IMPACT_FULL_STEPS) *
                                  EFFECT_IMPACT_LONG_FADE_STEP;
            }
            alpha = fade * 0.6F;
            float size = effect->age * 0.48F;
            float reach = effect->age * 0.1F;
            vector_set(&scale, size, size, 1.0F, 1.0F);
            Vector offset;
            vector_scale(&offset, &effect->impact.direction, reach);
            Vector point;
            vector_x(point) = offset.x + effect->position.x;
            point.y = offset.y + effect->position.y;
            point.z = offset.z + effect->position.z;
            matrix_load_base();
            matrix_rotate_z_radians(effect->angles[2]);
            matrix_rotate_y_radians(effect->angles[1]);
            matrix_rotate_x_radians(effect->angles[0]);
            matrix_move(&point.x);
            matrix_scale_by(&scale.x);
            matrix_current_get(&matrix);
            distortion->alpha = alpha;
            ModelNode *node = model_node_distortion_queue(
                effects_model, EFFECT_DISTORTED_MESH, distortion);
            if (node && node->states) {
                mesh_queue_unculled(effects_model, node->states,
                                    EFFECT_DISTORTED_MESH, &matrix, alpha);
            }
        }
        break;
    }
    // the directed flash with its mesh sequence and distortion facing the
    // camera
    case EFFECT_IMPACT_FACING_FLASH: {
        if (effect->age < EFFECT_IMPACT_SHOWN_STEPS) {
            Vector toward;
            toward.x = camera.position.x - camera.target.x;
            toward.y = camera.position.y - camera.target.y;
            toward.z = camera.position.z - camera.target.z;
            vector_set_length(&toward, &toward, EFFECT_IMPACT_TOWARD_CAMERA);
            short mesh;
            unsigned short frame = effect->age;
            if (frame < EFFECT_IMPACT_FULL_STEPS) {
                mesh = frame + EFFECT_RUN_FIRST_MESH;
                if (frame >= EFFECT_IMPACT_RUN_STEPS) {
                    mesh = EFFECT_RUN_LAST_MESH;
                }
                alpha = 1.0F;
            } else {
                mesh = EFFECT_RUN_LAST_MESH;
                alpha = 1.0F - (frame - EFFECT_IMPACT_FULL_STEPS) *
                                   EFFECT_IMPACT_FADE_STEP;
            }
            float size = effect->age * 0.41F;
            float reach = effect->age * 0.1F;
            vector_set(&scale, size, size, 1.0F, 1.0F);
            Vector offset;
            vector_scale(&offset, &effect->impact.direction, reach);
            Vector point;
            point.x = vector_x(offset) + effect->position.x;
            point.y = offset.y + effect->position.y;
            point.z = offset.z + effect->position.z;
            point.x += toward.x;
            point.y += toward.y;
            point.z += toward.z;
            matrix_load_base();
            matrix_product(&matrix_current, &camera_matrices.rotation,
                           &matrix_current);
            matrix_move(&point.x);
            matrix_scale_by(&scale.x);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, 0, mesh, &matrix, alpha * 0.7F);
        }
        if (!distort) {
            break;
        }
        Distortion *distortion = distortion_new();
        if (!distortion) {
            break;
        }
        unsigned short frame = effect->age;
        if (frame < EFFECT_IMPACT_SHOWN_STEPS) {
            if (frame < EFFECT_IMPACT_FULL_STEPS) {
                alpha = 1.0F;
            } else {
                alpha = 1.0F - (frame - EFFECT_IMPACT_FULL_STEPS) *
                                   EFFECT_IMPACT_FADE_STEP;
            }
            float size = effect->age * 0.24F;
            float reach = effect->age * 0.1F;
            vector_set(&scale, size, size, 1.0F, 1.0F);
            Vector offset;
            vector_scale(&offset, &effect->impact.direction, reach);
            Vector point;
            point.x = vector_x(offset) + effect->position.x;
            point.y = offset.y + effect->position.y;
            point.z = offset.z + effect->position.z;
            matrix_load_base();
            matrix_product(&matrix_current, &camera_matrices.rotation,
                           &matrix_current);
            matrix_move(&point.x);
            matrix_scale_by(&scale.x);
            matrix_current_get(&matrix);
            distortion->alpha = alpha;
            ModelNode *node = model_node_distortion_queue(
                effects_model, EFFECT_DISTORTED_MESH, distortion);
            if (node && node->states) {
                mesh_queue_unculled(effects_model, node->states,
                                    EFFECT_DISTORTED_MESH, &matrix, alpha);
            }
        }
        break;
    }
    // mesh 0x3a travels, with a second copy eight steps behind. the other
    // meshes stay near the effect's point
    case EFFECT_IMPACT_GROUND_BURST: {
        unsigned short frame = effect->age;
        if (frame < 6) {
            alpha = 1.0F;
        } else {
            alpha = 0.6F - (frame - 6) * 0.1F;
            if (alpha > 1.0F) {
                alpha = 1.0F;
            } else if (alpha < 0.0F) {
                alpha = 0.0F;
            }
        }
        float size = effect->age * 0.2F + 1.0F;
        Vector offset;
        vector_scale(&offset, &effect->impact_ground_burst.direction,
                     effect->age);
        Vector point;
        point.x = vector_x(offset) + effect->position.x;
        point.y = offset.y + effect->position.y;
        point.z = offset.z + effect->position.z;
        vector_set(&scale, size, size, 1.0F, 1.0F);
        matrix_load_base();
        matrix_rotate_z_radians(effect->angles[2]);
        matrix_rotate_y_radians(effect->angles[1]);
        matrix_rotate_x_radians(effect->angles[0]);
        matrix_current_get(&turned);
        matrix_move(&point.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, 0, 0x3a, &matrix,
                            effect_impact_ground_burst_alpha * alpha);
        if (effect->age > EFFECT_IMPACT_SECOND_BURST_DELAY) {
            int second_age = effect->age - EFFECT_IMPACT_SECOND_BURST_DELAY;
            if (second_age < 6) {
                alpha = 1.0F;
            } else {
                alpha = 0.6F - (second_age - 6) * 0.1F;
                if (alpha > 1.0F) {
                    alpha = 1.0F;
                } else if (alpha < 0.0F) {
                    alpha = 0.0F;
                }
            }
            size = second_age * 0.2F + 1.0F;
            vector_scale(&offset, &effect->impact_ground_burst.direction,
                         second_age);
            point.x = vector_x(offset) + effect->position.x;
            point.y = offset.y + effect->position.y;
            point.z = offset.z + effect->position.z;
            vector_set(&scale, size, size, 1.0F, 1.0F);
            matrix_load_base();
            matrix_rotate_z_radians(effect->angles[2]);
            matrix_rotate_y_radians(effect->angles[1]);
            matrix_rotate_x_radians(effect->angles[0]);
            matrix_current_get(&turned);
            matrix_move(&point.x);
            matrix_scale_by(&scale.x);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, 0, 0x3a, &matrix,
                                effect_impact_ground_burst_alpha * alpha);
        }
        // @hack redundant: only the ground burst reaches this check and age is
        // unsigned
        if (effect->variant != EFFECT_IMPACT_GROUND_BURST) {
            break;
        }
        int age = effect->age;
        if (age < 0) {
            break;
        }
        if (age < 19) {
            if (age < 4) {
                alpha = 1.0F;
            } else {
                alpha = 1.0F - (age - 4) * (1.0F / 15.0F);
                if (alpha > 1.0F) {
                    alpha = 1.0F;
                } else if (alpha < 0.0F) {
                    alpha = 0.0F;
                }
            }
            float size = age * 0.05F + 1.2F;
            // @hack redundant: size overwrites the initial 1 in scale.y
            vector_set(&scale, size, 1.0F, size, 1.0F);
            scale.y = size;
            Vector offset;
            vector_scale(&offset, &effect->impact_ground_burst.direction, 0.1F);
            point.x = vector_x(offset) + effect->position.x;
            point.y = offset.y + effect->position.y;
            point.z = offset.z + effect->position.z;
            matrix_load(&turned);
            matrix_rotate_x_radians(QUARTER_TURN_RADIANS);
            matrix_rotate_y_radians(effect->impact_ground_burst.spin_turns.x);
            matrix_move(&point.x);
            matrix_scale_by(&scale.x);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, 0, 0x39, &matrix,
                                effect_impact_ground_burst_alpha * alpha);
            matrix_load(&turned);
            matrix_rotate_x_radians(QUARTER_TURN_RADIANS);
            matrix_rotate_y_radians(effect->impact_ground_burst.spin_turns.y);
            matrix_move(&point.x);
            matrix_scale_by(&scale.x);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, 0, 0x39, &matrix,
                                effect_impact_ground_burst_alpha * alpha);
        }
        if (age < 24) {
            Vector offset;
            vector_scale(&offset, &effect->impact_ground_burst.direction, 1.0F);
            point.x = vector_x(offset) + effect->position.x;
            point.y = offset.y + effect->position.y;
            point.z = offset.z + effect->position.z;
            if (age < 4) {
                alpha = 1.0F;
            } else {
                alpha = 1.0F - (age - 4) * 0.2F;
                if (alpha > 1.0F) {
                    alpha = 1.0F;
                } else if (alpha < 0.0F) {
                    alpha = 0.0F;
                }
            }
            vector_set(&scale, 1.2F, 1.2F, 1.2F, 1.0F);
            vector_scale(&scale, &scale, 1.5F);
            matrix_load(&turned);
            matrix_rotate_x_radians(QUARTER_TURN_RADIANS);
            matrix_rotate_y_radians(-TURN_RADIANS * 3 / 4);
            matrix_move(&point.x);
            matrix_translate_xyz(0.0F, 0.0F, 1.0F);
            matrix_scale_by(&scale.x);
            matrix_current_get(&matrix);
            mesh_queue_unculled(effect->model, 0, 0x37, &matrix,
                                effect_impact_ground_burst_alpha * alpha);
        }
        if (age >= 20) {
            break;
        }
        if (age < 4) {
            alpha = 1.0F;
        } else {
            alpha = 1.0F - (age - 4) * 0.0625F;
            if (alpha > 1.0F) {
                alpha = 1.0F;
            } else if (alpha < 0.0F) {
                alpha = 0.0F;
            }
        }
        size = age * 0.1F + 1.0F;
        vector_set(&scale, size, size, size, 1.0F);
        matrix_load(&turned);
        matrix_rotate_x_radians(QUARTER_TURN_RADIANS);
        matrix_rotate_y_radians(effect->impact_ground_burst.still_turns.x);
        matrix_move(&point.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, 0, 0x38, &matrix,
                            effect_impact_ground_burst_alpha * alpha);
        matrix_load(&turned);
        matrix_rotate_x_radians(QUARTER_TURN_RADIANS);
        matrix_rotate_y_radians(effect->impact_ground_burst.still_turns.y);
        matrix_move(&point.x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled(effect->model, 0, 0x38, &matrix,
                            effect_impact_ground_burst_alpha * alpha);
        break;
    }
    case EFFECT_IMPACT_PARRY_BURST: {
        // @hack spelling: from and frames each repeat one value. animated
        // repeats the last two meshes
        float from[3] = {0.5F, 0.5F, 0.5F};
        float to[3] = {4.5F, 2.5F, 2.5F};
        short meshes[3] = {0xbe, 0xbf, 0xc0};
        short animated[2] = {0xbf, 0xc0};
        int frames[3] = {20, 20, 20};
        float alphas[3] = {0.8F, 1.0F, 1.0F};
        for (unsigned int i = 0; i < sizeof animated / sizeof animated[0];
             i++) {
            ModelNode *node = model_node_find(effect->model, animated[i]);
            if (node) {
                // @hack link: calling node_texture_animations_tick_and_queue
                // here would emit a separate copy of the helper
                if (node->animations && !world_paused) {
                    texture_animations_tick(node->animations);
                }
                texture_animations_queue(&node->states, node->animations);
            }
        }
        for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
            float t = (float)effect->age / frames[i];
            if (t > 1.0F) {
                t = 1.0F;
            } else if (t < 0.0F) {
                t = 0.0F;
            }
            float size = (to[i] - from[i]) * t + from[i];
            ModelNode *node = model_node_find(effect->model, meshes[i]);
            matrix_load_base();
            matrix_rotate_z_radians(effect->angles[2]);
            matrix_rotate_y_radians(effect->angles[1]);
            matrix_rotate_x_radians(effect->angles[0]);
            matrix_move(&effect->position.x);
            matrix_scale(size, size, size);
            // @bug memory: a missing node for any of these three meshes turns
            // the states lookup into a null dereference
            mesh_queue_unculled(effect->model, node->states, meshes[i],
                                &matrix_current, (1.0F - t) * alphas[i]);
        }
        break;
    }
    // centre the crossed pair on part 0 of the player
    case EFFECT_IMPACT_PLAYER_CROSSED: {
        float ratio = (float)(effect->age - 1) / effect->life;
        float mesh_alpha;
        if (effect->age - 1 < effect->life * 0.6F) {
            mesh_alpha = effect_impact_variant_mesh_alpha;
        } else {
            mesh_alpha = FLOAT_QUOTIENT((1.0F - ratio) *
                                            effect_impact_variant_mesh_alpha,
                                        (1.0F - 0.6F));
        }
        mesh_alpha = mesh_alpha * 0.8F;
        // @hack redundant: scale.x and scale.y repeat the same calculation
        vector_set(&scale, effect->age * 0.072F, effect->age * 0.072F, 1.0F,
                   1.0F);
        matrix_load_base();
        matrix_product(&matrix_current, &camera_matrices.rotation,
                       &matrix_current);
        matrix_rotate_y_radians(TURN_RADIANS * 3 / 16);
        matrix_rotate_x_radians(-TURN_RADIANS * 3 / 32);
        matrix_move(&units[0].vectors[1].x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled_ignoring_scale(effect->model, 0, variant_mesh,
                                           &matrix, mesh_alpha, 1.0F);
        matrix_load_base();
        matrix_product(&matrix_current, &camera_matrices.rotation,
                       &matrix_current);
        matrix_rotate_y_radians(EFFECT_IMPACT_TURN_BACK);
        matrix_rotate_x_radians(-TURN_RADIANS * 3 / 32);
        matrix_move(&units[0].vectors[1].x);
        matrix_scale_by(&scale.x);
        matrix_current_get(&matrix);
        mesh_queue_unculled_ignoring_scale(effect->model, 0, variant_mesh,
                                           &matrix, mesh_alpha, 1.0F);
        break;
    }
    case EFFECT_IMPACT_DISTORTION:
    case EFFECT_IMPACT_SMOKE_DISTORTION: {
        Distortion *distortion = distortion_new();
        if (!distortion) {
            break;
        }
        float ratio = (float)effect->age / effect->life;
        float size = ratio * 1.7F + 0.3F;
        float alpha = 1.0F - ratio;
        distortion->alpha = alpha;
        distortion->two_stages = 1;
        matrix_load_base();
        matrix_translate(effect->unit->position);
        if (effect->variant == EFFECT_IMPACT_SMOKE_DISTORTION) {
            matrix_product(&matrix_current, &camera_matrices.rotation,
                           &matrix_current);
            matrix_rotate_x(ANGLE_TURN / 4);
        }
        matrix_scale(size, size, size);
        ModelNode *node =
            model_node_distortion_queue(effect->model, 0xbd, distortion);
        if (node && node->states) {
            mesh_queue_unculled(effect->model, node->states, 0xbd,
                                &matrix_current, alpha);
        }
        break;
    }
    }
}
