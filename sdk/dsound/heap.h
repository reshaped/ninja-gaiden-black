// the APU has separate heaps for scatter-gather entries and unused space at the
// ends of contiguous allocations. dsound_alloc tries this second heap, the slop
// heap, before using the kernel pool
#ifndef DSOUND_HEAP_H
#define DSOUND_HEAP_H
#include <windef.h>
#include <winnt.h>

#include "dsound/memory.h"
#include "dsound/ref_count.h"

struct SlopBlock;

// consecutive scatter-gather entries. each holds the physical address of one
// page, and together they map the wCount pages from pvBase
struct McpxSgeRun {
    LIST_ENTRY le; // on m_lstRuns, in order of wIndex, or on m_lstSpare
    WORD wIndex; // the number of its first entry
    WORD wCount;
    DWORD dwRefCount; // the buffers that share the run, 0 while it is free
    void *pvBase;
};

// the APU's scatter-gather entries, embedded in CMcpxApu
class CMcpxSgeHeap
{
  public:
    LIST_ENTRY m_lstRuns; // every run, free or not
    LIST_ENTRY m_lstSpare; // the elements of m_paRuns that no run uses
    McpxSgeRun *m_paRuns;
    McpxSgeRun *m_pLargest; // the largest free run, or null
    DWORD *m_pdwFree; // free_sge_count, the entries in free runs

    // the heap must lie in zeroed memory
    CMcpxSgeHeap();
    virtual ~CMcpxSgeHeap();
    static void operator delete(void *memory)
    {
        dsound_free(memory);
    }

    // start with entries 0 to wCount - 1 free. it fails with E_OUTOFMEMORY, and
    // the heap then has none to give
    HRESULT Initialize(WORD wCount);
    // map the dwBytes at pvBuffer, and lock their pages. buffers in just the
    // same pages share a run. it returns null when no free run is long
    // enough
    McpxSgeRun *MapBuffer(void *pvBuffer, DWORD dwBytes);
    // undo one MapBuffer. the final UnmapBuffer frees the run and unlocks its
    // pages
    void UnmapBuffer(McpxSgeRun *pRun);

    // the steps of MapBuffer and UnmapBuffer. both hold DISPATCH_LEVEL around
    // the steps that change the lists
    // make pRun a free run, linked after pPrevious, and return it
    McpxSgeRun *InitializeRun(McpxSgeRun *pRun, WORD wIndex, WORD wCount,
                              LIST_ENTRY *pPrevious);
    // cut wCount entries from the smallest free run that has them, for pvBase,
    // with a dwRefCount of 1. it returns null when there is none
    McpxSgeRun *AllocateRun(void *pvBase, WORD wCount);
    // join pNext, the run after pRun, to pRun, and return pRun
    McpxSgeRun *MergeRuns(McpxSgeRun *pRun, McpxSgeRun *pNext);
    // free pRun, whose dwRefCount must be 0, and join it to free neighbours
    void FreeRun(McpxSgeRun *pRun);
    // lock dwPages pages from pvBase, and point entries from dwIndex at them
    static void MapPages(DWORD dwIndex, void *pvBase, DWORD dwPages);
    // unlock the pages MapPages locked. their entries still point at them
    static void UnmapPages(void *pvBase, DWORD dwPages);
};

// the word before each of the slop heap's blocks in use, "slop" in memory
#define SLOP_BLOCK_TAG 'pols'

// the library has at most one slop heap. each block in use holds a reference to
// the heap, so the heap outlives every block
class CSlopHeap : public CRefCount
{
  public:
    LIST_ENTRY m_lstChunks; // the memory it was given
    // its blocks, free or not. those of one chunk are in order of address
    LIST_ENTRY m_lstBlocks;
    SlopBlock *m_pLargest; // the largest free block, or null

    // make this heap dsound_slop_heap
    CSlopHeap();
    // free all the memory it was given, and make dsound_slop_heap null
    ~CSlopHeap();
    static void *operator new(DSOUND_OBJECT_SIZE size)
    {
        return dsound_alloc(DSOUND_TAG_OBJECT, size, 1);
    }

    // take ownership of the entire dwSize allocation from
    // dsound_contiguous_alloc and offer the bytes from dwOffset onward. if too
    // few bytes remain, return FALSE and leave ownership with the caller
    BOOL AddMemory(void *pvMemory, DWORD dwSize, DWORD dwOffset);
    // return ulSize bytes, not zeroed, or null when no free block holds them
    void *Alloc(ULONG ulSize);
    // free memory from Alloc. the last free may delete the heap
    void Free(void *memory);

    // helpers for AddMemory, Alloc and Free. InitializeBlock makes a free block
    // at pBlock, links it after pPrevious and returns it. dwSize is the block
    // size in bytes, including the header
    SlopBlock *InitializeBlock(SlopBlock *pBlock, DWORD dwSize,
                               LIST_ENTRY *pPrevious);
    // join pNext, the block after pBlock, to pBlock, and return pBlock
    SlopBlock *MergeBlocks(SlopBlock *pBlock, SlopBlock *pNext);
};

extern CSlopHeap *dsound_slop_heap; // null while there is none

#endif
