// NV2A registers that the Direct3D driver uses. each is a byte offset into the
// register window
#ifndef D3D8_GPU_REGISTERS_H
#define D3D8_GPU_REGISTERS_H
#include <winnt.h>

#define GPU_REGISTERS ((unsigned char *)0xfd000000) // the register window

// the units with an interrupt pending
#define PMC_INTR_0 0x100
#define PMC_INTR_0_PFIFO 0x100
#define PMC_INTR_0_PGRAPH 0x1000
#define PMC_INTR_0_PVIDEO 0x10000
#define PMC_INTR_0_PTIMER 0x100000
#define PMC_INTR_0_PCRTC 0x1000000 // the vertical blank
#define PMC_INTR_EN_0 0x140 // 1 lets the units interrupt, and 0 none
#define PMC_ENABLE 0x200 // the units that run, a bit each
#define PFB_CFG0 0x100200
#define PFB_CFG1 0x100204

// write a pending interrupt bit to the corresponding INTR to acknowledge it
#define PFIFO_INTR_0 0x2100
#define PFIFO_INTR_EN_0 0x2140
#define PFIFO_DMA_TIMESLICE 0x2044

// writing 0 to one of these stops a part of PFIFO. the driver does so before it
// changes PFIFO's state
#define PFIFO_CACHES 0x2500
#define PFIFO_CACHE0_PUSH0 0x3000
#define PFIFO_CACHE0_PULL0 0x3050
#define PFIFO_CACHE1_PUSH0 0x3200
#define PFIFO_CACHE1_PULL0 0x3250

// write and read positions in the CACHE1 queue
#define PFIFO_CACHE1_PUT 0x3210
#define PFIFO_CACHE1_GET 0x3270
#define PFIFO_CACHE1_HASH 0x3258
// the current channel's reading of its push buffer
#define PFIFO_CACHE1_DMA_PUSH 0x3220
#define PFIFO_DMA_PUSH_ENABLE 1
#define PFIFO_DMA_PUSH_BUSY 0x10
#define PFIFO_DMA_PUSH_SUSPENDED 0x1000
// PFIFO_EMPTY is set in each of these while its queue is empty
#define PFIFO_CACHE1_STATUS 0x3214
#define PFIFO_RUNOUT_STATUS 0x2400
#define PFIFO_EMPTY 0x10
// a bit for each channel no longer current, with commands left to read
#define PFIFO_DMA 0x2508
// the end of the commands written, and where PFIFO reads next. both are
// offsets in the channel's DMA object
#define PFIFO_CACHE1_DMA_PUT 0x3240
#define PFIFO_CACHE1_DMA_GET 0x3244
// the command being read, and the error that stopped it
#define PFIFO_CACHE1_DMA_STATE 0x3228
// RAMFC keeps the PFIFO_CACHE1_ registers of each channel that isn't current.
// these are their offsets in a channel's part of it
#define RAMFC_DMA_PUT 0
#define RAMFC_DMA_GET 4
#define RAMFC_REF 8
#define RAMFC_DMA_INSTANCE 0xc
#define RAMFC_DMA_STATE 0x10
#define RAMFC_DMA_FETCH 0x14
#define RAMFC_ENGINE 0x18
#define RAMFC_PULL1 0x1c
#define RAMFC_ACQUIRE_VALUE 0x20
#define RAMFC_ACQUIRE_TIMESTAMP 0x24
#define RAMFC_ACQUIRE_TIMEOUT 0x28
#define RAMFC_SEMAPHORE 0x2c
#define RAMFC_DMA_SUBROUTINE 0x30

// PTIMER's 64-bit count of nanoseconds, its low word and its high
#define PTIMER_TIME_0 0x9400
#define PTIMER_TIME_1 0x9410
#define PTIMER_INTR_EN_0 0x9140 // 1 to interrupt at PTIMER_ALARM_0
#define PTIMER_ALARM_0 0x9420 // the count's low word at the alarm

#define PCRTC_INTR_0 0x600100
#define PCRTC_INTR_0_VBLANK 1
// the display's VGA CRTC registers: the index of one, and its value
#define VGA_CRTC_INDEX 0x6013d4
#define VGA_CRTC_DATA 0x6013d5

