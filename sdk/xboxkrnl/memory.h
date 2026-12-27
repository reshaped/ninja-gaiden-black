// kernel pool, contiguous and virtual memory, kernel stacks and GPU instance
// memory. sizes are in bytes and protection flags use PAGE_ constants
#ifndef XBOXKRNL_MEMORY_H
#define XBOXKRNL_MEMORY_H
#include <xboxkrnl.h>

struct MEMORY_BASIC_INFORMATION;

#define PAGE_SIZE 0x1000
#define PAGE_SHIFT 12

#ifdef __cplusplus
extern "C" {
#endif

// ExAllocatePoolWithTag returns null when there is no memory
__declspec(dllimport) void *__stdcall ExAllocatePoolWithTag(ULONG size,
                                                            ULONG tag);
__declspec(dllimport) void __stdcall ExFreePool(void *block);
__declspec(dllimport) ULONG __stdcall ExQueryPoolBlockSize(void *block);

// allocate memory whose pages lie together in physical memory too. both calls
// return null when there is none, and MmFreeContiguousMemory frees it
__declspec(dllimport) void *__stdcall MmAllocateContiguousMemory(ULONG size);
// lowest and highest bound its physical address, and alignment is in bytes
__declspec(dllimport) void *__stdcall
MmAllocateContiguousMemoryEx(ULONG size, ULONG lowest, ULONG highest,
                             ULONG alignment, ULONG protect);
__declspec(dllimport) void __stdcall MmFreeContiguousMemory(void *address);
// persist is TRUE to keep these bytes through a reboot, or FALSE to stop
__declspec(dllimport) void __stdcall
MmPersistContiguousMemory(void *address, ULONG size, BOOLEAN persist);
// return the size of the contiguous allocation that starts at address
__declspec(dllimport) ULONG __stdcall MmQueryAllocationSize(void *address);

// reserve or commit the pages that hold *size bytes from *base. a null *base
// lets the kernel choose where. *base and *size come back as the whole pages
// it took. type takes MEM_ bits
__declspec(dllimport) NTSTATUS __stdcall
NtAllocateVirtualMemory(void **base, ULONG zero_bits, ULONG *size, ULONG type,
                        ULONG protect);
// decommit or release the pages that hold *size bytes from *base. a *size of 0
// with MEM_RELEASE releases all of the allocation that starts at *base
__declspec(dllimport) NTSTATUS __stdcall
NtFreeVirtualMemory(void **base, ULONG *size, ULONG type);
__declspec(dllimport) NTSTATUS __stdcall
NtQueryVirtualMemory(void *base, struct MEMORY_BASIC_INFORMATION *information);

__declspec(dllimport) void __stdcall
MmSetAddressProtect(void *address, ULONG size, ULONG protect);
__declspec(dllimport) ULONG __stdcall MmQueryAddressProtect(void *address);
__declspec(dllimport) ULONG __stdcall MmGetPhysicalAddress(void *address);
// these two lock pages in memory, or unlock them when unlock is TRUE. physical
// is any physical address in the page
__declspec(dllimport) void __stdcall
MmLockUnlockBufferPages(void *address, ULONG size, BOOLEAN unlock);
__declspec(dllimport) void __stdcall MmLockUnlockPhysicalPage(ULONG physical,
                                                              BOOLEAN unlock);
__declspec(dllimport) NTSTATUS __stdcall
MmQueryStatistics(MM_STATISTICS *statistics);

// return a new stack's base, the address just past its highest byte, or null
// when there is no memory
__declspec(dllimport) void *__stdcall
MmCreateKernelStack(ULONG size, BOOLEAN debugger_thread);
// limit is the stack's lowest address, base less its size
__declspec(dllimport) void __stdcall MmDeleteKernelStack(void *base,
                                                         void *limit);

// claim size bytes of the GPU's instance memory. it returns the address just
// past them. *padding gets their offset from the start of instance memory
__declspec(dllimport) void *__stdcall MmClaimGpuInstanceMemory(ULONG size,
                                                               ULONG *padding);

#ifdef __cplusplus
}
#endif

#endif
