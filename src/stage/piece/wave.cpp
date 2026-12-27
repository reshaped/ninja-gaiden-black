// the wave pieces (stage/piece/wave.h) and their vertex shader's constants

#include <d3d8.h>
#include <d3d8types.h>
#include <d3dx8math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "d3d8/device.h"
#include "d3d8/light.h"
#include "d3d8/state.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/random.h"
#include "math/vector.h"
#include "render/pass_states.h"
#include "render/shader.h"
#include "render/state_cache.h"
#include "stage/piece.h"
#include "stage/piece/wave.h"

void wave_shader_set(Wave *wave);

ShaderPair *stage_shader_pairs[6];

#define WAVE_PHASE_HIGH (10000 * TURN_RADIANS)
#define WAVE_PHASE_FALL 20000.0F

void piece_wave_step(StagePiece *pieces, int stage_index, int index)
{
    if (!pieces[index].used) {
        return;
    }
    StagePiece *piece = &pieces[index];
    ModelNode *node = piece->node;
    Wave *wave = piece->wave;
    matrix_copy(&piece_matrices[stage_index * STAGE_PIECES + index],
                &piece->matrix);
    piece_matrices[stage_index * STAGE_PIECES + index].m[12] =
        piece->position.x;
    piece_matrices[stage_index * STAGE_PIECES + index].m[13] =
        piece->position.y;
    piece_matrices[stage_index * STAGE_PIECES + index].m[14] =
        piece->position.z;
    piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    if (!world_paused) {
        if (rand() % wave->period == 0) {
            wave->steps = wave->period;
            wave->target =
                (wave->high - wave->low) * RANDOM_FRACTION() + wave->low;
        }
        if (wave->steps > 0) {
            wave->rate += (wave->target - wave->rate) / wave->steps;
            wave->steps--;
        }
        wave->phase += wave->rate;
        // @bug logic: the fall isn't in whole turns, so the wave jumps here
        if (wave->phase > WAVE_PHASE_HIGH) {
            wave->phase -= WAVE_PHASE_FALL;
        }
    }
    shader_pair_queue(stage_shader_pairs[stage_index], node, PASS_STATES_MESH,
                      0, 0, STATE_MATERIAL_CALLBACK(wave_shader_set),
                      (StateWord)wave, 0, 0);
}

// the shader's constants, by register. each matrix is transposed
#define WAVE_CONSTANT_CLIP 96 // the world, view and projection
#define WAVE_CONSTANT_WORLD_VIEW 100
#define WAVE_CONSTANT_WORLD 104
#define WAVE_CONSTANT_FIRST_BAND 127 // over_rate, by_phase, then unscaled
#define WAVE_CONSTANT_SECOND_BAND 131
#define WAVE_CONSTANT_UP 136
#define WAVE_CONSTANT_AMBIENT 138
// a direction and a colour for each light
#define WAVE_CONSTANT_DIRECTIONAL_LIGHTS 140
// a position, a colour and an attenuation for each light
#define WAVE_CONSTANT_POINT_LIGHTS 146

// the device's lights that are read, the first of them as directional lights
// and the rest as point lights
#define WAVE_LIGHTS 8
#define WAVE_DIRECTIONAL_LIGHTS 3

