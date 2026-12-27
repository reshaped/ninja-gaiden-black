// simple render states go to the GPU immediately. deferred render states and
// texture stage states below D3DTSS_BUMPENVMAT00 set bits in D3D__DirtyFlags
// for the next draw
#ifndef D3D8_STATE_H
#define D3D8_STATE_H
#include <d3d8types.h>

#include "d3d8/math.h"
#include "d3d8/push_buffer.h"

struct D3DDevice;
struct PixelShader;

// D3D__DirtyFlags' bits, each a part of the state for the next draw to send
#define DIRTY_STAGES 0xf // a bit for each texture stage
// the vertex inputs' formats and addresses, for a draw from the streams
#define DIRTY_VERTEX_FORMAT 0x10
#define DIRTY_VERTEX_ADDRESSES 0x40
// for a draw from memory: the inputs' formats, and how a vertex is copied
#define DIRTY_VERTEX_LAYOUT 0x20
// what the draws send for themselves, not dirty_state_send
#define DIRTY_STREAMS                                                          \
    (DIRTY_VERTEX_FORMAT | DIRTY_VERTEX_LAYOUT | DIRTY_VERTEX_ADDRESSES)
#define DIRTY_POINTS 0x100
#define DIRTY_TRANSFORMS 0x200
#define DIRTY_TEXTURE_TRANSFORMS 0x400
#define DIRTY_COMBINERS 0x800
#define DIRTY_LIGHTING 0x1000
#define DIRTY_FOG 0x2000 // the fog and the final combiner
#define DIRTY_TEXTURE_MODES 0x4000
// every light's colours. alone it sends nothing, so mark DIRTY_LIGHTING too
#define DIRTY_LIGHT_COLORS 0x8000
#define DIRTY_LIGHT_SLOT 0x10000 // first of the consecutive light slot bits
#define DIRTY_LIGHT_SLOTS 0xff0000
// neither flag is ever set. DIRTY_INPUTS_HELD suppresses vertex inputs for
// stream draws. DIRTY_TRANSFORMS_HELD suppresses transforms for all draws. both
// paths still clear the corresponding dirty bits
#define DIRTY_INPUTS_HELD 0x40000000
#define DIRTY_TRANSFORMS_HELD 0x80000000

// each state's value as last set
extern unsigned int D3D__RenderState[D3DRS_MAX];
extern unsigned int D3D__TextureState[D3DTSS_MAXSTAGES][D3DTSS_MAX];
extern unsigned int D3D__DirtyFlags; // DIRTY_ bits
// each simple render state's command word
extern const unsigned int D3DSIMPLERENDERSTATEENCODE[D3DRS_SIMPLE_MAX];
// the DIRTY_ bits each deferred render state marks. the states from
// D3DRS_PATCHEDGESTYLE on mark none, and are only recorded
extern const unsigned int
    D3DDIRTYFROMRENDERSTATE[D3DRS_DEFERRED_MAX - D3DRS_SIMPLE_MAX];
// the DIRTY_ bits each stage state marks. below D3DTSS_COLOROP the setters mark
// the stage's own bit instead
extern const unsigned int D3DDIRTYFROMTEXTURESTATE[D3DTSS_BUMPENVMAT00];

// the stage a point sprite takes its texture from. while
// D3DRS_POINTSPRITEENABLE is set, the stages before it get no combiner
#define POINT_SPRITE_STAGE 3

typedef void(__stdcall *RenderStateSetter)(unsigned int value);
// by the state less D3DRS_DEFERRED_MAX
extern RenderStateSetter render_state_setters[D3DRS_MAX - D3DRS_DEFERRED_MAX];

