#include <d3d8.h>
#include <d3d8types.h>
#include <math.h>
#include "lighting/node_light.h"
#include "math/angle.h"
#include "math/float_word.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "render/state_cache.h"

// a vertex of the format D3DFVF_XYZ | D3DFVF_DIFFUSE
struct ColorVertex {
    float x;
    float y;
    float z;
    D3DCOLOR color;
};

// copy an unchecked light index with black ambient. leave alpha components
// untouched
void game_light_get(int index, D3DLIGHT8 *to);

// the D3DLIGHTTYPE for each NodeLightKind
unsigned int node_light_types[NODE_LIGHT_SPOT + 1] = {
#include "lighting/lights/node_light_types.inc"
};

// the corners of the volume the device clips to, a white vertex each
ColorVertex unread_clip_vertices[8] = {
#include "lighting/lights/unread_clip_vertices.inc"
};

GameLight game_lights[GAME_LIGHTS];

D3DCOLOR game_light_ambient;

void game_lights_apply(void)
{
    world_set_cached(&matrix_base);
    for (int i = 0; i < GAME_LIGHTS; i++) {
        if (game_lights[i].on) {
            D3DLIGHT8 light;
            game_light_get(i, &light);
            if (light.Type) {
                D3DDevice_SetLight(i, &light);
                D3DDevice_LightEnable(i, 1);
                continue;
            }
        }
        D3DDevice_LightEnable(i, 0);
    }
    render_state_set_cached_inline(D3DRS_AMBIENT, game_light_ambient);
}

// fraction of each colour channel used for the specular highlight
#define SPECULAR_SHARE 0.3F

void game_light_set(int index, const NodeLight *node_light)
{
    if (index < 0 || index >= GAME_LIGHTS) {
        return;
    }
    if (index == 0) {
        unsigned char ambient_red = FLOAT_WORD(node_light->ambient[0] * 255.0F);
        unsigned char ambient_green =
            FLOAT_WORD(node_light->ambient[1] * 255.0F);
        unsigned char ambient_blue =
            FLOAT_WORD(node_light->ambient[2] * 255.0F);
        game_light_ambient =
            D3DCOLOR_ARGB(0xff, ambient_red, ambient_green, ambient_blue);
    }
    switch (node_light->kind) {
    case NODE_LIGHT_OFF:
        game_lights[index].light.Type = 0;
        game_lights[index].on = 0;
        return;
    case NODE_LIGHT_DIRECTIONAL:
        game_lights[index].on = 1;
        game_lights[index].light.Type =
            node_light_types[NODE_LIGHT_DIRECTIONAL];
        break;
    case NODE_LIGHT_POINT:
        game_lights[index].on = 1;
        game_lights[index].light.Type = node_light_types[NODE_LIGHT_POINT];
        break;
    case NODE_LIGHT_SPOT:
        game_lights[index].on = 1;
        game_lights[index].light.Type = node_light_types[NODE_LIGHT_SPOT];
        game_lights[index].light.Falloff = 1.0F;
        game_lights[index].light.Theta = node_light->theta;
        game_lights[index].light.Phi = node_light->phi;
        break;
    }
    game_lights[index].unk_68[0] = 0.3F;
    game_lights[index].unk_68[1] = 0.3F;
    game_lights[index].unk_68[2] = 0.3F;
    float blue = node_light->color[2];
    float green = node_light->color[1];
    float red = node_light->color[0];
    game_lights[index].light.Diffuse.r = red;
    game_lights[index].light.Diffuse.g = green;
    game_lights[index].light.Diffuse.b = blue;
    game_lights[index].light.Specular.r = red * SPECULAR_SHARE;
    game_lights[index].light.Specular.g = green * SPECULAR_SHARE;
    game_lights[index].light.Specular.b = blue * SPECULAR_SHARE;
    // level_radians is the angle of the way the light shines, 0 along +z and
    // growing toward +x
    float level_radians = angle_radians(node_light->turn - ANGLE_HALF_TURN);
    float tilt_radians = angle_radians(node_light->tilt);
    float cos_tilt = cos(tilt_radians);
    Vector direction;
    direction.x = sin(level_radians) * cos_tilt;
    direction.y = -sin(tilt_radians);
    direction.z = cos(level_radians) * cos_tilt;
    floats3_copy(&game_lights[index].light.Direction.x, &direction.x);
    floats3_copy(&game_lights[index].light.Position.x, node_light->position);
    game_lights[index].light.Range = node_light->range;
    float linear = node_light->attenuation.linear;
    float quadratic = node_light->attenuation.quadratic;
    game_lights[index].light.Attenuation[0] = node_light->attenuation.constant;
    game_lights[index].light.Attenuation[1] = linear;
    game_lights[index].light.Attenuation[2] = quadratic;
}

void game_light_get(int index, D3DLIGHT8 *to)
{
    to->Type = game_lights[index].light.Type;
    to->Diffuse.r = game_lights[index].light.Diffuse.r;
    to->Diffuse.g = game_lights[index].light.Diffuse.g;
    to->Diffuse.b = game_lights[index].light.Diffuse.b;
    to->Specular.r = game_lights[index].light.Specular.r;
    to->Specular.g = game_lights[index].light.Specular.g;
    to->Specular.b = game_lights[index].light.Specular.b;
    to->Ambient.r = 0.0F;
    to->Ambient.g = 0.0F;
    to->Ambient.b = 0.0F;
    to->Position.x = game_lights[index].light.Position.x;
    to->Position.y = game_lights[index].light.Position.y;
    to->Position.z = game_lights[index].light.Position.z;
    to->Direction.x = game_lights[index].light.Direction.x;
    to->Direction.y = game_lights[index].light.Direction.y;
    to->Direction.z = game_lights[index].light.Direction.z;
    to->Range = game_lights[index].light.Range;
    to->Falloff = game_lights[index].light.Falloff;
    to->Attenuation[0] = game_lights[index].light.Attenuation[0];
    to->Attenuation[1] = game_lights[index].light.Attenuation[1];
    to->Attenuation[2] = game_lights[index].light.Attenuation[2];
    to->Theta = game_lights[index].light.Theta;
    to->Phi = game_lights[index].light.Phi;
}
