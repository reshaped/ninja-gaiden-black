// Direct3D device, display modes and render state presets
#ifndef RENDER_GRAPHICS_H
#define RENDER_GRAPHICS_H
#include <d3d8types.h>

// wait one, two or three vertical blanks between frames
enum DisplayMode {
    DISPLAY_MODE_60,
    DISPLAY_MODE_30,
    DISPLAY_MODE_20,
    DISPLAY_MODE_IMMEDIATE, // each frame at once, with no wait
    // same intervals, but present late frames immediately
    DISPLAY_MODE_60_OR_IMMEDIATE,
    DISPLAY_MODE_30_OR_IMMEDIATE,
    DISPLAY_MODE_20_OR_IMMEDIATE,
    DISPLAY_MODES
};
// no pending display mode change
#define DISPLAY_MODE_NONE DISPLAY_MODES

// blend equations for BLEND_OP_ADD. alpha comes from the source
enum BlendModeIndex {
    BLEND_MODE_NONE, // the source alone
    BLEND_MODE_ALPHA, // source * alpha + destination * (1 - alpha)
    BLEND_MODE_ADD, // source + destination
    BLEND_MODE_ADD_CONSTANT, // source * blend colour + destination
    BLEND_MODE_ADD_ALPHA, // source * alpha + destination
    BLEND_MODE_PREMULTIPLIED, // source + destination * (1 - alpha)
    // source * (1 - destination) + destination * (1 - alpha)
    BLEND_MODE_INVERT,
    BLEND_MODES
};

// a stage multiplies the current colour and alpha by the texture or texture
// factor. 2X and 4X scale both results
enum CombinerIndex {
    COMBINER_TEXTURE,
    COMBINER_TEXTURE_2X,
    COMBINER_TEXTURE_4X,
    COMBINER_FACTOR,
    COMBINER_FACTOR_2X,
    COMBINER_FACTOR_4X,
    COMBINERS
};

enum BlendOpIndex {
    BLEND_OP_ADD,
    BLEND_OP_REVERSE_SUBTRACT, // destination minus source
    BLEND_OPS
};

// device creation and reset parameters
extern D3DPRESENT_PARAMETERS present_parameters;
#define ASPECT_WIDE (16.0F / 9.0F)
#define ASPECT_NARROW (4.0F / 3.0F)
inline float screen_aspect(void)
{
    return (present_parameters.Flags & D3DPRESENTFLAG_WIDESCREEN)
               ? ASPECT_WIDE
               : ASPECT_NARROW;
}
// map BlendOpIndex to D3DBLENDOP
extern unsigned int blend_ops[BLEND_OPS];
// pending mode, or DISPLAY_MODE_NONE
extern int display_mode_next;
// reset the device on the next frame_present
extern int device_reset_pending;
// recreate the device on the next frame_present
extern int device_remake_pending;
// resets to black after each clear
extern D3DCOLOR clear_color;
extern D3DGAMMARAMP gamma_ramp;
// last arguments to gamma_set
extern float gamma;
extern float gamma_contrast;
extern float gamma_brightness;
// initialized and bound by render_states_reset
extern D3DMATERIAL8 white_material;

// make a 720 by 480 device, show a cleared frame, and set the default states
void graphics_start(void);
// apply a pending mode change and wait for vertical blank if requested.
// swap buffers before resetting or recreating the device
void frame_present(int wait);
// set the game's default states. stage 0 multiplies its texture by the diffuse
// colour and keeps the diffuse alpha. no stage has a texture, and all filter
// linearly. the material is white_material. the vertices are D3DFVF_XYZ |
// D3DFVF_NORMAL | D3DFVF_TEX1
void render_states_reset(void);
// set only the default render states: opaque, lit and solid, with depth tested
// and written. fog, culling, the alpha test and the stencil test are off. the
// vertex blend and the point sprites stay as they are
void render_states_default(void);
// mode is a BlendModeIndex
void blend_mode_set(int mode);
// op is a BlendOpIndex
void blend_op_set(int op);
// combiner is a CombinerIndex
void texture_stage_combiner_set(int stage, int combiner);
// tinted draws switch this stage to COMBINER_FACTOR_2X and restore
// COMBINER_TEXTURE afterward
#define TINT_STAGE 1
// set clear_color from a FloatColor's floats
void clear_color_set(const float *color);
// apply the ramp at the next vertical blank. contrast -50 zeros the signal and
// 50 doubles it. brightness offsets each channel in steps of 1/256. gamma 1
// with zero contrast and brightness gives a linear ramp
void gamma_set(float gamma, float contrast, float brightness);
// rebuild the last ramp without applying it
void gamma_ramp_build(void);

#endif
