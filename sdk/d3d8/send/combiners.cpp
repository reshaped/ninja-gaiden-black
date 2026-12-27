// without a pixel shader, texture stage operations determine the register
// combiner setup

#include <d3d8types.h>
#include <string.h>
#include "d3d8/device.h"
#include "d3d8/pixel_shader.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/send.h"
#include "d3d8/state.h"

#define INPUTS_A_BYTE 0xff000000 // of a PS_COMBINERINPUTS word

// flags select the input byte for combiner_input. D3DTA_ALPHAREPLICATE and
// PS_INPUTMAPPING_EXPAND_NORMAL apply to that input. D3DTA_COMPLEMENT toggles
// the complement requested by argument
#define INPUT_A 0x30000
#define INPUT_B 0x20000
#define INPUT_C 0x10000
#define INPUT_D 0

// each pass in combiners_send handles colour or alpha for one stage
#define PASS_STAGE 0x3 // the stage's number
#define PASS_FIRST 0x10 // the first stage
#define PASS_ALPHA D3DTA_ALPHAREPLICATE // every input reads alpha
// byte offset from colour to alpha. no bits overlap the other pass flags
#define PASS_ALPHA_BYTES (2 * RUN_WORDS * sizeof(unsigned int))
#define PASS_LAST 0x80 // the stage's last pass

// pack argument into the selected byte. a missing texture sets every bit from
// that byte up. a specular input sets DEVICE_COMBINER_SPECULAR
unsigned int combiner_input(unsigned int flags, unsigned int pass,
                            unsigned int argument)
{
    int source;
    // @hack spelling: the cases depart from D3DTA_ order, and D3DTA_CURRENT
    // falls into D3DTA_DIFFUSE. a switch in D3DTA_ order could give each value
    // its own case
    switch (argument & D3DTA_SELECTMASK) {
    case D3DTA_TEXTURE:
        if (d3d_device.textures[pass & PASS_STAGE] == 0) {
            source = -1;
        } else {
            source = (pass & PASS_STAGE) + PS_REGISTER_T0;
        }
        break;
    case D3DTA_TFACTOR:
        source = PS_REGISTER_C0;
        break;
    case D3DTA_SPECULAR:
        source = PS_REGISTER_V1;
        d3d_device.flags |= DEVICE_COMBINER_SPECULAR;
        break;
    case D3DTA_TEMP:
        source = PS_REGISTER_R1;
        break;
    case D3DTA_CURRENT:
        if (!(pass & PASS_FIRST)) {
            source = PS_REGISTER_R0;
            break;
        }
    case D3DTA_DIFFUSE:
        source = PS_REGISTER_V0;
        break;
    default:
        __assume(0);
    }
    // map D3DTA_ALPHAREPLICATE to PS_CHANNEL_ALPHA and D3DTA_COMPLEMENT to
    // PS_INPUTMAPPING_UNSIGNED_INVERT. shift the result by 0, 8, 16 or 24 bits
    return ((((flags | pass | argument) >> 1) & PS_CHANNEL_ALPHA) |
            (((flags ^ argument) & D3DTA_COMPLEMENT) << 1) |
            (flags & PS_INPUTMAPPING_EXPAND_NORMAL) | source)
           << ((flags >> 13) & 0x78);
}

#define NV097_SET_COMBINER_COLOR_ICW 0xac0
#define NV097_SET_COMBINER_ALPHA_OCW 0xaa0
#define COMBINERS 8
#define NV097_SET_COMBINER_CONTROL 0x1e60 // takes the count in use

// four runs cover colour inputs, colour outputs, alpha inputs and alpha
// outputs. each run has one command followed by one word per combiner
#define RUN_WORDS (1 + COMBINERS)
#define RUNS_WORDS (4 * RUN_WORDS)

// pack the output registers for A * B, C * D and their sum with the
// PS_COMBINEROUTPUT_ flags. register 0 discards the result
#define PS_COMBINEROUTPUTS(ab, cd, sum, flags)                                 \
    ((flags) << 12 | (sum) << 8 | (ab) << 4 | (cd))
