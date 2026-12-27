// the APU has two heaps. one manages scatter-gather entries. the other manages
// unused space at the ends of the APU's contiguous memory blocks

#include <dsound.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "dsound/section.h"
#include "dsound/core.h"
#include "dsound/guard.h"
#include "dsound/heap.h"
#include "dsound/list.h"
#include "dsound/memory.h"
#include "dsound/ref_count.h"

#define SLOP_ROUND 8 // Alloc's sizes are multiples of this
// keep a remainder of this size or smaller in the allocated block
#define SLOP_MIN_FREE 0x50

// the header of a block of the slop heap's
struct SlopBlock {
    LIST_ENTRY le; // on m_lstBlocks
    DWORD dwSize; // in bytes, the header's included
    DWORD dwTag; // SLOP_BLOCK_TAG while the block is in use, else 0
};

// the header of the memory AddMemory took, ahead of its first SlopBlock
struct SlopChunk {
    LIST_ENTRY le; // on m_lstChunks
    void *pvMemory; // all of the memory, from its own start
};

static void dsound_list_insert_tail_through_head(LIST_ENTRY *pListHead,
                                                 LIST_ENTRY *pEntry)
{
    pEntry->Flink = pListHead;
    pEntry->Blink = pListHead->Blink;
    pListHead->Blink = pEntry;
    pEntry->Blink->Flink = pEntry;
}

// the bytes of all the memory AddMemory took, not only the ends it hands out
DWORD slop_bytes;

// the bytes of the blocks in use, their headers included
DWORD slop_used_bytes;

// the scatter-gather entries in free runs
DWORD free_sge_count;

DWORD *slop_used_bytes_counter;

DWORD *slop_bytes_counter;

MemoryCountLink slop_bytes_link(&slop_bytes_counter, &slop_bytes);

MemoryCountLink slop_used_bytes_link(&slop_used_bytes_counter,
                                     &slop_used_bytes);

McpxSgeRun *CMcpxSgeHeap::InitializeRun(McpxSgeRun *pRun, WORD wIndex,
                                        WORD wCount, LIST_ENTRY *pPrevious)
{
    dsound_list_insert_head(pPrevious, &pRun->le);
    pRun->dwRefCount = 0;
    pRun->pvBase = 0;
    pRun->wIndex = wIndex;
    pRun->wCount = wCount;
    return pRun;
}

SlopBlock *CSlopHeap::InitializeBlock(SlopBlock *pBlock, DWORD dwSize,
                                      LIST_ENTRY *pPrevious)
{
    dsound_list_insert_head(pPrevious, &pBlock->le);
    pBlock->dwTag = 0;
    pBlock->dwSize = dwSize;
    return pBlock;
}

CMcpxSgeHeap::CMcpxSgeHeap() : m_pdwFree(&free_sge_count)
{
    InitializeListHead(&m_lstRuns);
    InitializeListHead(&m_lstSpare);
}

CMcpxSgeHeap::~CMcpxSgeHeap()
{
    if (m_paRuns) {
        dsound_free(m_paRuns);
        m_paRuns = 0;
    }
    *m_pdwFree = 0;
}

HRESULT CMcpxSgeHeap::Initialize(WORD wCount)
{
    *m_pdwFree = wCount;
    m_paRuns = (McpxSgeRun *)dsound_alloc(
        DSOUND_TAG_DATA, (wCount + 1) * sizeof(McpxSgeRun), TRUE);
    HRESULT hr = m_paRuns ? DS_OK : E_OUTOFMEMORY;
    if (SUCCEEDED(hr)) {
        m_pLargest = InitializeRun(m_paRuns, 0, wCount, &m_lstRuns);
        for (DWORD i = 1; i < wCount + 1; i++) {
            dsound_list_insert_tail_through_head(&m_lstSpare, &m_paRuns[i].le);
        }
    }
    return hr;
}

McpxSgeRun *CMcpxSgeHeap::AllocateRun(void *pvBase, WORD wCount)
{
    McpxSgeRun *pBest = 0;
    LIST_ENTRY *pEntry;
    if (m_pLargest && m_pLargest->wCount >= wCount) {
        for (pEntry = m_lstRuns.Flink; pEntry != &m_lstRuns;
             pEntry = pEntry->Flink) {
            McpxSgeRun *pRun = CONTAINING_RECORD(pEntry, McpxSgeRun, le);
            if (!pRun->dwRefCount && pRun->wCount >= wCount) {
                if (!pBest) {
                    pBest = pRun;
                } else if (pRun->wCount < pBest->wCount) {
                    pBest = pRun;
                }
            }
        }
        if (pBest) {
            if (wCount < pBest->wCount) {
                pEntry = dsound_list_remove(m_lstSpare.Flink);
                InitializeRun(CONTAINING_RECORD(pEntry, McpxSgeRun, le),
                              pBest->wIndex + wCount, pBest->wCount - wCount,
                              &pBest->le);
                pBest->wCount = wCount;
            }
            pBest->dwRefCount = 1;
            pBest->pvBase = pvBase;
            *m_pdwFree -= pBest->wCount;
            if (pBest == m_pLargest) {
                m_pLargest = 0;
                for (pEntry = m_lstRuns.Flink; pEntry != &m_lstRuns;
                     pEntry = pEntry->Flink) {
                    McpxSgeRun *pRun =
                        CONTAINING_RECORD(pEntry, McpxSgeRun, le);
                    if (!pRun->dwRefCount &&
                        (!m_pLargest || pRun->wCount > m_pLargest->wCount)) {
                        m_pLargest = pRun;
                    }
                }
            }
        }
    }
    return pBest;
}