// the setters of the render states from D3DRS_DEFERRED_MAX on. each records the
// value, and sends or marks all that depends on it
void __stdcall D3DDevice_SetRenderState_PSTextureModes(unsigned int value);
void __stdcall D3DDevice_SetRenderState_VertexBlend(unsigned int value);
void __stdcall D3DDevice_SetRenderState_FogColor(unsigned int value);
void __stdcall D3DDevice_SetRenderState_FillMode(unsigned int value);
void __stdcall D3DDevice_SetRenderState_BackFillMode(unsigned int value);
void __stdcall D3DDevice_SetRenderState_TwoSidedLighting(unsigned int value);
void __stdcall D3DDevice_SetRenderState_NormalizeNormals(unsigned int value);
void __stdcall D3DDevice_SetRenderState_ZEnable(unsigned int value);
void __stdcall D3DDevice_SetRenderState_StencilEnable(unsigned int value);
void __stdcall D3DDevice_SetRenderState_StencilFail(unsigned int value);
void __stdcall D3DDevice_SetRenderState_FrontFace(unsigned int value);
void __stdcall D3DDevice_SetRenderState_CullMode(unsigned int value);
void __stdcall D3DDevice_SetRenderState_TextureFactor(unsigned int value);
void __stdcall D3DDevice_SetRenderState_ZBias(unsigned int value);
void __stdcall D3DDevice_SetRenderState_LogicOp(unsigned int value);
void __stdcall D3DDevice_SetRenderState_EdgeAntiAlias(unsigned int value);
void __stdcall
D3DDevice_SetRenderState_MultiSampleAntiAlias(unsigned int value);
void __stdcall D3DDevice_SetRenderState_MultiSampleMask(unsigned int value);
void __stdcall D3DDevice_SetRenderState_MultiSampleMode(unsigned int value);
void __stdcall
D3DDevice_SetRenderState_MultiSampleRenderTargetMode(unsigned int value);
void __stdcall D3DDevice_SetRenderState_ShadowFunc(unsigned int value);
void __stdcall D3DDevice_SetRenderState_LineWidth(unsigned int value);
// encode NV097_SET_LINE_WIDTH. value holds the float bits of D3DRS_LINEWIDTH
// and scale is the device line_scale
inline unsigned int line_width_scaled(unsigned int value, float scale)
{
    unsigned int width =
        float_truncate(bits_float(value) * scale * LINE_WIDTH_SCALE + 0.5F);
    if (width > LINE_WIDTH_MAX) {
        width = LINE_WIDTH_MAX;
    }
    return width;
}
void __stdcall D3DDevice_SetRenderState_SampleAlpha(unsigned int value);
void __stdcall D3DDevice_SetRenderState_Dxt1NoiseEnable(unsigned int value);
void __stdcall D3DDevice_SetRenderState_YuvEnable(unsigned int value);
void __stdcall D3DDevice_SetRenderState_OcclusionCullEnable(unsigned int value);
void __stdcall D3DDevice_SetRenderState_StencilCullEnable(unsigned int value);
void __stdcall D3DDevice_SetRenderState_RopZCmpAlwaysRead(unsigned int value);
void __stdcall D3DDevice_SetRenderState_RopZRead(unsigned int value);
void __stdcall
D3DDevice_SetRenderState_DoNotCullUncompressed(unsigned int value);

// NV097_SET_OCCLUDE_ZSTENCIL_EN's bits
#define OCCLUDE_DEPTH 0x1
#define OCCLUDE_STENCIL 0x2

// return NV097_SET_OCCLUDE_ZSTENCIL_EN's word. the setters of the four states
// it reads each send it
inline unsigned int occlude_word()
{
    unsigned int word = 0;
    if (D3D__RenderState[D3DRS_STENCILCULLENABLE]) {
        word = OCCLUDE_STENCIL;
    }
    if (D3D__RenderState[D3DRS_OCCLUSIONCULLENABLE] &&
        (!D3D__RenderState[D3DRS_STENCILENABLE] ||
         D3D__RenderState[D3DRS_STENCILFAIL] == D3DSTENCILOP_KEEP)) {
        word |= OCCLUDE_DEPTH;
    }
    return word;
}

// send value with command, a simple render state's command word. the caller
// records it in D3D__RenderState
void __fastcall D3DDevice_SetRenderState_Simple(unsigned int command,
                                                unsigned int value);

// set any render state
inline void D3DDevice_SetRenderStateNotInline(int state, unsigned int value)
{
    if (state < D3DRS_SIMPLE_MAX) {
        D3DDevice_SetRenderState_Simple(D3DSIMPLERENDERSTATEENCODE[state],
                                        value);
        D3D__RenderState[state] = value;
    } else if (state < D3DRS_DEFERRED_MAX) {
        D3D__DirtyFlags |= D3DDIRTYFROMRENDERSTATE[state - D3DRS_SIMPLE_MAX];
        D3D__RenderState[state] = value;
    } else {
        render_state_setters[state - D3DRS_DEFERRED_MAX](value);
    }
}

