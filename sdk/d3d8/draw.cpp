// Xbox Direct3D draw commands for user memory, vertex streams and indexed
// streams

#include <d3d8.h>
#include <d3d8types.h>
#include <mmintrin.h>
#include <xbox.h>
#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/send.h"

// send every word to the same method. normally the method address advances four
// bytes per word
#define PUSH_NON_INCREASING 0x40000000
#define PUSH_COMMAND_NON_INCREASING(method, count)                             \
    (PUSH_COMMAND(0, count) + (PUSH_NON_INCREASING | (method)))

#define NV097_ARRAY_ELEMENT16 0x1800 // indices, two to a word
#define NV097_ARRAY_ELEMENT32 0x1808 // an index
#define NV097_DRAW_ARRAYS 0x1810 // runs of the streams' vertices
#define NV097_INLINE_ARRAY 0x1818 // the words of whole vertices

static inline void non_increasing_word_write(PushWord *at, unsigned int method,
                                             unsigned int count)
{
    at[0] = PUSH_COMMAND_NON_INCREASING(method, count);
}

static inline PushWord *vertex_batch_begin(unsigned int words)
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = device->put;
    unsigned int count = words + 3;
    if (put + count <
        device->limit + (PUSH_MARGIN - sizeof(PushWord)) / sizeof(PushWord)) {
        return put;
    }
    unsigned int wanted = push_buffer_kick_off_size;
    unsigned int needed = push_buffer_kick_off_size / 2;
    unsigned int bytes = count * 4 + PUSH_MARGIN;
    if (bytes > needed) {
        needed = bytes;
    }
    if (bytes > wanted) {
        wanted = bytes;
    }
    return push_make_space(needed, wanted);
}

// emit any fence deferred while writing the draw
static inline void fence_hold_end(D3DDevice *device)
{
    unsigned int flags = device->flags;
    device->flags = flags & ~(DEVICE_FENCE_HELD | DEVICE_FENCE_OWED);
    if (flags & DEVICE_FENCE_OWED) {
        fence_insert(FENCE_RING);
    }
}

D3DResource *__stdcall D3DDevice_CreateVertexBuffer2(unsigned int size)
{
    D3DResource *buffer = (D3DResource *)XMemAllocDefault(
        sizeof(D3DResource), D3D_ALLOC(0, 1, 4, XALLOC_MEMPROTECT_READWRITE));
    if (!buffer) {
        return 0;
    }
    void *data = XMemAllocDefault(
        size, D3D_ALLOC(1, 0, 2, XALLOC_MEMPROTECT_WRITECOMBINE));
    if (!data) {
        XMemFreeDefault(buffer,
                        D3D_ALLOC(0, 0, 4, XALLOC_MEMPROTECT_READWRITE));
        return 0;
    }
    buffer->Data = (unsigned int)data & PHYSICAL_MASK;
    buffer->Common = D3DCOMMON_D3DCREATED | D3DCOMMON_TYPE_VERTEXBUFFER | 1;
    return buffer;
}

// @asm opcode: nop, two in the loop of blocks
void __stdcall words_copy_streaming(void *to, const void *from, int count)
{
    // clang-format off
    __asm {
        mov esi, from
        mov edi, to
        mov edx, count
        mov ecx, edi
        neg ecx
        and ecx, 0x1f
        shr ecx, 2
        cmp edx, ecx
        jg head
        mov ecx, edx
        jmp tail
    head:
        sub edx, ecx
        rep movsd
        mov ecx, edx
        jmp next
        align 16
    block:
        prefetchnta [esi + 0x40]
        prefetchnta [esi + 0x60]
        movq mm0, [esi]
        movq mm1, [esi + 8]
        movq mm2, [esi + 0x10]
        movq mm3, [esi + 0x18]
        movq mm4, [esi + 0x20]
        movq mm5, [esi + 0x28]
        movq mm6, [esi + 0x30]
        movq mm7, [esi + 0x38]
        movntq [edi], mm0
        movntq [edi + 8], mm1
        movntq [edi + 0x10], mm2
        movntq [edi + 0x18], mm3
        movntq [edi + 0x20], mm4
        movntq [edi + 0x28], mm5
        movntq [edi + 0x30], mm6
        movntq [edi + 0x38], mm7
        nop
        nop
        add esi, 0x40
        add edi, 0x40
    next:
        sub ecx, 0x10
        jge block
        add ecx, 0x10
    tail:
        rep movsd
        emms
    }
    // clang-format on
}

// maximum payload in words
#define PUSH_COUNT_MOST 0x7ff
// even at four words per vertex input, this many vertices fit in one command
#define BATCH_ANY_SIZE 16
// minimum length for streaming copies, in words
#define STREAMED_WORDS_LEAST 0x80

