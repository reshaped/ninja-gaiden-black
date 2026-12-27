// upload vertex programs and retain a copy on the device

#include <d3d8.h>
#include <string.h>
#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/vertex_shader.h"

// the method of a program's words, which takes up to
// TRANSFORM_PROGRAM_WORDS of them in one command
#define NV097_SET_TRANSFORM_PROGRAM 0xb00

float vertex_shader_constants[192][4];

// copy the program into device->program starting at instruction address. each
// one-word command sets the starting index in vertex_shader_constants for the
// next run of constants
void vertex_program_keep(VertexShader *shader, unsigned int address)
{
    D3DDevice *device = D3D__pDevice;
    unsigned int *words = shader->commands;
    unsigned int *program = device->program[address];
    float *constants;
    do {
        unsigned int command = *words++;
        unsigned int count = PUSH_COUNT(command);
        if (count == 1) {
            constants = vertex_shader_constants[*words];
        } else if (PUSH_METHOD(command) == NV097_SET_TRANSFORM_PROGRAM) {
            memcpy(program, words, count * sizeof(unsigned int));
            program += count;
        } else {
            memcpy(constants, words, count * sizeof(unsigned int));
            constants += count;
        }
        words += count;
    } while (*words);
}

PushWord *__stdcall vertex_program_write(PushWord *put,
                                         const unsigned int *words,
                                         unsigned int count)
{
    do {
        unsigned int n = count;
        if (n >= TRANSFORM_PROGRAM_WORDS) {
            n = TRANSFORM_PROGRAM_WORDS;
        }
        *put = PUSH_COMMAND(0, n) + NV097_SET_TRANSFORM_PROGRAM;
        memcpy((void *)(put + 1), words, n * sizeof(unsigned int));
        words += n;
        put += 1 + n;
        count -= n;
    } while (count);
    return put;
}

#ifndef NGB_ARM64
void __stdcall D3DDevice_LoadVertexShader(unsigned int handle,
                                          unsigned int address)
{
    D3DDevice *device = D3D__pDevice;
    VertexShader *shader = (VertexShader *)(handle - 1);
    if (!(device->flags & DEVICE_PURE)) {
        vertex_program_keep(shader, address);
    }
    unsigned int size = shader->size;
    PushWord *put = push_begin_words(size + 2);
    // @hack spelling: put[0] and put[1] get separate stores ahead of the memcpy
    // of the shader commands. one command_write call could write both words
    put[0] = PUSH_COMMAND(NV097_SET_TRANSFORM_PROGRAM_LOAD, 1);
    put[1] = address;
    memcpy((void *)(put + 2), shader->commands, size * sizeof(unsigned int));
    device->put = put + 2 + size;
}
#endif