// the same, written so that a constant state compiles to its own case alone
// @hack spelling: a chain of tests picks the setter, with D3DRS_CULLMODE ahead
// of D3DRS_FRONTFACE. a switch on state could pick it
// @hack link: inline in place of __forceinline would make
// render_state_set_cached call it out of line and would change the draws that
// take render_state_set_cached_inline
__forceinline void D3DDevice_SetRenderState(int state, unsigned int value)
{
    if (state < D3DRS_SIMPLE_MAX) {
        D3DDevice_SetRenderState_Simple(D3DSIMPLERENDERSTATEENCODE[state],
                                        value);
        D3D__RenderState[state] = value;
    } else if (state < D3DRS_DEFERRED_MAX) {
        D3D__DirtyFlags |= D3DDIRTYFROMRENDERSTATE[state - D3DRS_SIMPLE_MAX];
        D3D__RenderState[state] = value;
    } else if (state == D3DRS_PSTEXTUREMODES) {
        D3DDevice_SetRenderState_PSTextureModes(value);
    } else if (state == D3DRS_VERTEXBLEND) {
        D3DDevice_SetRenderState_VertexBlend(value);
    } else if (state == D3DRS_FOGCOLOR) {
        D3DDevice_SetRenderState_FogColor(value);
    } else if (state == D3DRS_FILLMODE) {
        D3DDevice_SetRenderState_FillMode(value);
    } else if (state == D3DRS_BACKFILLMODE) {
        D3DDevice_SetRenderState_BackFillMode(value);
    } else if (state == D3DRS_TWOSIDEDLIGHTING) {
        D3DDevice_SetRenderState_TwoSidedLighting(value);
    } else if (state == D3DRS_NORMALIZENORMALS) {
        D3DDevice_SetRenderState_NormalizeNormals(value);
    } else if (state == D3DRS_ZENABLE) {
        D3DDevice_SetRenderState_ZEnable(value);
    } else if (state == D3DRS_STENCILENABLE) {
        D3DDevice_SetRenderState_StencilEnable(value);
    } else if (state == D3DRS_STENCILFAIL) {
        D3DDevice_SetRenderState_StencilFail(value);
    } else if (state == D3DRS_CULLMODE) {
        D3DDevice_SetRenderState_CullMode(value);
    } else if (state == D3DRS_FRONTFACE) {
        D3DDevice_SetRenderState_FrontFace(value);
    } else if (state == D3DRS_TEXTUREFACTOR) {
        D3DDevice_SetRenderState_TextureFactor(value);
    } else if (state == D3DRS_ZBIAS) {
        D3DDevice_SetRenderState_ZBias(value);
    } else if (state == D3DRS_LOGICOP) {
        D3DDevice_SetRenderState_LogicOp(value);
    } else if (state == D3DRS_EDGEANTIALIAS) {
        D3DDevice_SetRenderState_EdgeAntiAlias(value);
    } else if (state == D3DRS_MULTISAMPLEANTIALIAS) {
        D3DDevice_SetRenderState_MultiSampleAntiAlias(value);
    } else if (state == D3DRS_MULTISAMPLEMASK) {
        D3DDevice_SetRenderState_MultiSampleMask(value);
    } else if (state == D3DRS_MULTISAMPLEMODE) {
        D3DDevice_SetRenderState_MultiSampleMode(value);
    } else if (state == D3DRS_MULTISAMPLERENDERTARGETMODE) {
        D3DDevice_SetRenderState_MultiSampleRenderTargetMode(value);
    } else if (state == D3DRS_SHADOWFUNC) {
        D3DDevice_SetRenderState_ShadowFunc(value);
    } else if (state == D3DRS_LINEWIDTH) {
        D3DDevice_SetRenderState_LineWidth(value);
    } else if (state == D3DRS_SAMPLEALPHA) {
        D3DDevice_SetRenderState_SampleAlpha(value);
    } else if (state == D3DRS_DXT1NOISEENABLE) {
        D3DDevice_SetRenderState_Dxt1NoiseEnable(value);
    } else if (state == D3DRS_YUVENABLE) {
        D3DDevice_SetRenderState_YuvEnable(value);
    } else if (state == D3DRS_OCCLUSIONCULLENABLE) {
        D3DDevice_SetRenderState_OcclusionCullEnable(value);
    } else if (state == D3DRS_STENCILCULLENABLE) {
        D3DDevice_SetRenderState_StencilCullEnable(value);
    } else if (state == D3DRS_ROPZCMPALWAYSREAD) {
        D3DDevice_SetRenderState_RopZCmpAlwaysRead(value);
    } else if (state == D3DRS_ROPZREAD) {
        D3DDevice_SetRenderState_RopZRead(value);
    } else if (state == D3DRS_DONOTCULLUNCOMPRESSED) {
        D3DDevice_SetRenderState_DoNotCullUncompressed(value);
    }
}

