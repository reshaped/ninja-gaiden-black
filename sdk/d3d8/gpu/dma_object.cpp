// DMA objects describe memory ranges the GPU can access

#include <string.h>
#include "d3d8/gpu/gpu.h"
#include "d3d8/gpu/registers.h"
#include "d3d8/resource.h"
#include "d3d8/section.h"

// what an address reaches
#define REACHES_PCI 1
#define REACHES_NVM 2
#define REACHES_AGP 3

// the first word stores the DMA class below these flags. the next word holds
// the limit and the last two hold the address
#define DMA_PAGE_TABLE 0x1000
#define DMA_PAGE_ENTRY 0x2000
#define DMA_FLAGS_MAPPING_COHERENCY 0x8000
#define DMA_TARGET_PCI 0x20000
#define DMA_TARGET_AGP 0x30000
#define DMA_ADJUST_SHIFT 20 // the address's offset in its page
// set in both address words. bit 1 lets the chip write
#define DMA_ADDRESS_FLAGS 3

// return the memory target in *reach and the address within that target in
// *base. agp is always zero here
void __stdcall gpu_dma_target(unsigned int address, unsigned int *base,
                              unsigned int *reach, int agp)
{
    if (agp) {
        *base = (address & PHYSICAL_MASK) | 0x40000000;
        *reach = REACHES_AGP;
    } else if ((address & ~PHYSICAL_MASK) != PHYSICAL_MAP) {
        *base = address;
        *reach = REACHES_NVM;
    } else {
        *base = address & PHYSICAL_MASK;
        *reach = REACHES_PCI;
    }
}

int __stdcall gpu_dma_object_create(Gpu *gpu, GpuDmaObject *object,
                                    unsigned int handle, unsigned int dma_class,
                                    unsigned int address, unsigned int limit)
{
    unsigned char *registers = gpu->registers;
    // @hack redundant: base and reach cleared, which gpu_dma_target sets
    unsigned int base = 0;
    unsigned int reach = 0;
    gpu_dma_target(address, &base, &reach, 0);
    unsigned int base_word = base | DMA_ADDRESS_FLAGS;
    unsigned int instance = gpu_instances_take(gpu, 1);
    unsigned int class_word;
    switch (dma_class) {
    case GPU_DMA_FROM_MEMORY:
        class_word = GPU_DMA_FROM_MEMORY;
        break;
    case GPU_DMA_TO_MEMORY:
        class_word = GPU_DMA_TO_MEMORY;
        break;
    default:
        class_word = GPU_DMA_IN_MEMORY;
        break;
    }
    class_word |=
        (base << DMA_ADJUST_SHIFT) | (DMA_PAGE_TABLE | DMA_PAGE_ENTRY);
    // @hack redundant: the test of REACHES_NVM, whose arm adds nothing
    if (reach == REACHES_NVM) {
        class_word |= 0;
    } else if (reach == REACHES_AGP) {
        class_word |= DMA_TARGET_AGP;
    } else if (reach == REACHES_PCI) {
        class_word |= DMA_TARGET_PCI;
    }
    register_write(registers, PRAMIN + instance * INSTANCE_SIZE + 8, base_word);
    register_write(registers, PRAMIN + instance * INSTANCE_SIZE + 12,
                   base_word);
    register_write(registers, PRAMIN + instance * INSTANCE_SIZE,
                   class_word | DMA_FLAGS_MAPPING_COHERENCY);
    register_write(registers, PRAMIN + instance * INSTANCE_SIZE + 4, limit);
    memset(object, 0, sizeof(*object));
    // @hack redundant: engine, which the memset cleared
    object->engine = 0;
    object->handle = handle;
    object->dma_class = dma_class;
    object->instance = instance;
    return 1;
}