// set the shader's constants, as a wave piece is drawn
void wave_shader_set(Wave *wave)
{
    Vector c126 = {0.0F, -1.0F, 0.5F, 1.0F};
    Vector c119 = {HALF_TURN_RADIANS, 1.0F / TURN_RADIANS, TURN_RADIANS, 0.0F};
    // polynomial approximations of sine and cosine for x in [-0.5, 0.5] turns.
    // c116 holds odd powers through x^7 and c117 even powers through x^6
    Vector c116 = {6.27451F, -40.993465F, 76.96732F, -53.542484F};
    Vector c117 = {1.0F, -19.555555F, 60.444443F, -56.88889F};
    Vector c118 = {0.5F, 1.0F / TURN_RADIANS, HALF_TURN_RADIANS, 1.0F};
    Matrix world = *state_cache.transforms[D3DTS_WORLD];
    Matrix world_view;
    Matrix world_view_projection;
    D3DXMatrixMultiply(&world_view, &world, &camera_matrices.view);
    D3DXMatrixMultiply(&world_view_projection, &world_view,
                       &camera_matrices.projection);
    D3DXMatrixTranspose(&world, &world);
    D3DXMatrixTranspose(&world_view, &world_view);
    D3DXMatrixTranspose(&world_view_projection, &world_view_projection);
    D3DDevice_SetVertexShaderConstant4(WAVE_CONSTANT_WORLD, world.m);
    D3DDevice_SetVertexShaderConstant4(WAVE_CONSTANT_WORLD_VIEW, world_view.m);
    D3DDevice_SetVertexShaderConstant4(WAVE_CONSTANT_CLIP,
                                       world_view_projection.m);
    D3DDevice_SetVertexShaderConstant1(126, &c126.x);
    D3DDevice_SetVertexShaderConstant1(119, &c119.x);
    D3DDevice_SetVertexShaderConstant1(116, &c116.x);
    D3DDevice_SetVertexShaderConstant1(117, &c117.x);
    D3DDevice_SetVertexShaderConstant1(118, &c118.x);

    Vector over_rate;
    Vector by_phase;
    Vector unscaled;
    over_rate.x = wave->bands[0].over_rate[0];
    over_rate.y = wave->bands[0].over_rate[1];
    over_rate.z = wave->bands[0].over_rate[2];
    float scale = 1.0F / wave->rate;
    over_rate.x *= scale;
    over_rate.y *= scale;
    over_rate.z *= scale;
    over_rate.w = 1.0F - over_rate.y;
    by_phase.x = wave->bands[0].by_phase[0] * wave->phase;
    by_phase.y = wave->bands[0].by_phase[1] * wave->phase;
    by_phase.z = wave->bands[0].by_phase[2] * wave->phase;
    by_phase.w = 0.0F;
    floats3_copy(&unscaled.x, wave->bands[0].unscaled);
    unscaled.w = 0.0F;
    D3DDevice_SetVertexShaderConstant1(WAVE_CONSTANT_FIRST_BAND, &over_rate.x);
    D3DDevice_SetVertexShaderConstant1(WAVE_CONSTANT_FIRST_BAND + 1,
                                       &by_phase.x);
    D3DDevice_SetVertexShaderConstant1(WAVE_CONSTANT_FIRST_BAND + 2,
                                       &unscaled.x);
    over_rate.x = wave->bands[1].over_rate[0];
    over_rate.y = wave->bands[1].over_rate[1];
    over_rate.z = wave->bands[1].over_rate[2];
    // @hack redundant: scale worked out again, to the same value
    scale = 1.0F / wave->rate;
    over_rate.x *= scale;
    over_rate.y *= scale;
    over_rate.z *= scale;
    over_rate.w = 1.0F - over_rate.y;
    by_phase.x = wave->bands[1].by_phase[0] * wave->phase;
    by_phase.y = wave->bands[1].by_phase[1] * wave->phase;
    by_phase.z = wave->bands[1].by_phase[2] * wave->phase;
    by_phase.w = 0.0F;
    floats3_copy(&unscaled.x, wave->bands[1].unscaled);
    unscaled.w = 0.0F;
    D3DDevice_SetVertexShaderConstant1(WAVE_CONSTANT_SECOND_BAND, &over_rate.x);
    D3DDevice_SetVertexShaderConstant1(WAVE_CONSTANT_SECOND_BAND + 1,
                                       &by_phase.x);
    D3DDevice_SetVertexShaderConstant1(WAVE_CONSTANT_SECOND_BAND + 2,
                                       &unscaled.x);

    D3DDevice *device = D3D__pDevice;
    Vector places[WAVE_LIGHTS] = {0.0F};
    Vector colors[WAVE_LIGHTS] = {0.0F};
    Vector attenuations[WAVE_LIGHTS] = {0.0F};
    Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
    // @hack redundant: ambient zeroed, though each member is set below
    Vector ambient = {0.0F};
    // a directional light's place is its direction, with a w of 0
    for (int i = 0; i < WAVE_DIRECTIONAL_LIGHTS; i++) {
        if (device->lights[i].slot == LIGHT_NO_SLOT) {
            continue;
        }
        D3DLIGHT8 light = D3D__pDevice->lights[i].light;
        if (light.Type != D3DLIGHT_DIRECTIONAL) {
            continue;
        }
        places[i].x = light.Direction.x;
        places[i].y = light.Direction.y;
        places[i].z = light.Direction.z;
        places[i].w = 0.0F;
        colors[i].x = light.Diffuse.r;
        colors[i].y = light.Diffuse.g;
        colors[i].z = light.Diffuse.b;
        colors[i].w = light.Diffuse.a;
    }
    D3DDevice_SetVertexShaderConstant1(WAVE_CONSTANT_UP, &up.x);
    D3DDevice_SetVertexShaderConstant1(WAVE_CONSTANT_DIRECTIONAL_LIGHTS,
                                       &places[0].x);
    D3DDevice_SetVertexShaderConstant1(WAVE_CONSTANT_DIRECTIONAL_LIGHTS + 1,
                                       &colors[0].x);
    D3DDevice_SetVertexShaderConstant1(WAVE_CONSTANT_DIRECTIONAL_LIGHTS + 2,
                                       &places[1].x);
    D3DDevice_SetVertexShaderConstant1(WAVE_CONSTANT_DIRECTIONAL_LIGHTS + 3,
                                       &colors[1].x);
    D3DDevice_SetVertexShaderConstant1(WAVE_CONSTANT_DIRECTIONAL_LIGHTS + 4,
                                       &places[2].x);
    D3DDevice_SetVertexShaderConstant1(WAVE_CONSTANT_DIRECTIONAL_LIGHTS + 5,
                                       &colors[2].x);
    unsigned int color = D3D__RenderState[D3DRS_AMBIENT];
    ambient.x = ((color >> 16) & 0xff) * (1.0F / 255.0F);
    ambient.y = ((color >> 8) & 0xff) * (1.0F / 255.0F);
    ambient.z = (color & 0xff) * (1.0F / 255.0F);
    ambient.w = 1.0F;
    D3DDevice_SetVertexShaderConstant1(WAVE_CONSTANT_AMBIENT, &ambient.x);
    // the shader takes only two of these, so nothing reads the rest
    for (int i = WAVE_DIRECTIONAL_LIGHTS; i < WAVE_LIGHTS; i++) {
        if (device->lights[i].slot == LIGHT_NO_SLOT) {
            continue;
        }
        D3DLIGHT8 light = D3D__pDevice->lights[i].light;
        if (light.Type != D3DLIGHT_POINT) {
            continue;
        }
        colors[i].x = light.Diffuse.r;
        colors[i].y = light.Diffuse.g;
        colors[i].z = light.Diffuse.b;
        colors[i].w = light.Diffuse.a;
        places[i].x = light.Position.x;
        places[i].y = light.Position.y;
        places[i].z = light.Position.z;
        places[i].w = 1.0F;
        attenuations[i].x = light.Attenuation[0];
        attenuations[i].y = light.Attenuation[1];
        attenuations[i].z = light.Attenuation[2];
        attenuations[i].w = 0.0F;
    }
    D3DDevice_SetVertexShaderConstant1(WAVE_CONSTANT_POINT_LIGHTS,
                                       &places[3].x);
    D3DDevice_SetVertexShaderConstant1(WAVE_CONSTANT_POINT_LIGHTS + 1,
                                       &colors[3].x);
    D3DDevice_SetVertexShaderConstant1(WAVE_CONSTANT_POINT_LIGHTS + 2,
                                       &attenuations[3].x);
    D3DDevice_SetVertexShaderConstant1(WAVE_CONSTANT_POINT_LIGHTS + 3,
                                       &places[4].x);
    D3DDevice_SetVertexShaderConstant1(WAVE_CONSTANT_POINT_LIGHTS + 4,
                                       &colors[4].x);
    D3DDevice_SetVertexShaderConstant1(WAVE_CONSTANT_POINT_LIGHTS + 5,
                                       &attenuations[4].x);
}