// states from D3DTSS_BUMPENVMAT00 on go straight to the chip. only hardware
// stages 1 to 3 accept bump environments. with a pixel shader, use the same
// stage number and only cache the environment for stage 0. without a shader,
// use the next stage and only cache the environment for stage 3
void __stdcall D3DDevice_SetTextureState_TexCoordIndex(unsigned int stage,
                                                       unsigned int value);
void __stdcall D3DDevice_SetTextureState_BumpEnv(unsigned int stage, int state,
                                                 unsigned int value);
void D3DDevice_SetTextureState_BorderColor(unsigned int stage,
                                           unsigned int value);
void D3DDevice_SetTextureState_ColorKeyColor(unsigned int stage,
                                             unsigned int value);
// set any state of a stage
void D3DDevice_SetTextureStageStateNotInline(unsigned int stage, int state,
                                             unsigned int value);

// a constant state compiles to just its setter. for bump operations,
// D3DDevice_SetTextureStageStateNotInline also marks DIRTY_STAGES and
// DIRTY_TEXTURE_MODES. this version leaves those bits to combiners_send, which
// sets them only without a pixel shader
// @hack spelling: three single-state tests come ahead of the bump environment
// range. the chain could follow state order
// @hack link: with inline in place of __forceinline,
// texture_stage_state_set_cached would call it out of line and the draws that
// take texture_stage_state_set_cached_inline would change
__forceinline void D3DDevice_SetTextureStageState(unsigned int stage, int state,
                                                  unsigned int value)
{
    if (state < D3DTSS_COLOROP) {
        D3D__DirtyFlags |= 1 << stage;
        D3D__TextureState[stage][state] = value;
    } else if (state < D3DTSS_BUMPENVMAT00) {
        D3D__DirtyFlags |= D3DDIRTYFROMTEXTURESTATE[state];
        D3D__TextureState[stage][state] = value;
    } else if (state == D3DTSS_TEXCOORDINDEX) {
        D3DDevice_SetTextureState_TexCoordIndex(stage, value);
    } else if (state == D3DTSS_BORDERCOLOR) {
        D3DDevice_SetTextureState_BorderColor(stage, value);
    } else if (state == D3DTSS_COLORKEYCOLOR) {
        D3DDevice_SetTextureState_ColorKeyColor(stage, value);
    } else if (state <= D3DTSS_BUMPENVLOFFSET) {
        D3DDevice_SetTextureState_BumpEnv(stage, state, value);
    }
}

// write three bump environments at put (21 words) and return the next free
// word. setting or clearing a pixel shader changes the stage assignments, so
// send the environments again
PushWord *bump_env_write(PushWord *put, D3DDevice *device);

typedef struct StateValue {
    int state;
    unsigned int value;
} StateValue;

// how many render states, and states of stage 0, Direct3D's own drawing sets
#define OWN_RENDER_STATES 20
#define OWN_STAGE_STATES 11

// number of render states copied from the start of a pixel shader definition
#define PIXEL_SHADER_STATES 57

// save the states used by internal draws. save texture_modes and shader_states
// only if a pixel shader is active
typedef struct SavedDrawState {
    struct PixelShader *pixel_shader;
    unsigned int vertex_shader_handle; // nothing reads it
    unsigned int stage_1_color_op;
    unsigned int texture_modes; // D3DRS_PSTEXTUREMODES
    // in the order of own_draw.cpp's tables
    unsigned int render_states[OWN_RENDER_STATES];
    unsigned int stage_states[OWN_STAGE_STATES];
    unsigned int shader_states[PIXEL_SHADER_STATES];
} SavedDrawState;

// keep in saved the states that own_states_set changes
void own_states_save(SavedDrawState *saved);
// set the states to draw stage 0's texture, with no pixel shader and with
// Direct3D's own vertex program
void own_states_set();
// restore the saved state, vertex program and viewport. pure devices skip the
// simple render states, pixel shader states and first two program instructions
void __stdcall own_states_restore(const SavedDrawState *saved);

#endif