// the two debug registers that hold the ROP-Z render states
#define PGRAPH_DEBUG_5 0x400094
#define PGRAPH_DEBUG_6 0x400b80
#define PGRAPH_INTR 0x400100
// a channel asks for PGRAPH, which holds another channel's context
#define PGRAPH_INTR_CONTEXT_SWITCH 0x1000
#define PGRAPH_FIFO 0x400720 // 1 while PGRAPH takes commands from PFIFO
#define PGRAPH_STATUS 0x400700 // not 0 while PGRAPH is busy
// PGRAPH's context, with the class of the object it is using
#define PGRAPH_CTX_SWITCH1 0x40014c
#define PGRAPH_CTX_SWITCH1_GRCLASS 0xff
// PGRAPH_RDI_INDEX selects a word of PGRAPH's internal memory, by its block in
// bits 16 and up and its byte address below. each access to PGRAPH_RDI_DATA
// reads or writes that word, and selects the next
#define PGRAPH_RDI_INDEX 0x400750
#define PGRAPH_RDI_INDEX_SELECT_SHIFT 16
#define PGRAPH_RDI_INDEX_ADDRESS 0x1ffc
#define PGRAPH_RDI_DATA 0x400754

// PFB and PGRAPH each hold eight tiles, TILE_STRIDE bytes apart. each tile
// records the first and last byte addresses and the pitch
#define TILES 8
#define TILE_STRIDE 16
#define TILE_IN_USE 1 // set in the first address
#define TILE_DEPTH_BUFFER 2 // set in it too, for a depth buffer
#define PFB_TILE 0x100240
#define PFB_TLIMIT 0x100244
#define PFB_TPITCH 0x100248
#define PGRAPH_TILE 0x400900
#define PGRAPH_TLIMIT 0x400904
#define PGRAPH_TPITCH 0x400908
// the depth buffers' compression, a word a tile, and its offset
#define PFB_ZCOMP 0x100300
#define PFB_ZCOMP_OFFSET 0x100324
#define PGRAPH_ZCOMP 0x400980
#define PGRAPH_ZCOMP_OFFSET 0x4009a0
// PGRAPH holds copies of PFB_CFG0, PFB_CFG1 and the tiles at these internal
// byte offsets. starting at RDI_TILE each table has one word per tile
#define RDI_TILES 0xea
#define RDI_CFG0 0
#define RDI_CFG1 4
#define RDI_ZCOMP_OFFSET 0xc
#define RDI_TILE 0x10
#define RDI_TLIMIT 0x30
#define RDI_TPITCH 0x50
#define RDI_ZCOMP 0x90

// instance memory, which holds the chip's objects. instance n is at
// PRAMIN + n * INSTANCE_SIZE
#define PRAMIN 0x700000
#define INSTANCE_SIZE 16 // bytes

// the chip acts on every access and changes its registers itself, so every
// access is volatile
inline unsigned int register_read(unsigned char *registers, unsigned int offset)
{
    return *(volatile unsigned int *)(registers + offset);
}

inline unsigned char register_read_byte(unsigned char *registers,
                                        unsigned int offset)
{
    return *(volatile unsigned char *)(registers + offset);
}

inline void register_write(unsigned char *registers, unsigned int offset,
                           unsigned int value)
{
    *(volatile unsigned int *)(registers + offset) = value;
}

inline void register_write_byte(unsigned char *registers, unsigned int offset,
                                unsigned char value)
{
    *(volatile unsigned char *)(registers + offset) = value;
}

// write value to word index within the run of instances that begins at instance
// @hack spelling: computes the offset in words instead of calling
// register_write at PRAMIN + instance * INSTANCE_SIZE + index * 4
inline void instance_write(unsigned char *registers, unsigned int instance,
                           unsigned int index, unsigned int value)
{
    unsigned int window_index =
        PRAMIN / 4 + instance * (INSTANCE_SIZE / 4) + index;
    ((volatile unsigned int *)registers)[window_index] = value;
}

// read PTIMER in nanoseconds. if the low word wraps before the final high read,
// the count jumps ahead by about 4.3 seconds
// @hack spelling: join the words through ULARGE_INTEGER. the equivalent
// expression is (unsigned __int64)high << 32 | low
inline unsigned __int64 timer_read(unsigned char *registers)
{
    ULARGE_INTEGER time;
    time.HighPart = register_read(registers, PTIMER_TIME_1);
    time.LowPart = register_read(registers, PTIMER_TIME_0);
    // @bug logic: the second high word overwrites the first without a check.
    // if the low word wraps between the last two reads, the result is too
    // large by 1 << 32
    time.HighPart = register_read(registers, PTIMER_TIME_1);
    return time.QuadPart;
}

// write value at byte address of a block of PGRAPH's internal memory
inline void rdi_write(unsigned char *registers, unsigned int block,
                      unsigned int address, unsigned int value)
{
    register_write(registers, PGRAPH_RDI_INDEX,
                   (block << PGRAPH_RDI_INDEX_SELECT_SHIFT) |
                       (address & PGRAPH_RDI_INDEX_ADDRESS));
    register_write(registers, PGRAPH_RDI_DATA, value);
}

#endif