McpxSgeRun *CMcpxSgeHeap::MergeRuns(McpxSgeRun *pRun, McpxSgeRun *pNext)
{
    pRun->wCount += pNext->wCount;
    dsound_list_move_tail(&m_lstSpare, &pNext->le);
    return pRun;
}

void CMcpxSgeHeap::MapPages(DWORD dwIndex, void *pvBase, DWORD dwPages)
{
    Irql irql;
    MmLockUnlockBufferPages(pvBase, dwPages * PAGE_SIZE, FALSE);
    for (; dwPages; dwPages--) {
        DWORD dwAddress = MmGetPhysicalAddress(pvBase);
        irql.Raise();
        MCPX_VP_WAIT_BYTES(2 * sizeof(DWORD));
        MCPX_VP_REG(PIO_SET_CURRENT_INBUF_SGE) = dwIndex;
        MCPX_VP_REG(PIO_SET_CURRENT_INBUF_SGE_OFFSET) = dwAddress;
        irql.Lower();
        pvBase = (BYTE *)pvBase + PAGE_SIZE;
        dwIndex++;
    }
}

void CMcpxSgeHeap::UnmapPages(void *pvBase, DWORD dwPages)
{
    MmLockUnlockBufferPages(pvBase, dwPages * PAGE_SIZE, TRUE);
}

CSlopHeap::CSlopHeap()
{
    dsound_slop_heap = this;
    InitializeListHead(&m_lstChunks);
    InitializeListHead(&m_lstBlocks);
}

CSlopHeap::~CSlopHeap()
{
    AutoIrql irql;
    LIST_ENTRY *pEntry;
    dsound_slop_heap = 0;
    while ((pEntry = dsound_list_remove(m_lstChunks.Flink)) != &m_lstChunks) {
        SlopChunk *pChunk = CONTAINING_RECORD(pEntry, SlopChunk, le);
        if (pChunk->pvMemory) {
            dsound_contiguous_free(pChunk->pvMemory);
        }
    }
    *slop_bytes_counter = 0;
    *slop_used_bytes_counter = 0;
}

BOOL CSlopHeap::AddMemory(void *pvMemory, DWORD dwSize, DWORD dwOffset)
{
    AutoIrql irql;
    BOOL fAdded = dwSize - dwOffset > sizeof(SlopChunk) + SLOP_MIN_FREE;
    if (fAdded) {
        SlopChunk *pChunk = (SlopChunk *)((BYTE *)pvMemory + dwOffset);
        pChunk->pvMemory = pvMemory;
        dsound_list_insert_tail_through_head(&m_lstChunks, &pChunk->le);
        SlopBlock *pBlock = InitializeBlock(
            (SlopBlock *)(pChunk + 1), dwSize - dwOffset - sizeof(SlopChunk),
            &m_lstBlocks);
        if (!m_pLargest || pBlock->dwSize > m_pLargest->dwSize) {
            m_pLargest = pBlock;
        }
        *slop_bytes_counter += dwSize;
    }
    return fAdded;
}

