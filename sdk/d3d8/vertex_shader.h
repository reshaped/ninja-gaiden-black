// an odd handle is a vertex shader address plus one. an even handle encodes a
// flexible vertex format
#ifndef D3D8_VERTEX_SHADER_H
#define D3D8_VERTEX_SHADER_H
#include <d3d8types.h>

#include "d3d8/device.h"

// source of a hardware vertex input
typedef struct VertexInput {
    unsigned int stream;
    unsigned int offset; // in bytes, into the stream's vertex
    unsigned int format; // a D3DVSDT_
    unsigned char source; // a VERTEX_SOURCE_
    unsigned char source_input; // the input the tessellator works from
    unsigned short pad_e;
} VertexInput;

// a D3DVSDT_ type's low nibble is the kind of its values, and its high nibble
// their count. two types differ. D3DVSDT_NORMPACKED3's 1 is one word of three
// values, and D3DVSDT_FLOAT2H's 7 is three floats
#define VERTEX_FORMAT_FLOATS(count) ((count) << 4 | 2)
#define VERTEX_FORMAT_KIND(format) ((format) & 0xf)
#define VERTEX_FORMAT_COUNT(format) (((format) >> 4) & 0xf)

// the inputs the fixed pipeline reads
#define VERTEX_INPUT_POSITION 0
#define VERTEX_INPUT_WEIGHTS 1
#define VERTEX_INPUT_NORMAL 2
#define VERTEX_INPUT_DIFFUSE 3
#define VERTEX_INPUT_SPECULAR 4
#define VERTEX_INPUT_BACK_DIFFUSE 7
#define VERTEX_INPUT_BACK_SPECULAR 8
#define VERTEX_INPUT_TEXCOORD0 9 // first texture coordinate input

// a declaration is a list of tokens, each with its kind in the top 3 bits
#define DECLARATION_TOKEN_KIND 0xe0000000
#define DECLARATION_TOKEN_NOP 0x00000000
#define DECLARATION_TOKEN_STREAM 0x20000000
#define DECLARATION_TOKEN_STREAM_DATA 0x40000000
#define DECLARATION_TOKEN_TESSELLATOR 0x60000000
#define DECLARATION_TOKEN_CONSTANTS 0x80000000
#define DECLARATION_TOKEN_END 0xe0000000
#define DECLARATION_END 0xffffffff // the token after the last
// declaration token fields. a constants token precedes 0 to 15 constants,
// each occupying VERTEX_CONSTANT_WORDS words
#define DECLARATION_STREAM(token) ((token) & 0xf)
#define DECLARATION_TYPE(token) (((token) >> 16) & 0xff)
#define DECLARATION_INPUT(token) ((token) & 0x1f)
#define DECLARATION_SKIP_COUNT(token) (((token) >> 16) & 0xf)
#define DECLARATION_SOURCE_INPUT(token) (((token) >> 20) & 0xf)
#define DECLARATION_CONSTANT_COUNT(token) (((token) >> 25) & 0xf)
#define DECLARATION_CONSTANT_ADDRESS(token) ((token) & 0xff)

// a vertex input can come from a stream or the tessellator
#define VERTEX_SOURCE_STREAM 0
#define VERTEX_SOURCE_NORMAL 1
#define VERTEX_SOURCE_TEXCOORD 2

#define VERTEX_INPUTS 16

#define VERTEX_CONSTANT_WORDS 4
#define VERTEX_INSTRUCTION_WORDS 4

// the most words of a program one command loads
#define TRANSFORM_PROGRAM_WORDS 32

// a vertex shader, with the commands that load its program and constants
typedef struct VertexShader {
    unsigned int references;
    unsigned int flags; // VERTEX_SHADER_ bits
    unsigned int length; // its program's length in instructions
    unsigned int size; // the words of commands before the 0 that ends them
    // for a shader without a program, the coordinates in each texture
    // coordinate set, a byte a set from set 0
    unsigned int texcoord_counts;
    VertexInput inputs[VERTEX_INPUTS];
    unsigned int commands[1];
} VertexShader;

