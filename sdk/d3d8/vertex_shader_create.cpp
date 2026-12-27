// vertex shader creation and the passthrough program for pretransformed
// vertices

#include <d3d8.h>
#include <string.h>
#include <xbox.h>
#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"

// the passthrough programs for a fog table, D3DRS_FOGTABLEMODE other than
// D3DFOG_NONE, and for none. passthrough_program_fog_affine serves a fog
// table under a projection whose last column is 0, 0, 0, 1,
// DEVICE_PLAIN_PROJECTION
unsigned int passthrough_program_fog[0x30] = {
#include "d3d8/vertex_shader_create/passthrough_program_fog.inc"
};

unsigned int passthrough_program_fog_affine[0x2c] = {
#include "d3d8/vertex_shader_create/passthrough_program_fog_affine.inc"
};

unsigned int passthrough_program[0x30] = {
#include "d3d8/vertex_shader_create/passthrough_program.inc"
};

// the bytes of the program's words one command loads at most
#define PROGRAM_COMMAND_BYTES (TRANSFORM_PROGRAM_WORDS * sizeof(PushWord))

// a program's first word holds its type in its low half and its length, in
// instructions, in its high half
long __stdcall D3DDevice_CreateVertexShader(const unsigned int *declaration,
                                            const unsigned int *function,
                                            VertexShaderHandle *handle,
                                            unsigned int usage)
{
    unsigned int type, length;
    if (function) {
        // @hack spelling: a cast to unsigned short pointer reads type and
        // length as halves of a word. a mask and a shift could split it
        type = ((const unsigned short *)function)[0];
        length = ((const unsigned short *)function)[1];
    }
    unsigned int program_bytes = 0;
    if (function) {
        unsigned int instruction_bytes =
            length * VERTEX_INSTRUCTION_WORDS * sizeof(unsigned int);
        // @bug arithmetic: a program of no instructions counts no command
        // word, but vertex_program_write writes one. size then falls a word
        // short, and the word 0 that ends the commands overwrites the last
        // word written
        program_bytes = instruction_bytes +
                        (instruction_bytes + PROGRAM_COMMAND_BYTES - 1) /
                            PROGRAM_COMMAND_BYTES * sizeof(PushWord);
    }
    unsigned int constant_bytes = 0;
    if (declaration) {
        constant_bytes =
            declaration_constants_write(declaration, 0) * sizeof(unsigned int);
    }
    unsigned int bytes = constant_bytes + program_bytes;
    VertexShader *shader = (VertexShader *)XMemAllocDefault(
        bytes + sizeof(VertexShader),
        D3D_ALLOC(0, 0, 4, XALLOC_MEMPROTECT_READWRITE));
    if (!shader) {
        return E_OUTOFMEMORY;
    }
    memset(shader, 0, sizeof(VertexShader));
    shader->references = 1;
    shader->flags = usage;
    for (int i = 0; i < VERTEX_INPUTS; i++) {
        shader->inputs[i].format = D3DVSDT_NONE;
    }
    if (declaration) {
        vertex_shader_read_declaration(shader, declaration, function == 0);
    }
    unsigned int words = 0;
    if (function) {
        shader->flags |= VERTEX_SHADER_PROGRAM;
        if (type != VERTEX_PROGRAM_PLAIN) {
            shader->flags |= VERTEX_SHADER_EXECUTION_MODE;
        }
        if (type == VERTEX_PROGRAM_STATE) {
            shader->flags |= VERTEX_SHADER_STATE;
        }
        shader->length = length;
        unsigned int *commands = shader->commands;
        words = vertex_program_write(commands, function + 1,
                                     length * VERTEX_INSTRUCTION_WORDS) -
                commands;
    }
    if (declaration) {
        declaration_constants_write(declaration, shader->commands + words);
    }
    unsigned int size = bytes / sizeof(unsigned int);
    shader->size = size;
    shader->commands[size] = 0;
    *handle = (VertexShaderHandle)shader | 1;
    return 0;
}

// the words of room for the commands around the program, more than they take
#define PASSTHROUGH_COMMAND_WORDS 30

// convert vertex pixel coordinates to hardware pixel coordinates
void passthrough_program_load(D3DDevice *device)
{
    if (!(device->vertex_shader->flags & VERTEX_SHADER_PRETRANSFORMED)) {
        return;
    }
    const unsigned int *program;
    unsigned int count;
    if (D3D__RenderState[D3DRS_FOGTABLEMODE] == D3DFOG_NONE) {
        program = passthrough_program;
        count = sizeof(passthrough_program) / sizeof(unsigned int);
    } else if (device->flags & DEVICE_PLAIN_PROJECTION) {
        // @hack spelling: this arm sets count ahead of program. the program
        // assignment could come first
        count = sizeof(passthrough_program_fog_affine) / sizeof(unsigned int);
        program = passthrough_program_fog_affine;
    } else {
        program = passthrough_program_fog;
        count = sizeof(passthrough_program_fog) / sizeof(unsigned int);
    }
    PushWord *put = push_begin_words(count + PASSTHROUGH_COMMAND_WORDS);
    put = command_write(put, PUSH_COMMAND(NV097_SET_TRANSFORM_CONSTANT_LOAD, 1),
                        0);
    put[0] =
        PUSH_COMMAND(NV097_SET_TRANSFORM_CONSTANT, 2 * VERTEX_CONSTANT_WORDS);
    // @hack type: the floats are stored through constants, a pointer to float
    // that is not volatile. their bits could be stored through put
    float *constants = (float *)(put + 1);
    // with depth from w, the vertex's w is scaled as depths are
    float w;
    if (D3D__RenderState[D3DRS_ZENABLE] == D3DZB_USEW) {
        w = device->scale_z * device->scale_w;
    } else {
        w = 1.0F;
    }
    constants[0] = device->scale_x;
    constants[1] = device->scale_y;
    constants[2] = device->scale_z;
    constants[3] = w;
    float half_pixel = 0.0F;
    if (half_pixel_is_on(device)) {
        half_pixel = 0.5F;
    }
    constants[4] = device->offset_x - half_pixel;
    constants[5] = device->offset_y - half_pixel;
    constants[6] = 0.0F;
    constants[7] = 0.0F;
    put = command_write(put + 1 + 2 * VERTEX_CONSTANT_WORDS,
                        PUSH_COMMAND(NV097_SET_TRANSFORM_PROGRAM_LOAD, 1), 0);
    device->put = vertex_program_write(put, program, count);
}
