// SetGraphicsChannel loads these defaults the first time a channel takes
// control of PGRAPH

#include "d3d8/gpu/gpu.h"
#include "d3d8/gpu/registers.h"
#include "d3d8/section.h"

// the bits of the floats 1, 2, 0.5 and -1
#define FLOAT_1_BITS 0x3f800000
#define FLOAT_2_BITS 0x40000000
#define FLOAT_HALF_BITS 0x3f000000
#define FLOAT_MINUS_1_BITS 0xbf800000

// transform constant indices, four words per constant
#define XFCTX_EYEP 0x38
#define XFCTX_FOG 0x39
#define XFCTX_CONS0 0x3c
#define XFCTX_CONS1 0x3d
#define XFCTX_CONS2 0x3e
#define XFCTX_CONS3 0x3f
// lighting constant indices, four words per constant
#define LTCTXA_EYED 0x10
#define LTCTXA_FR_AMB 0x11
#define LTCTXA_CM_COL 0x13
#define LTCTXA_ZERO 0x16
#define LTCTXA_FOGLIN 0x18
#define LTC1_R0 4 // the first of the eight lights' ranges, a word each

void gpu_graphics_context_init(Gpu *gpu)
{
    unsigned char *registers = gpu->registers;
    unsigned int instance = gpu->channel_instances[gpu->channel];
    instance_write(registers, instance, 0,
                   register_read(registers, PRAMIN + instance * INSTANCE_SIZE) |
                       1);
    // each word from 0xcf on takes its default in turn. the constants that
    // aren't 0 are written over their zeros at the end
    unsigned int word = 0xcf;
    instance_write(registers, instance, word++, 0xffff0000);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0xfff0000);
    instance_write(registers, instance, word++, 0xfff0000);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0x101);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0x111);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0x44400000);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0x30303);
    instance_write(registers, instance, word++, 0x30303);
    instance_write(registers, instance, word++, 0x30303);
    instance_write(registers, instance, word++, 0x30303);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0x80000);
    instance_write(registers, instance, word++, 0x80000);
    instance_write(registers, instance, word++, 0x80000);
    instance_write(registers, instance, word++, 0x80000);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0x1012000);
    instance_write(registers, instance, word++, 0x1012000);
    instance_write(registers, instance, word++, 0x1012000);
    instance_write(registers, instance, word++, 0x1012000);
    instance_write(registers, instance, word++, 0x105b8);
    instance_write(registers, instance, word++, 0x105b8);
    instance_write(registers, instance, word++, 0x105b8);
    instance_write(registers, instance, word++, 0x105b8);
    instance_write(registers, instance, word++, 0x80008);
    instance_write(registers, instance, word++, 0x80008);
    instance_write(registers, instance, word++, 0x80008);
    instance_write(registers, instance, word++, 0x80008);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    for (unsigned int i = 0; i < 8; i++) {
        instance_write(registers, instance, word++, 0x7ff0000);
    }
    for (unsigned int i = 0; i < 8; i++) {
        instance_write(registers, instance, word++, 0x7ff0000);
    }
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0x4b7fffff);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0x1);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0x4000);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0x1);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0x40000);
    instance_write(registers, instance, word++, 0x10000);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    for (unsigned int i = 0; i < 0x23; i++) {
        instance_write(registers, instance, word++, 0);
    }
    for (unsigned int i = 0; i < 0x1d; i++) {
        instance_write(registers, instance, word++, 0);
    }
    for (unsigned int i = 0; i < 0x1d; i++) {
        instance_write(registers, instance, word++, 0);
    }
    for (unsigned int i = 0; i < 0x1d; i++) {
        instance_write(registers, instance, word++, 0);
    }
    for (unsigned int i = 0; i < 0x2; i++) {
        instance_write(registers, instance, word++, 0);
    }
    for (unsigned int i = 0; i < 0x80; i++) {
        instance_write(registers, instance, word++, 0);
    }
    for (unsigned int i = 0; i < 0x80; i++) {
        instance_write(registers, instance, word++, 0);
    }
    for (unsigned int i = 0; i < 0x80; i++) {
        instance_write(registers, instance, word++, 0);
    }
    for (unsigned int i = 0; i < 0x80; i++) {
        instance_write(registers, instance, word++, 0);
    }
    for (unsigned int i = 0; i < 0xc0; i++) {
        instance_write(registers, instance, word++, 0);
    }
    for (unsigned int i = 0; i < 0x1e0; i++) {
        instance_write(registers, instance, word++, 0);
    }
    // the transform program's instructions
    for (unsigned int i = 0; i < 0x88; i++) {
        instance_write(registers, instance, word++, 0x10700ff9);
        instance_write(registers, instance, word++, 0x436086c);
        instance_write(registers, instance, word++, 0xc001b);
        instance_write(registers, instance, word++, 0);
    }
    unsigned int xfctx = word;
    for (unsigned int i = 0; i < 0x300; i++) {
        instance_write(registers, instance, word++, 0);
    }
    unsigned int ltctxa = word;
    for (unsigned int i = 0; i < 0x68; i++) {
        instance_write(registers, instance, word++, 0);
    }
    for (unsigned int i = 0; i < 0xd0; i++) {
        instance_write(registers, instance, word++, 0);
    }
    unsigned int ltc0 = word;
    for (unsigned int i = 0; i < 0x4; i++) {
        instance_write(registers, instance, word++, 0);
    }
    unsigned int ltc1 = word;
    for (unsigned int i = 0; i < 0x14; i++) {
        instance_write(registers, instance, word++, 0);
    }
    for (unsigned int i = 0; i < 0xf; i++) {
        instance_write(registers, instance, word++, 0);
    }
    for (unsigned int i = 0; i < 0xe; i++) {
        instance_write(registers, instance, word++, 0);
    }
    for (unsigned int i = 0; i < 0x44; i++) {
        instance_write(registers, instance, word++, 0);
    }
    for (unsigned int i = 0; i < 0x20; i++) {
        instance_write(registers, instance, word++, 0);
    }
    for (unsigned int i = 0; i < 0xf; i++) {
        instance_write(registers, instance, word++, 0);
    }
    instance_write(registers, instance, word++, 0);
    // @hack redundant: the zeros of these constants, which are 0 already
    word = xfctx + XFCTX_EYEP * 4;
    instance_write(registers, instance, word++, FLOAT_1_BITS);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    word = xfctx + XFCTX_CONS0 * 4;
    instance_write(registers, instance, word++, FLOAT_2_BITS);
    instance_write(registers, instance, word++, FLOAT_1_BITS);
    instance_write(registers, instance, word++, FLOAT_HALF_BITS);
    instance_write(registers, instance, word++, 0);
    word = xfctx + XFCTX_CONS1 * 4;
    instance_write(registers, instance, word++, FLOAT_2_BITS);
    instance_write(registers, instance, word++, FLOAT_1_BITS);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, FLOAT_MINUS_1_BITS);
    word = xfctx + XFCTX_CONS2 * 4;
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, FLOAT_MINUS_1_BITS);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    word = xfctx + XFCTX_FOG * 4;
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, FLOAT_1_BITS);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    word = xfctx + XFCTX_CONS3 * 4;
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    word = ltctxa + LTCTXA_ZERO * 4;
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    word = ltctxa + LTCTXA_EYED * 4;
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0xfe000);
    instance_write(registers, instance, word++, 0);
    word = ltctxa + LTCTXA_FR_AMB * 4;
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    word = ltctxa + LTCTXA_CM_COL * 4;
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    word = ltctxa + LTCTXA_FOGLIN * 4;
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0x3f8);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, word++, 0);
    instance_write(registers, instance, ltc0 + 1, 0x2fe000);
    instance_write(registers, instance, ltc1 + LTC1_R0, 0x1c527c);
    instance_write(registers, instance, ltc1 + LTC1_R0 + 1, 0x1c527c);
    instance_write(registers, instance, ltc1 + LTC1_R0 + 2, 0x1c527c);
    instance_write(registers, instance, ltc1 + LTC1_R0 + 3, 0x1c527c);
    instance_write(registers, instance, ltc1 + LTC1_R0 + 4, 0x1c527c);
    instance_write(registers, instance, ltc1 + LTC1_R0 + 5, 0x1c527c);
    instance_write(registers, instance, ltc1 + LTC1_R0 + 6, 0x1c527c);
    instance_write(registers, instance, ltc1 + LTC1_R0 + 7, 0x1c527c);
}