// VertexShader's flags
// its program's type isn't VERTEX_PROGRAM_PLAIN. the bit goes to the chip as
// NV097_SET_TRANSFORM_EXECUTION_MODE's second word
#define VERTEX_SHADER_EXECUTION_MODE 0x1
// its vertices are already transformed, D3DFVF_XYZRHW
#define VERTEX_SHADER_PRETRANSFORMED 0x2
#define VERTEX_SHADER_STATE 0x8 // its program is a VERTEX_PROGRAM_STATE
// it has a program, not the fixed pipeline
#define VERTEX_SHADER_PROGRAM 0x10
// the colours its vertices carry, or that D3DDevice_CreateVertexShader's usage
// adds. for a shader without a program, D3DDevice_SetVertexShader sets the
// others to their defaults
#define VERTEX_SHADER_DIFFUSE 0x400
#define VERTEX_SHADER_SPECULAR 0x800
#define VERTEX_SHADER_BACK_DIFFUSE 0x1000
#define VERTEX_SHADER_BACK_SPECULAR 0x2000

// the types of program, the low half of its first word
#define VERTEX_PROGRAM_PLAIN 0x2078
#define VERTEX_PROGRAM_STATE 0x7378

// for NV097_SET_TRANSFORM_EXECUTION_MODE
#define EXECUTION_MODE_FIXED 4
#define EXECUTION_MODE_PROGRAM 6

#define VERTEX_STREAMS 16

typedef struct VertexStream {
    unsigned int stride; // in bytes
    unsigned int offset; // added to the buffer's Data
    D3DResource *buffer; // holding a reference, or null
} VertexStream;

extern VertexStream vertex_streams[VERTEX_STREAMS];
// the shader made from the flexible vertex format last set
extern VertexShader fvf_vertex_shader;
// map hardware inputs to shader inputs. D3DTSS_TEXCOORDINDEX updates the first
// map for fixed function shaders. the second map is for shaders with programs
extern unsigned char vertex_input_maps[2 * VERTEX_INPUTS];
// vertex constants last set by the game or loaded with a program. pure devices
// omit constants loaded with a program. Direct3D keeps its own constants
// separately
extern float vertex_shader_constants[192][4];
extern unsigned char vertex_type_sizes[8]; // bytes, by VERTEX_FORMAT_KIND
// how many of that size a type takes, by VERTEX_FORMAT_COUNT
extern unsigned char vertex_type_counts[8];

// build shader from the flexible vertex format fvf for stream 0. all input
// streams and sources, plus the position offset, must start at zero
void vertex_shader_from_fvf(VertexShader *shader, unsigned int fvf);
// read shader inputs from declaration, leaving omitted inputs unchanged. if
// fixed is nonzero (no program), OR the coordinate counts into
// shader->texcoord_counts and the colour bits into shader->flags
void __stdcall vertex_shader_read_declaration(VertexShader *shader,
                                              const unsigned int *declaration,
                                              int fixed);
// write commands at put to load the declared constants and return the word
// count. a null put only counts words. if two tokens start at consecutive
// indices, the second loads at the wrong index unless the first held exactly
// one constant
unsigned int __stdcall
declaration_constants_write(const unsigned int *declaration, unsigned int *put);
// write commands at put to load count program words and return the next free
// word. a zero count still emits one command word with no program data
PushWord *__stdcall vertex_program_write(PushWord *put,
                                         const unsigned int *words,
                                         unsigned int count);
// load the passthrough program only for VERTEX_SHADER_PRETRANSFORMED. overwrite
// hardware instructions from index 0 and constants 0 and 1. the device keeps
// its saved copies unchanged
void passthrough_program_load(D3DDevice *device);

#endif
