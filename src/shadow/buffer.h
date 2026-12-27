// receivers project two depth textures onto their meshes. the caster buffer
// uses the projector's list. the focus buffer follows the player and attached
// units. during cutscenes it follows the first CHAR_R_RYU instead, if present
#ifndef SHADOW_BUFFER_H
#define SHADOW_BUFFER_H

#include <d3d8types.h>

#include "math/matrix.h"
#include "math/vector.h"
#include "shadow/projector.h"

struct ModelNode;
struct PixelShader;
struct Unit;

// each buffer's index in the tables of shadow/light.h and shadow/receiver.h
#define SHADOW_BUFFER_FOCUS 0
#define SHADOW_BUFFER_CASTER 1
#define SHADOW_BUFFERS 2

#define SHADOW_CASTERS 86 // the most that shadow_casters_add keeps

// view and projection from the light
struct ShadowView {
    Matrix view;
    Matrix projection;
    char unk_80[0xd0];
    float fov; // across and up alike, in radians
    // the near and far planes, by depth along the line of sight
    float view_near;
    float view_far;
};

// depth range from the near plane. receivers beyond it get no shadow
#define CASTER_VIEW_DEPTH 40.0F
#define FOCUS_VIEW_DEPTH 4.0F
extern ShadowView caster_view;
extern ShadowView focus_view;

// whether the caster buffer's receivers are drawn
extern int shadow_casters_on;
// the focus unit's index, found again each step
extern unsigned char focus_unit;
// focus_shadow_begin clears this flag. setting it later would skip the
// remaining focus draw and its receivers. no caller does
extern int focus_shadow_off;
// reuse the previous focus view for one draw. focus_shadow_end clears the flag
extern int focus_view_kept;
// the world direction from each view's target to its eye, not normalised
extern Vector caster_light_direction;
extern Vector focus_light_direction;
// each view's roll about its line of sight, in degrees
extern float caster_view_roll;
extern float focus_view_roll;

// each depth texture has a colour target with no backing memory. disable colour
// writes for these draws
extern D3DTexture *caster_shadow_texture;
extern D3DTexture *focus_shadow_texture;
extern D3DSurface *caster_color_target;
extern D3DSurface *focus_color_target;
extern D3DSurface focus_color_surface; // what focus_color_target points at

// the receivers' vertex shaders, by the vertex format each draws
#define RECEIVER_SHADER_NORMAL 0
#define RECEIVER_SHADER_NORMAL_DIFFUSE 1
#define RECEIVER_SHADER_DIFFUSE 2 // any textured format without normals
#define RECEIVER_SHADER_UNTEXTURED 3 // loaded, but no receiver takes it
#define RECEIVER_SHADER_BLEND_1 4 // one weight and two world matrices
#define RECEIVER_SHADER_BLEND_2 5 // two weights and three world matrices
#define RECEIVER_SHADERS 6
// each shader's handle, and its address in vertex program memory
extern VertexShaderHandle shadow_vertex_shaders[RECEIVER_SHADERS];
extern unsigned int shadow_program_slots[RECEIVER_SHADERS];
// the receiver shader adds LIT to the base level for lit pixels and the texel
// scaled by SHADED for shadowed pixels
extern struct PixelShader *shadow_pixel_shader;
#define RECEIVER_PIXEL_LEVEL 1
#define RECEIVER_PIXEL_SHADED 2
#define RECEIVER_PIXEL_LIT 3

// clear it to hold the focus buffer's receivers back for one frame.
// shadow_receivers_queue sets it again
extern int focus_receivers_enabled;
// shadow brightness in RGB, with 1 fully lit. the caster buffer uses
// caster_pixel_level. the focus buffer fades from focus_pixel_floor to 1 as
// shadow_fade_level rises
extern float caster_pixel_level[4];
extern float focus_pixel_floor;
// reset value for caster_pixel_level and focus_pixel_floor
#define SHADOW_PIXEL_LEVEL_RESET 0.95F
// how far the focus buffer's shadow has faded away. at 0 it is at its darkest,
// and at 1 it is gone
extern float shadow_fade_level;
// minimum fade rises from 0 at load -5 to 0.8 at -1. nonnegative loads keep the
// last value written, even after a jump from a lower level
extern float shadow_fade_floor;
// slow frames raise the load level up to 10. fast frames lower it to -5.
// cutscenes hold it at -5. negative levels draw focus receivers and positive
// levels enable player shadow volumes
extern int shadow_load_level;
// set it to make shadow_load_level 10 on the next step
extern int shadow_load_force;

// create missing resources and clear rules, boxes and receivers. bind the
// normal render target and depth buffer first so each pass can restore them.
// each call leaks a reference to both
void shadow_resources_create(void);
// step the shadows' light, fade, load level and focus unit. call it each step,
// before pieces_run (stage/piece.h)
void shadow_step(void);

// set shadow_casters_on. turning it on empties the list of casters
void shadow_casters_enable(int on);
void shadow_casters_clear(void);
// a null model terminates the list. each caster requires a node and matrix.
// entries past SHADOW_CASTERS are dropped. a full list lacks a terminator, so
// shadow_casters_update and caster_shadow_draw read past the end
void shadow_casters_add(ShadowCaster *list);
// update caster spheres from their node transforms. stop at the first missing
// node or matrix
void shadow_casters_update(void);
// aim from shadow_eye at shadow_target unless the list is empty.
// near-horizontal light can miss casters to the sides. list larger spheres
// first to avoid clipping an enclosing sphere at the near plane
void caster_view_set(void);
// draw through caster_view on the final step of a frame. skip empty lists
void caster_shadow_draw(void);

// on the final step, bracket part draws with focus_shadow_begin and
// focus_shadow_end. both skip a hidden focus unit, leaving visible attachments
// to draw into the device render target

// begin the focus buffer, its view aimed at the parts last drawn into it
void focus_shadow_begin(void);
void focus_shadow_end(void);
// node->matrix must be valid. draw visible shadow casters on the focus unit or
// attached to it
void focus_shadow_part_draw(struct Unit *unit, struct ModelNode *node);

// conservative visibility test. transform the centre but keep sphere->w as the
// radius even when the matrix scales
int shadow_view_has_sphere(const Matrix *matrix, ShadowView *view,
                           const Vector *sphere);

#endif
