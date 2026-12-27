// shader definitions and shared vertex and pixel shader pairs
#ifndef RENDER_SHADER_H
#define RENDER_SHADER_H
#include <d3dx8math.h>

#include "render/pass_states.h"

struct ModelNode;
struct PixelShader;

#define SHADER_PAIRS 16

// the tokens that read count floats, or a D3DCOLOR, into a VERTEX_INPUT_
#define DECLARATION_FLOATS(input, count)                                       \
    (DECLARATION_TOKEN_STREAM_DATA | VERTEX_FORMAT_FLOATS(count) << 16 |       \
     (input))
#define DECLARATION_COLOR(input)                                               \
    (DECLARATION_TOKEN_STREAM_DATA | D3DVSDT_D3DCOLOR << 16 | (input))

// a D3DPIXELSHADERDEF's words. the PS_ names are the XDK's, and d3d8types.h has
// the registers they name

// PSCombinerCount flags. UNIQUE gives each stage its own constants. MUX_MSB
// selects the high bit of R0 alpha for the mux test
#define PS_COMBINERCOUNT(count, flags) ((flags) << 8 | (count))
#define PS_COMBINERCOUNT_MUX_MSB 0x1
#define PS_COMBINERCOUNT_UNIQUE_C0 0x10
#define PS_COMBINERCOUNT_UNIQUE_C1 0x100
// PSTextureModes: how each of the four stages looks up its texture
#define PS_TEXTUREMODES(t0, t1, t2, t3)                                        \
    ((t3) << 15 | (t2) << 10 | (t1) << 5 | (t0))
#define PS_TEXTUREMODES_NONE 0x0
#define PS_TEXTUREMODES_PROJECT2D 0x1
#define PS_TEXTUREMODES_BUMPENVMAP 0x6
#define PS_TEXTUREMODES_BUMPENVMAP_LUM 0x7
#define PS_TEXTUREMODES_DOT_ZW 0xa
#define PS_TEXTUREMODES_DOTPRODUCT 0x11
// PSInputTexture selects an earlier texture for each of stages 2 and 3
#define PS_INPUTTEXTURE(t2, t3) ((t3) << 20 | (t2) << 16)
// PSDotMapping: how stages 1 to 3 read the texture their dot products take
#define PS_DOTMAPPING(t1, t2, t3) ((t3) << 8 | (t2) << 4 | (t1))
#define PS_DOTMAPPING_ZERO_TO_ONE 0x0
#define PS_DOTMAPPING_HILO_1 0x4
// an input's register, channel and mapping
#define PS_REGISTER_C1 0x2
#define PS_CHANNEL_RGB 0x0
#define PS_INPUTMAPPING_SIGNED_IDENTITY 0xc0 // as it is, from -1 to 1
#define PS_INPUTMAPPING_SIGNED_NEGATE 0xe0
// PSRGBOutputs and PSAlphaOutputs: the registers that take A * B, C * D and
// their sum, then the PS_COMBINEROUTPUT_ flags
#define PS_COMBINEROUTPUTS(ab, cd, sum, flags)                                 \
    ((flags) << 12 | (sum) << 8 | (ab) << 4 | (cd))
#define PS_REGISTER_DISCARD 0x0
// make A * B a dot product
#define PS_COMBINEROUTPUT_AB_DOT_PRODUCT 0x2
// give the sum's register a mux of the two products
#define PS_COMBINEROUTPUT_AB_CD_MUX 0x4
// copy A * B's blue to its register's alpha. PSRGBOutputs alone takes this
#define PS_COMBINEROUTPUT_AB_BLUE_TO_ALPHA 0x80
// the final combiner's colour is A * B + (1 - A) * C + D, and its alpha is G

// clamp V1 + R0 to 1 in the final byte of PSFinalCombinerInputsEFG
#define PS_FINALCOMBINERSETTING_CLAMP_SUM 0x80
// PSC0Mapping or PSC1Mapping: the shader constant each combiner stage takes, in
// four bits a stage
#define NO_CONSTANT 0xf // for a stage that takes none
#define NO_CONSTANTS 0xffffffff // where no stage takes one
// PSFinalCombinerConstants: no constant in the final combiner, and each stage's
// texture mode fitted to its texture's format
#define NO_FINAL_CONSTANTS 0x1ff

// a pair is in use while references is above 0
struct ShaderPair {
    int references;
    const unsigned int *declaration;
    const unsigned int *function;
    VertexShaderHandle vertex_shader; // a handle, or 0
    const D3DPIXELSHADERDEF *pixel_definition;
    PixelShader *pixel_shader; // or null
};

struct ShaderBlock {
    // by Distortion's two_stages
    PixelShader *distortion_shaders[2];
    // depth_replace_shader_reset sets these, and nothing reads them
    D3DXVECTOR4 unk_8;
    D3DXVECTOR4 unk_18;
    D3DXVECTOR4 unk_28;
    D3DXVECTOR3 unk_38;
    D3DXVECTOR3 unk_44;
    D3DXVECTOR4 unk_50;
};
extern ShaderBlock shader_block;

// acquire a pair or reuse the pair keyed by these three addresses. the shader
// copies its inputs. reusing a stack address for different data can still
// return the old pair.
//
// return null if the pool is full. missing shader data or creation failure
// leaves that shader zero
ShaderPair *shader_pair_acquire(const unsigned int *declaration,
                                const unsigned int *function,
                                const D3DPIXELSHADERDEF *pixel_definition);
// release the pair's shaders on the last reference. return -1 for a null or
// unused pair, otherwise 0
int shader_pair_release(ShaderPair *pair);
// attach the shader pair to the node's state list at key. each part calls draw
// before binding the shaders. before and after bracket the parts. all callbacks
// are optional
//
// return -1 for a null pair, null node or exhausted pool, otherwise 0. failure
// can leave extra commands linked
int shader_pair_queue(ShaderPair *pair, ModelNode *node, int key,
                      StateCommandCall before, StateWord before_argument,
                      StateCommandMaterialCall draw, StateWord draw_argument,
                      StateCommandCall after, StateWord after_argument);

// make the depth-replacing pair, unless it is made, and set shader_block's
// vectors. nothing draws with the pair or reads the vectors
void depth_replace_shader_reset(void);

#endif
