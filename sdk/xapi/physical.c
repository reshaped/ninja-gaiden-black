// physically contiguous allocations from the kernel

#include <winbase.h>
#include <winerror.h>
#include <winnt.h>
#include <xbox.h>
#include "xboxkrnl/memory.h"

void *__stdcall XPhysicalAlloc(unsigned long size, unsigned long address,
                               unsigned long alignment, unsigned long protect)
{
    unsigned long lowest;
    unsigned long highest;
    void *memory;

    // any address except MAXULONG_PTR requests that exact location
    if (address != MAXULONG_PTR) {
        alignment = 0;
        lowest = address;
        highest = address + size - 1;
    } else {
        lowest = 0;
        highest = MAXULONG_PTR;
    }
    memory =
        MmAllocateContiguousMemoryEx(size, lowest, highest, alignment, protect);
    if (!memory) {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    }
    return memory;
}

void *__stdcall XPhysicalAllocEx(unsigned long size, unsigned long lowest,
                                 unsigned long highest, unsigned long alignment,
                                 unsigned long protect)
{
    void *memory =
        MmAllocateContiguousMemoryEx(size, lowest, highest, alignment, protect);
    if (!memory) {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    }
    return memory;
}

void __stdcall XPhysicalProtect(void *address, unsigned long size,
                                unsigned long protect)
{
    if (size) {
        MmSetAddressProtect(address, size, protect);
    }
}

void __stdcall XPhysicalFree(void *address)
{
    MmFreeContiguousMemory(address);
}

unsigned long __stdcall XQueryMemoryProtect(void *address)
{
    return MmQueryAddressProtect(address);
}