#define PS_COMBINEROUTPUT_BIAS 0x8
#define PS_COMBINEROUTPUT_SHIFTLEFT_1 0x10
#define PS_COMBINEROUTPUT_SHIFTLEFT_2 0x20
#define PS_COMBINEROUTPUT_AB_DOT_PRODUCT 0x2
#define PS_COMBINEROUTPUT_AB_BLUE_TO_ALPHA 0x80

unsigned int __stdcall combiners_send(D3DDevice *device, unsigned int dirty)
{
    if (device->pixel_shader) {
        return dirty;
    }
    unsigned int flags_before = device->flags;
    unsigned int cleared = flags_before & ~DEVICE_COMBINER_SPECULAR;
    device->flags = cleared & ~DEVICE_COMBINER_BUMP;
    unsigned int first = 0;
    if (D3D__RenderState[D3DRS_POINTSPRITEENABLE]) {
        first = POINT_SPRITE_STAGE;
    }
    unsigned int combiners[RUNS_WORDS];
    // @hack type: cursor reaches the unsigned int words through a byte pointer,
    // though an unsigned int pointer could reach them
    unsigned char *cursor = (unsigned char *)&combiners + 4;
    unsigned int stage = first;
    unsigned int pass = first | PASS_FIRST;
    unsigned int *states = D3D__TextureState[first];
    unsigned int op = states[D3DTSS_COLOROP];
    do {
        unsigned int arg0 = states[D3DTSS_COLORARG0];
        unsigned int arg1 = states[D3DTSS_COLORARG1];
        unsigned int arg2 = states[D3DTSS_COLORARG2];
        unsigned int result_outputs =
            states[D3DTSS_RESULTARG] == D3DTA_TEMP
                ? PS_COMBINEROUTPUTS(0, 0, PS_REGISTER_R1, 0)
                : PS_COMBINEROUTPUTS(0, 0, PS_REGISTER_R0, 0);
        for (;;) {
            unsigned int inputs;
            unsigned int outputs = result_outputs;
            // @hack spelling: the D3DTOP_MODULATE4X and bump operation cases
            // are out of D3DTOP_ order, which the switch could follow
            switch (op) {
            // the first stage passes diffuse through. disabling colour here
            // ends stage processing, so write both passes. disabling alpha at a
            // later stage produces no alpha output
            case D3DTOP_DISABLE:
                if (pass & PASS_FIRST) {
                    inputs = (pass & PASS_ALPHA
                                  ? PS_COMBINERINPUTS(PS_CHANNEL_ALPHA, 0, 0, 0)
                                  : 0) |
                             PS_COMBINERINPUTS(PS_REGISTER_V0, PS_REGISTER_ONE,
                                               0, 0);
                    if (!(pass & PASS_ALPHA)) {
                        ((unsigned int *)cursor)[0] = inputs;
                        ((unsigned int *)cursor)[RUN_WORDS] = outputs;
                        ((unsigned int *)cursor)[2 * RUN_WORDS] =
                            inputs |
                            PS_COMBINERINPUTS(PS_CHANNEL_ALPHA, 0, 0, 0);
                        ((unsigned int *)cursor)[3 * RUN_WORDS] = outputs;
                        cursor += 4;
                        stage++;
                        goto done;
                    }
                } else {
                    inputs = 0;
                    outputs = 0;
                }
                break;
            case D3DTOP_SELECTARG1:
                inputs = combiner_input(INPUT_A, pass, arg1) |
                         PS_COMBINERINPUTS(0, PS_REGISTER_ONE, 0, 0);
                break;
            case D3DTOP_SELECTARG2:
                inputs = combiner_input(INPUT_D, pass, arg2) |
                         PS_COMBINERINPUTS(0, 0, PS_REGISTER_ONE, 0);
                break;
            case D3DTOP_MODULATE4X: {
                outputs |=
                    PS_COMBINEROUTPUTS(0, 0, 0, PS_COMBINEROUTPUT_SHIFTLEFT_2);
                unsigned int partial = combiner_input(INPUT_A, pass, arg1);
                partial |= combiner_input(INPUT_B, pass, arg2);
                inputs = partial;
                break;
            }
            case D3DTOP_MODULATE2X:
                outputs |=
                    PS_COMBINEROUTPUTS(0, 0, 0, PS_COMBINEROUTPUT_SHIFTLEFT_1);
            case D3DTOP_MODULATE: {
                unsigned int partial = combiner_input(INPUT_A, pass, arg1);
                partial |= combiner_input(INPUT_B, pass, arg2);
                inputs = partial;
                break;
            }
            case D3DTOP_ADDSIGNED2X:
                outputs |= PS_COMBINEROUTPUTS(0, 0, 0,
                                              PS_COMBINEROUTPUT_SHIFTLEFT_1 |
                                                  PS_COMBINEROUTPUT_BIAS);
            case D3DTOP_ADDSIGNED:
                outputs |= PS_COMBINEROUTPUTS(0, 0, 0, PS_COMBINEROUTPUT_BIAS);
            case D3DTOP_ADD: {
                unsigned int partial =
                    combiner_input(INPUT_A, pass, arg1) |
                    PS_COMBINERINPUTS(0, PS_REGISTER_ONE, PS_REGISTER_ONE, 0);
                partial |= combiner_input(INPUT_D, pass, arg2);
                inputs = partial;
                break;
            }
            case D3DTOP_SUBTRACT: {
                unsigned int partial =
                    combiner_input(INPUT_A, pass, arg1) |
                    PS_COMBINERINPUTS(0, PS_REGISTER_ONE,
                                      PS_REGISTER_NEGATIVE_ONE, 0);
                partial |= combiner_input(INPUT_D, pass, arg2);
                inputs = partial;
                break;
            }
            case D3DTOP_ADDSMOOTH: {
                unsigned int partial =
                    combiner_input(INPUT_A, pass, arg1) |
                    PS_COMBINERINPUTS(0, PS_REGISTER_ONE, 0, 0);
                partial |=
                    combiner_input(INPUT_C | D3DTA_COMPLEMENT, pass, arg1);
                partial |= combiner_input(INPUT_D, pass, arg2);
                inputs = partial;
                break;
            }
            case D3DTOP_BLENDDIFFUSEALPHA:
            case D3DTOP_BLENDCURRENTALPHA:
            case D3DTOP_BLENDTEXTUREALPHA:
            case D3DTOP_BLENDFACTORALPHA: {
                // D3DTA_DIFFUSE, _CURRENT, _TEXTURE and _TFACTOR are 0 to 3,
                // in these operations' order
                unsigned int alpha_source = op - D3DTOP_BLENDDIFFUSEALPHA;
                unsigned int partial = combiner_input(INPUT_A, pass, arg1);
                partial |= combiner_input(INPUT_B | D3DTA_ALPHAREPLICATE, pass,
                                          alpha_source);
                partial |= combiner_input(INPUT_C | D3DTA_ALPHAREPLICATE |
                                              D3DTA_COMPLEMENT,
                                          pass, alpha_source);
                partial |= combiner_input(INPUT_D, pass, arg2);
                inputs = partial;
                break;
            }
            case D3DTOP_BLENDTEXTUREALPHAPM: {
                unsigned int partial =
                    combiner_input(INPUT_A, pass, arg1) |
                    PS_COMBINERINPUTS(0, PS_REGISTER_ONE, 0, 0);
                partial |= combiner_input(INPUT_C | D3DTA_ALPHAREPLICATE |
                                              D3DTA_COMPLEMENT,
                                          pass, D3DTA_TEXTURE);
                partial |= combiner_input(INPUT_D, pass, arg2);
                inputs = partial;
                break;
            }
            case D3DTOP_PREMODULATE: {
                // @hack spelling: each branch calls combiner_input for INPUT_A.
                // one call can precede the PASS_FIRST test
                unsigned int partial;
                if (pass & PASS_FIRST) {
                    partial = combiner_input(INPUT_A, pass, arg1);
                    partial |= combiner_input(INPUT_B, pass, D3DTA_TEXTURE);
                } else {
                    partial = combiner_input(INPUT_A, pass, arg1);
                    partial |= PS_COMBINERINPUTS(0, PS_REGISTER_ONE, 0, 0);
                }
                inputs = partial;
                break;
            }
            case D3DTOP_MODULATEALPHA_ADDCOLOR: {
                unsigned int partial =
                    combiner_input(INPUT_A, pass, arg1) |
                    PS_COMBINERINPUTS(0, PS_REGISTER_ONE, 0, 0);
                partial |=
                    combiner_input(INPUT_C | D3DTA_ALPHAREPLICATE, pass, arg1);
                partial |= combiner_input(INPUT_D, pass, arg2);
                inputs = partial;
                break;
            }
            case D3DTOP_MODULATECOLOR_ADDALPHA: {
                unsigned int partial = combiner_input(INPUT_A, pass, arg1);
                partial |= combiner_input(INPUT_B, pass, arg2);
                partial |=
                    combiner_input(INPUT_C | D3DTA_ALPHAREPLICATE, pass, arg1) |
                    PS_COMBINERINPUTS(0, 0, 0, PS_REGISTER_ONE);
                inputs = partial;
                break;
            }
            case D3DTOP_MODULATEINVALPHA_ADDCOLOR: {
                unsigned int partial =
                    combiner_input(INPUT_A, pass, arg1) |
                    PS_COMBINERINPUTS(0, PS_REGISTER_ONE, 0, 0);
                partial |= combiner_input(INPUT_C | D3DTA_ALPHAREPLICATE |
                                              D3DTA_COMPLEMENT,
                                          pass, arg1);
                partial |= combiner_input(INPUT_D, pass, arg2);
                inputs = partial;
                break;
            }
            case D3DTOP_MODULATEINVCOLOR_ADDALPHA: {
                unsigned int partial =
                    combiner_input(INPUT_A | D3DTA_COMPLEMENT, pass, arg1);
                partial |= combiner_input(INPUT_B, pass, arg2);
                partial |=
                    combiner_input(INPUT_C | D3DTA_ALPHAREPLICATE, pass, arg1) |
                    PS_COMBINERINPUTS(0, 0, 0, PS_REGISTER_ONE);
                inputs = partial;
                break;
            }
            // the stage passes its input on. the bump is in how the next
            // stage reads its texture
            case D3DTOP_BUMPENVMAP:
            case D3DTOP_BUMPENVMAPLUMINANCE:
                inputs = combiner_input(INPUT_A, pass, D3DTA_CURRENT) |
                         PS_COMBINERINPUTS(0, PS_REGISTER_ONE, 0, 0);
                device->flags |= DEVICE_COMBINER_BUMP;
                break;
            // the dot product goes to the A * B output instead of the sum. it
            // also supplies alpha, so skip the alpha pass
            case D3DTOP_DOTPRODUCT3: {
                unsigned int partial = combiner_input(
                    INPUT_A | PS_INPUTMAPPING_EXPAND_NORMAL, pass, arg1);
                partial |= combiner_input(
                    INPUT_B | PS_INPUTMAPPING_EXPAND_NORMAL, pass, arg2);
                inputs = partial;
                outputs =
                    result_outputs >> 4 |
                    PS_COMBINEROUTPUTS(0, 0, 0,
                                       PS_COMBINEROUTPUT_AB_DOT_PRODUCT |
                                           PS_COMBINEROUTPUT_AB_BLUE_TO_ALPHA);
                ((unsigned int *)cursor)[2 * RUN_WORDS] = 0;
                ((unsigned int *)cursor)[3 * RUN_WORDS] = 0;
                pass |= PASS_LAST;
                break;
            }
            case D3DTOP_MULTIPLYADD: {
                unsigned int partial =
                    combiner_input(INPUT_A, pass, arg0) |
                    PS_COMBINERINPUTS(0, PS_REGISTER_ONE, 0, 0);
                partial |= combiner_input(INPUT_C, pass, arg1);
                partial |= combiner_input(INPUT_D, pass, arg2);
                inputs = partial;
                break;
            }
            case D3DTOP_LERP: {
                unsigned int partial = combiner_input(INPUT_A, pass, arg0);
                partial |= combiner_input(INPUT_B, pass, arg1);
                partial |=
                    combiner_input(INPUT_C | D3DTA_COMPLEMENT, pass, arg0);
                partial |= combiner_input(INPUT_D, pass, arg2);
                inputs = partial;
                break;
            }
            default:
                __assume(0);
            }
            // a missing texture set all bits in input A. pass the stage input
            // through and keep the output registers, scale, bias and dot
            // product settings
            if ((inputs & INPUTS_A_BYTE) == INPUTS_A_BYTE) {
                // @hack spelling: cast ~pass to unsigned char to choose the
                // register. pass & PASS_FIRST can make the choice without a
                // complement
                unsigned int complement = (unsigned char)~pass;
                inputs = PS_COMBINERINPUTS(
                    complement & PASS_FIRST ? PS_REGISTER_R0 : PS_REGISTER_V0,
                    PS_REGISTER_ONE, 0, 0);
                // @hack redundant: the line before already gives what __assume
                // states. the __assume could go
                __assume(inputs <= (PS_COMBINERINPUTS(PS_REGISTER_R0,
                                                      PS_REGISTER_ONE, 0, 0)));
                inputs |= pass & PASS_ALPHA
                              ? PS_COMBINERINPUTS(PS_CHANNEL_ALPHA, 0, 0, 0)
                              : 0;
            }
            unsigned int offset = pass & PASS_ALPHA_BYTES;
            *(unsigned int *)(cursor + offset) = inputs;
            *(unsigned int *)(cursor + offset +
                              RUN_WORDS * sizeof(unsigned int)) = outputs;
            if (pass & PASS_LAST) {
                break;
            }
            // @hack spelling: alpha state reads sit on both sides of the pass
            // update. all of them could follow it
            arg1 = states[D3DTSS_ALPHAARG1];
            arg2 = states[D3DTSS_ALPHAARG2];
            pass |= PASS_LAST | PASS_ALPHA_BYTES | PASS_ALPHA;
            arg0 = states[D3DTSS_ALPHAARG0];
            op = states[D3DTSS_ALPHAOP];
        }
        cursor += 4;
        stage++;
        if (stage == D3DTSS_MAXSTAGES) {
            break;
        }
        states = D3D__TextureState[stage];
        op = states[D3DTSS_COLOROP];
        pass = stage;
    } while (op != D3DTOP_DISABLE);
done:
    unsigned int used = stage - first;
    unsigned int unused = COMBINERS - used;
    do {
        ((unsigned int *)cursor)[0] = 0;
        ((unsigned int *)cursor)[RUN_WORDS] = 0;
        ((unsigned int *)cursor)[2 * RUN_WORDS] = 0;
        ((unsigned int *)cursor)[3 * RUN_WORDS] = 0;
        cursor += 4;
    } while (--unused);
    combiners[0] = PUSH_COMMAND(NV097_SET_COMBINER_COLOR_ICW, COMBINERS);
    combiners[RUN_WORDS] =
        PUSH_COMMAND(NV097_SET_COMBINER_COLOR_OCW, COMBINERS);
    combiners[2 * RUN_WORDS] =
        PUSH_COMMAND(NV097_SET_COMBINER_ALPHA_ICW, COMBINERS);
    combiners[3 * RUN_WORDS] =
        PUSH_COMMAND(NV097_SET_COMBINER_ALPHA_OCW, COMBINERS);
    PushWord *put = push_begin(device);
    put[0] = PUSH_COMMAND(NV097_SET_COMBINER_CONTROL, 1);
    put[1] = used;
    memcpy((void *)(put + 2), combiners, sizeof(combiners));
    put += 2 + RUNS_WORDS;
    if (((device->flags ^ flags_before) & DEVICE_COMBINER_SPECULAR) &&
        !D3D__RenderState[D3DRS_SPECULARENABLE]) {
        put = command_write(put, PUSH_COMMAND(NV097_SET_SPECULAR_ENABLE, 1),
                            (device->flags & DEVICE_COMBINER_SPECULAR) != 0);
    }
    device->put = put;
    if ((device->flags | flags_before) & DEVICE_COMBINER_BUMP) {
        dirty |= DIRTY_STAGES | DIRTY_TEXTURE_MODES;
    }
    return dirty;
}

// @hack link: the linker drops this unused function. its presence makes the
// compiler process time_wait first among the mutually recursive functions. that
// order determines which function keeps its declared calling convention
extern "C" void __stdcall D3DDevice_BlockOnFence(unsigned long Fence)
{
    time_wait(Fence, 0);
}