void __stdcall D3DDevice_DrawVerticesUP(unsigned int type, unsigned int count,
                                        const void *data, unsigned int stride)
{
    D3DDevice *device = D3D__pDevice;
    memory_draw_prepare(device);
    PushWord *put = push_begin(device);
    put[0] = PUSH_COMMAND(NV097_SET_BEGIN_END, 1);
    put[1] = type;
    device->put = put + 2;
    VertexCopy *copies = device->copies;
    const char *source = (const char *)data + device->vertex_start;
    int skip = device->last_skip + stride;
    device->flags |= DEVICE_FENCE_HELD;
    unsigned int copy_count = device->copy_count;
    copies[copy_count - 1].skip = skip;
    unsigned int batch;
    if (count <= BATCH_ANY_SIZE) {
        batch = BATCH_ANY_SIZE;
    } else {
        batch = PUSH_COUNT_MOST / device->vertex_words;
    }
    for (;;) {
        unsigned int n = batch < count ? batch : count;
        unsigned int words = device->vertex_words * n;
        count -= n;
        put = vertex_batch_begin(words);
        PushWord *to = put + 1;
        put[0] = PUSH_COMMAND_NON_INCREASING(NV097_INLINE_ARRAY, words);
        // stream contiguous vertices in one copy
        if (words >= STREAMED_WORDS_LEAST && copy_count == 1 && skip == 0) {
            words_copy_streaming((void *)to, source, words);
            source += words * 4;
            to += words;
        } else {
            // @asm operand: n, source, to, copies and copy_count are loaded
            // from the stack into edx, esi, edi, ebx and eax
            // clang-format off
            __asm {
                mov edx, n
                mov esi, source
                mov edi, to
            vertex:
                mov ebx, copies
                mov eax, copy_count
            copy:
                mov ecx, [ebx]
                rep movsd
                add esi, [ebx + 4]
                add ebx, 8
                dec eax
                jnz copy
                dec edx
                jnz vertex
                mov to, edi
                mov source, esi
            }
            // clang-format on
        }
        if (!count) {
            put = to;
            break;
        }
        device->put = to;
    }
    put[0] = PUSH_COMMAND(NV097_SET_BEGIN_END, 1);
    put[1] = NV097_SET_BEGIN_END_OP_END;
    device->put = put + 2;
    fence_hold_end(device);
}

// NV097_DRAW_ARRAYS packs the first vertex index into the low 24 bits and the
// vertex count minus one into the high byte
#define DRAW_ARRAYS_RUN 0x100
#define DRAW_ARRAYS_COUNT_SHIFT 24

void __stdcall D3DDevice_DrawVertices(unsigned int type, unsigned int start,
                                      unsigned int count)
{
    D3DDevice *device = D3D__pDevice;
    stream_draw_prepare(device, 0);
    unsigned int runs = (count - 1) / DRAW_ARRAYS_RUN + 1;
    // room for the begin, the command and its runs, and the end
    PushWord *put = push_begin_words(2 + 1 + runs + 2);
    command_write(put, PUSH_COMMAND(NV097_SET_BEGIN_END, 1), type);
    non_increasing_word_write(put + 2, NV097_DRAW_ARRAYS, runs);
    while (count > DRAW_ARRAYS_RUN) {
        put[3] = (DRAW_ARRAYS_RUN - 1) << DRAW_ARRAYS_COUNT_SHIFT | start;
        put++;
        start += DRAW_ARRAYS_RUN;
        count -= DRAW_ARRAYS_RUN;
    }
    put[3] = (count - 1) << DRAW_ARRAYS_COUNT_SHIFT | start;
    put[4] = PUSH_COMMAND(NV097_SET_BEGIN_END, 1);
    put[5] = NV097_SET_BEGIN_END_OP_END;
    device->put = put + 6;
}

// each command has one header word and 16n + 15 index words, filling whole
// 64-byte blocks
#define INDEX_WORDS_MOST 0x1ff
// minimum index payload for a streamed command, in words
#define INDEX_WORDS_STREAMED_LEAST 31

