// resize a heap block in place or move it to a new allocation

#include <excpt.h>
#include <string.h>
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "system/compiler.h"
#include "xapi/debug.h"
#include "xapi/rtl_heap.h"
#include "xboxkrnl/memory.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/thread.h"
#include "xboxkrnl/types.h"

// flags that request a HEAP_ENTRY_EXTRA or its Settable field
#define HEAP_NEED_EXTRA_FLAGS 0x3c000100
#define HEAP_SETTABLE_USER_VALUE 0x00000100
// tag index in the allocation flags
#define HEAP_TAG_MASK 0x3ffc0000
#define HEAP_TAG_SHIFT 18
// tag indices too large to fit in the allocation flags
#define HEAP_PSEUDO_TAG_FLAG 0x8000
// largest allowed resize
#define HEAP_LARGEST_REQUEST 0x7fffffff

void *__stdcall RtlReAllocateHeap(void *heap_handle, unsigned long flags,
                                  void *block, unsigned long size)
{
    HEAP *heap = heap_handle;
    unsigned long allocation_size;
    BOOLEAN lock_acquired;
    unsigned long release_size;
    void *release_address;
    unsigned long old_size;
    void *new_block;
    unsigned long allocation_index;
    unsigned char free_flags;
    HEAP_ENTRY_EXTRA *old_extra;
    unsigned long old_allocation_index;
    HEAP_ENTRY *busy_block;
    HEAP_ENTRY_EXTRA *new_extra;
    void *old_block;
    unsigned long free_size;
    HEAP_VIRTUAL_ALLOC_ENTRY *virtual_alloc_block;
    HEAP_FREE_ENTRY *split_block;
    HEAP_FREE_ENTRY *split_next;
    HEAP_ENTRY *new_busy_block;
    NTSTATUS status;
    EXCEPTION_RECORD exception_record;
    union {
        unsigned long word;
        void *address;
    } shared;
    void *return_value;

    lock_acquired = FALSE;
    if (block == 0) {
        return_value = 0;
        _ReadWriteBarrier();
        goto done;
    }
    old_block = block;
    shared.word = heap->ForceFlags;
    flags |= shared.word;
    if (size > HEAP_LARGEST_REQUEST) {
        return_value = 0;
        goto finish;
    }
    allocation_size = ((size ? size : 1) + heap->AlignRound) & heap->AlignMask;
    if ((flags & HEAP_NEED_EXTRA_FLAGS) || heap->PseudoTagEntries != 0 ||
        (((HEAP_ENTRY *)block - 1)->Flags & HEAP_ENTRY_EXTRA_PRESENT)) {
        allocation_size += sizeof(HEAP_ENTRY_EXTRA);
    }
    __try {
        if (!(flags & HEAP_NO_SERIALIZE)) {
            RtlEnterCriticalSection(heap->LockVariable);
            lock_acquired = TRUE;
            // nested calls must skip locking while we hold the heap lock
            flags ^= HEAP_NO_SERIALIZE;
        }
        __try {
            busy_block = (HEAP_ENTRY *)old_block - 1;
            if (!(busy_block->Flags & HEAP_ENTRY_BUSY)) {
                // @bug logic: a free block passes for a successful resize. the
                // debug monitor reports a free and an allocation
                __leave;
            }
            // a separate reservation includes the header and rounds up to whole
            // pages
            if (busy_block->Flags & HEAP_ENTRY_VIRTUAL_ALLOC) {
                virtual_alloc_block = CONTAINING_RECORD(
                    busy_block, HEAP_VIRTUAL_ALLOC_ENTRY, BusyBlock);
                old_size = virtual_alloc_block->CommitSize - busy_block->Size;
                old_allocation_index =
                    (old_size + busy_block->Size) >> HEAP_GRANULARITY_SHIFT;
                allocation_size +=
                    FIELD_OFFSET(HEAP_VIRTUAL_ALLOC_ENTRY, BusyBlock);
                allocation_size =
                    (allocation_size + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
            } else {
                old_allocation_index = busy_block->Size;
                old_size = (old_allocation_index << HEAP_GRANULARITY_SHIFT) -
                           busy_block->UnusedBytes;
            }
            allocation_index = allocation_size >> HEAP_GRANULARITY_SHIFT;
            if (allocation_index <= old_allocation_index) {
                // a single spare granule cannot hold a HEAP_FREE_ENTRY
                if (allocation_index + 1 == old_allocation_index) {
                    allocation_index += 1;
                    allocation_size += sizeof(HEAP_ENTRY);
                }
                if (busy_block->Flags & HEAP_ENTRY_VIRTUAL_ALLOC) {
                    busy_block->Size = (unsigned short)(allocation_size - size);
                } else {
                    if (busy_block->Flags & HEAP_ENTRY_EXTRA_PRESENT) {
                        old_extra = (HEAP_ENTRY_EXTRA *)(busy_block +
                                                         busy_block->Size - 1);
                        new_extra = (HEAP_ENTRY_EXTRA *)(busy_block +
                                                         allocation_index - 1);
                        if (old_size) {
                            *new_extra = *old_extra;
                        } else {
                            *new_extra = *old_extra;
                        }
                    }
                    busy_block->UnusedBytes =
                        (unsigned char)(allocation_size - size);
                    if (size) {
                        _WriteBarrier();
                    } else {
                        _WriteBarrier();
                    }
                }
                if (size > old_size && (flags & HEAP_ZERO_MEMORY)) {
                    memset((char *)block + old_size, 0, size - old_size);
                }
                if (allocation_index != old_allocation_index) {
                    free_flags = busy_block->Flags & ~HEAP_ENTRY_BUSY;
                    if (free_flags & HEAP_ENTRY_VIRTUAL_ALLOC) {
                        HEAP_VIRTUAL_ALLOC_ENTRY *virtual_alloc_block;
                        virtual_alloc_block = CONTAINING_RECORD(
                            busy_block, HEAP_VIRTUAL_ALLOC_ENTRY, BusyBlock);
                        // clang-format off
                        __asm { release: }
                        // clang-format on
                        release_address =
                            (char *)virtual_alloc_block + allocation_size;
                        release_size =
                            (old_allocation_index << HEAP_GRANULARITY_SHIFT) -
                            allocation_size;
                        status = NtFreeVirtualMemory(
                            &release_address, &release_size, MEM_RELEASE);
                        if (NT_SUCCESS(status)) {
                            virtual_alloc_block->CommitSize -= release_size;
                        }
                    } else {
                        split_block =
                            (HEAP_FREE_ENTRY *)(busy_block + allocation_index);
                        split_block->Flags = free_flags;
                        split_block->PreviousSize =
                            (unsigned short)allocation_index;
                        split_block->SegmentIndex = busy_block->SegmentIndex;
                        free_size = busy_block->Size - allocation_index;
                        busy_block->Size = (unsigned short)allocation_index;
                        busy_block->Flags &= ~HEAP_ENTRY_LAST_ENTRY;
                        if (free_flags & HEAP_ENTRY_LAST_ENTRY) {
                            HEAP_SEGMENT *segment;
                            segment = heap->Segments[split_block->SegmentIndex];
                            segment->LastEntryInSegment =
                                (HEAP_ENTRY *)split_block;
                            split_block->Size = (unsigned short)free_size;
                            RtlpInsertFreeBlockDirect(
                                heap, split_block, (unsigned short)free_size);
                            heap->TotalFreeSize += free_size;
                        } else {
                            split_next =
                                (HEAP_FREE_ENTRY *)((HEAP_ENTRY *)split_block +
                                                    free_size);
                            if (split_next->Flags & HEAP_ENTRY_BUSY) {
                                split_block->Size = (unsigned short)free_size;
                                ((HEAP_ENTRY *)split_block + free_size)
                                    ->PreviousSize = (unsigned short)free_size;
                                RtlpInsertFreeBlockDirect(
                                    heap, split_block,
                                    (unsigned short)free_size);
                                heap->TotalFreeSize += free_size;
                            } else {
                                split_block->Flags = split_next->Flags;
                                {
                                    LIST_ENTRY *next =
                                        split_next->FreeList.Flink;
                                    LIST_ENTRY *previous =
                                        split_next->FreeList.Blink;
                                    unsigned long length;
                                    unsigned long matching;

                                    previous->Flink = next;
                                    next->Blink = previous;
                                    if (next == previous &&
                                        split_next->Size <
                                            HEAP_MAXIMUM_FREELISTS) {
                                        unsigned long index;
                                        unsigned long bit;

                                        index = split_next->Size >> 3;
                                        bit = 1 << (split_next->Size & 7);
                                        heap->u.FreeListsInUseBytes[index] ^=
                                            bit;
                                    }
                                    if (split_next->Flags &
                                        HEAP_ENTRY_FILL_PATTERN) {
                                        length = (split_next->Size
                                                  << HEAP_GRANULARITY_SHIFT) -
                                                 sizeof(HEAP_FREE_ENTRY);
                                        if ((split_next->Flags &
                                             HEAP_ENTRY_EXTRA_PRESENT) &&
                                            length > sizeof(unsigned long)) {
                                            length -= sizeof(unsigned long);
                                        }
                                        matching = RtlCompareMemoryUlong(
                                            split_next + 1, length,
                                            FREE_HEAP_FILL);
                                    }
                                }
                                heap->TotalFreeSize -= split_next->Size;
                                free_size += split_next->Size;
                                if (free_size <= HEAP_MAXIMUM_BLOCK_SIZE) {
                                    split_block->Size =
                                        (unsigned short)free_size;
                                    if (!(split_block->Flags &
                                          HEAP_ENTRY_LAST_ENTRY)) {
                                        ((HEAP_ENTRY *)split_block + free_size)
                                            ->PreviousSize =
                                            (unsigned short)free_size;
                                    } else {
                                        HEAP_SEGMENT *segment;
                                        segment =
                                            heap->Segments[split_block
                                                               ->SegmentIndex];
                                        segment->LastEntryInSegment =
                                            (HEAP_ENTRY *)split_block;
                                    }
                                    RtlpInsertFreeBlockDirect(
                                        heap, split_block,
                                        (unsigned short)free_size);
                                    heap->TotalFreeSize += free_size;
                                } else {
                                    RtlpInsertFreeBlock(heap, split_block,
                                                        free_size);
                                }
                            }
                        }
                    }
                }
            } else if ((busy_block->Flags & HEAP_ENTRY_VIRTUAL_ALLOC) ||
                       !RtlpGrowBlockInPlace(heap, flags, busy_block, size,
                                             allocation_index)) {
                // move the block. RtlAllocateHeap ignores the tag and settable
                // flags copied here and supplies a HEAP_ENTRY_EXTRA only for a
                // separate reservation
                if (flags & HEAP_REALLOC_IN_PLACE_ONLY) {
                    block = 0;
                } else {
                    flags &= ~HEAP_TAG_MASK;
                    if (busy_block->Flags & HEAP_ENTRY_EXTRA_PRESENT) {
                        flags &= ~HEAP_SETTABLE_USER_FLAGS;
                        flags |=
                            HEAP_SETTABLE_USER_VALUE |
                            ((busy_block->Flags & HEAP_ENTRY_SETTABLE_FLAGS)
                             << HEAP_SETTABLE_FLAGS_SHIFT);
                        old_extra = RtlpGetExtraStuffPointer(busy_block);
                        // treat unreadable metadata as absent
                        __try {
                            if (old_extra->TagIndex != 0 &&
                                !(old_extra->TagIndex & HEAP_PSEUDO_TAG_FLAG)) {
                                flags |= old_extra->TagIndex << HEAP_TAG_SHIFT;
                            }
                        } __except (EXCEPTION_EXECUTE_HANDLER) {
                            busy_block->Flags &= ~HEAP_ENTRY_EXTRA_PRESENT;
                        }
                    } else if (busy_block->SmallTagIndex != 0) {
                        flags |= busy_block->SmallTagIndex << HEAP_TAG_SHIFT;
                    }
                    if ((unsigned long)heap_handle < PAGE_SIZE) {
                        _ReadWriteBarrier();
                    } else {
                        _ReadWriteBarrier();
                    }
                    new_block = RtlAllocateHeap(
                        heap_handle, flags & ~HEAP_ZERO_MEMORY, size);
                    if (new_block != 0) {
                        new_busy_block = (HEAP_ENTRY *)new_block - 1;
                        if (new_busy_block->Flags & HEAP_ENTRY_EXTRA_PRESENT) {
                            new_extra =
                                RtlpGetExtraStuffPointer(new_busy_block);
                            if (busy_block->Flags & HEAP_ENTRY_EXTRA_PRESENT) {
                                old_extra =
                                    RtlpGetExtraStuffPointer(busy_block);
                                new_extra->Settable = old_extra->Settable;
                            } else {
                                memset(new_extra, 0, sizeof(*new_extra));
                            }
                        }
                        memmove(new_block, block,
                                size < old_size ? size : old_size);
                        if (size > old_size) {
                            _ReadWriteBarrier();
                            if (flags & HEAP_ZERO_MEMORY) {
                                memset((char *)new_block + old_size, 0,
                                       size - old_size);
                            }
                        }
                        RtlFreeHeap(heap_handle, flags, block);
                    }
                    block = new_block;
                }
            }
            if ((unsigned long)heap < PAGE_SIZE) {
                if (block != 0) {
                    __leave;
                }
            } else {
                if (block != 0) {
                    __leave;
                }
            }
            if (flags & HEAP_GENERATE_EXCEPTIONS) {
                exception_record.ExceptionCode = STATUS_NO_MEMORY;
                exception_record.ExceptionRecord = 0;
                exception_record.NumberParameters = 1;
                exception_record.ExceptionFlags = 0;
                exception_record.ExceptionInformation[0] = allocation_size;
                RtlRaiseException(&exception_record);
            }
        } __except (GetExceptionCode() == STATUS_NO_MEMORY
                        ? EXCEPTION_CONTINUE_SEARCH
                        : EXCEPTION_EXECUTE_HANDLER) {
            block = 0;
        }
    } __finally {
        if (lock_acquired) {
            RtlLeaveCriticalSection(heap->LockVariable);
        }
    }
    // report an in-place resize as a free followed by an allocation. moving the
    // block already triggered both notifications
    shared.address = block;
    if (old_block == shared.address) {
        // clang-format off
        __asm { freed: }
        // clang-format on
        {
            DebugMonitorHeapEvent notification;
            DebugMonitor *monitor;

            notification.address = &block;
            notification.address = &size;
            notification.address = shared.address;
            notification.size = 0;
            notification.unk_8 = 0;
            monitor = KeGetCurrentPrcb()->DebugMonitorData;
            if (monitor) {
                monitor->notify(DEBUG_MONITOR_HEAP_FREE, &notification);
                shared.address = block;
            }
        }
        {
            DebugMonitorHeapEvent notification;
            DebugMonitor *monitor;
            // clang-format off
            __asm { allocated: }
            // clang-format on
            notification.address = shared.address;
            notification.size = size;
            notification.unk_8 = 0;
            monitor = KeGetCurrentPrcb()->DebugMonitorData;
            if (monitor) {
                monitor->notify(DEBUG_MONITOR_HEAP_ALLOCATE, &notification);
                shared.address = block;
            }
        }
    }
    return_value = shared.address;
finish:
    if (shared.word) {
        _ReadWriteBarrier();
    } else {
        _ReadWriteBarrier();
    }
done:
    return return_value;
}