void *CSlopHeap::Alloc(ULONG ulSize)
{
    SlopBlock *pBest = 0;
    LIST_ENTRY *pEntry;
    AutoIrql irql;
    ulSize =
        (ulSize + sizeof(SlopBlock) + SLOP_ROUND - 1) / SLOP_ROUND * SLOP_ROUND;
    if (m_pLargest && m_pLargest->dwSize >= ulSize) {
        for (pEntry = m_lstBlocks.Flink; pEntry != &m_lstBlocks;
             pEntry = pEntry->Flink) {
            SlopBlock *pBlock = CONTAINING_RECORD(pEntry, SlopBlock, le);
            if (!pBlock->dwTag && pBlock->dwSize >= ulSize &&
                (!pBest || pBlock->dwSize < pBest->dwSize)) {
                pBest = pBlock;
            }
        }
        if (pBest) {
            if (ulSize + SLOP_MIN_FREE < pBest->dwSize) {
                InitializeBlock((SlopBlock *)((BYTE *)pBest + ulSize),
                                pBest->dwSize - ulSize, &pBest->le);
                pBest->dwSize = ulSize;
            }
            pBest->dwTag = SLOP_BLOCK_TAG;
            if (pBest == m_pLargest) {
                m_pLargest = 0;
                for (pEntry = m_lstBlocks.Flink; pEntry != &m_lstBlocks;
                     pEntry = pEntry->Flink) {
                    SlopBlock *pBlock =
                        CONTAINING_RECORD(pEntry, SlopBlock, le);
                    if (!pBlock->dwTag &&
                        (!m_pLargest || pBlock->dwSize > m_pLargest->dwSize)) {
                        m_pLargest = pBlock;
                    }
                }
            }
            *slop_used_bytes_counter += pBest->dwSize;
            AddRef();
        }
    }
    return pBest ? pBest + 1 : 0;
}

SlopBlock *CSlopHeap::MergeBlocks(SlopBlock *pBlock, SlopBlock *pNext)
{
    pBlock->dwSize += pNext->dwSize;
    dsound_list_remove(&pNext->le);
    return pBlock;
}

McpxSgeRun *CMcpxSgeHeap::MapBuffer(void *pvBuffer, DWORD dwBytes)
{
    WORD wPages =
        (((DWORD)pvBuffer & (PAGE_SIZE - 1)) + dwBytes + PAGE_SIZE - 1) /
        PAGE_SIZE;
    pvBuffer = (void *)((DWORD)pvBuffer & ~(PAGE_SIZE - 1));
    AutoIrql irql;
    for (LIST_ENTRY *pEntry = m_lstRuns.Flink; pEntry != &m_lstRuns;
         pEntry = pEntry->Flink) {
        McpxSgeRun *pOther = CONTAINING_RECORD(pEntry, McpxSgeRun, le);
        if (pOther->dwRefCount && pvBuffer == pOther->pvBase &&
            wPages == pOther->wCount) {
            pOther->dwRefCount++;
            return pOther;
        }
    }
    McpxSgeRun *pRun = AllocateRun(pvBuffer, wPages);
    if (pRun) {
        irql.Lower();
        MapPages(pRun->wIndex, pvBuffer, wPages);
    }
    return pRun;
}

void CMcpxSgeHeap::FreeRun(McpxSgeRun *pRun)
{
    *m_pdwFree += pRun->wCount;
    while (pRun->le.Flink != &m_lstRuns) {
        McpxSgeRun *pNext = CONTAINING_RECORD(pRun->le.Flink, McpxSgeRun, le);
        if (pNext->dwRefCount) {
            break;
        }
        pRun = MergeRuns(pRun, pNext);
    }
    while (pRun->le.Blink != &m_lstRuns) {
        McpxSgeRun *pPrevious =
            CONTAINING_RECORD(pRun->le.Blink, McpxSgeRun, le);
        if (pPrevious->dwRefCount) {
            break;
        }
        pRun = MergeRuns(pPrevious, pRun);
    }
    if (!m_pLargest || pRun->wCount > m_pLargest->wCount) {
        m_pLargest = pRun;
    }
}

void CSlopHeap::Free(void *memory)
{
    SlopBlock *pBlock = (SlopBlock *)memory - 1;
    AutoIrql irql;
    *slop_used_bytes_counter -= pBlock->dwSize;
    pBlock->dwTag = 0;
    while (pBlock->le.Flink != &m_lstBlocks) {
        SlopBlock *pNext = CONTAINING_RECORD(pBlock->le.Flink, SlopBlock, le);
        if (pNext->dwTag || (BYTE *)pBlock + pBlock->dwSize != (BYTE *)pNext) {
            break;
        }
        pBlock = MergeBlocks(pBlock, pNext);
    }
    while (pBlock->le.Blink != &m_lstBlocks) {
        SlopBlock *pPrevious =
            CONTAINING_RECORD(pBlock->le.Blink, SlopBlock, le);
        if (pPrevious->dwTag ||
            (BYTE *)pPrevious + pPrevious->dwSize != (BYTE *)pBlock) {
            break;
        }
        pBlock = MergeBlocks(pPrevious, pBlock);
    }
    if (!m_pLargest || pBlock->dwSize > m_pLargest->dwSize) {
        m_pLargest = pBlock;
    }
    Release();
}

void CMcpxSgeHeap::UnmapBuffer(McpxSgeRun *pRun)
{
    AutoIrql irql;
    if (!--pRun->dwRefCount) {
        void *pvBase = pRun->pvBase;
        DWORD dwPages = pRun->wCount;
        FreeRun(pRun);
        irql.Lower();
        UnmapPages(pvBase, dwPages);
    }
}