// pack two indices per word. stream long runs past the cache and copy the tail
// through it
void __stdcall D3DDevice_DrawIndexedVertices(unsigned int type,
                                             unsigned int count,
                                             const unsigned short *indices)
{
    D3DDevice *device = D3D__pDevice;
    stream_draw_prepare(device, device->index_base);
    device->flags |= DEVICE_FENCE_HELD;
    // reserve space for begin, up to seven alignment words and a full command
    PushWord *put = push_begin_words(2 + 7 + 1 + INDEX_WORDS_MOST);
    put[0] = PUSH_COMMAND(NV097_SET_BEGIN_END, 1);
    put[1] = type;
    put += 2;
    unsigned int align = (0 - (unsigned int)put) >> 2 & 7;
    if (count >= align * 2 + 2 * INDEX_WORDS_STREAMED_LEAST) {
        // align the next command to 32 bytes
        if (align) {
            unsigned int words = align - 1;
            put[0] = PUSH_COMMAND_NON_INCREASING(NV097_ARRAY_ELEMENT16, words);
            // @asm operand: indices, put and words are loaded from the stack
            // into esi, edi and ecx
            // clang-format off
            __asm {
                mov esi, indices
                mov edi, put
                add edi, 4
                mov ecx, words
                rep movsd
            }
            // clang-format on
            put += words + 1;
            indices += words * 2;
            count -= words * 2;
        }
        // put the remainder first so all later commands can use
        // INDEX_WORDS_MOST
        unsigned int rest =
            count - count / (2 * INDEX_WORDS_MOST) * (2 * INDEX_WORDS_MOST);
        unsigned int words;
        if (rest >= 2 * INDEX_WORDS_STREAMED_LEAST) {
            // largest 16n + 15 word payload that fits in rest indices
            words = (((rest >> 1) + 1) & ~0xf) - 1;
        } else {
            words = INDEX_WORDS_MOST;
        }
        do {
            put[0] = PUSH_COMMAND_NON_INCREASING(NV097_ARRAY_ELEMENT16, words);
            // @asm opcode: nop, two before the first block's stores and two
            // in the loop of blocks
            // clang-format off
            __asm {
            mov esi, indices
            mov edi, put
            mov ecx, words
            sub ecx, 0xf
            shr ecx, 0x4
            prefetchnta [esi+0x3c]
            prefetchnta [esi+0x5c]
            mov eax, [esi]
            movq mm1, [esi+0x4]
            movq mm2, [esi+0xc]
            movq mm3, [esi+0x14]
            movq mm4, [esi+0x1c]
            movq mm5, [esi+0x24]
            movq mm6, [esi+0x2c]
            movq mm7, [esi+0x34]
            nop
            nop
            mov [edi+0x4], eax
            movntq [edi+0x8], mm1
            movntq [edi+0x10], mm2
            movntq [edi+0x18], mm3
            movntq [edi+0x20], mm4
            movntq [edi+0x28], mm5
            movntq [edi+0x30], mm6
            movntq [edi+0x38], mm7
            add esi, 0x3c
            add edi, 0x40
            align 16
        block:
            prefetchnta [esi+0x40]
            prefetchnta [esi+0x60]
            movq mm0, [esi]
            movq mm1, [esi+0x8]
            movq mm2, [esi+0x10]
            movq mm3, [esi+0x18]
            movq mm4, [esi+0x20]
            movq mm5, [esi+0x28]
            movq mm6, [esi+0x30]
            movq mm7, [esi+0x38]
            nop
            nop
            movntq [edi], mm0
            movntq [edi+0x8], mm1
            movntq [edi+0x10], mm2
            movntq [edi+0x18], mm3
            movntq [edi+0x20], mm4
            movntq [edi+0x28], mm5
            movntq [edi+0x30], mm6
            movntq [edi+0x38], mm7
            add esi, 0x40
            add edi, 0x40
            dec ecx
            jne block
            }
            // clang-format on
            indices += words * 2;
            count -= words * 2;
            device->put = put + words + 1;
            // reserve space for a full command, an odd trailing index and end
            put = push_begin_words(1 + INDEX_WORDS_MOST + 2 + 2);
            words = INDEX_WORDS_MOST;
        } while (count >= 2 * INDEX_WORDS_MOST);
        _mm_empty();
    }
    unsigned int words = count >> 1;
    put[0] = PUSH_COMMAND_NON_INCREASING(NV097_ARRAY_ELEMENT16, words);
    // @asm operand: indices, put and words are loaded from the stack into
    // esi, edi and ecx
    // clang-format off
    __asm {
        mov esi, indices
        mov edi, put
        add edi, 4
        mov ecx, words
        rep movsd
    }
    // clang-format on
    indices += words * 2;
    put += words + 1;
    if (count & 1) {
        put = command_write(put, PUSH_COMMAND(NV097_ARRAY_ELEMENT32, 1),
                            *indices);
    }
    put[0] = PUSH_COMMAND(NV097_SET_BEGIN_END, 1);
    put[1] = NV097_SET_BEGIN_END_OP_END;
    put += 2;
    device->put = put;
    fence_hold_end(device);
}

void primitive_end()
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    put[0] = PUSH_COMMAND(NV097_SET_BEGIN_END, 1);
    put[1] = NV097_SET_BEGIN_END_OP_END;
    device->put = put + 2;
    fence_hold_end(device);
}
