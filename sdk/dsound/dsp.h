// a signal processor sees its memory through a page table. the cipher for the
// global processor's effects images is here too
#ifndef DSOUND_DSP_H
#define DSOUND_DSP_H
#include <windef.h>
#include <winnt.h>

#include "dsound/core.h"
#include "dsound/memory.h"

// an entry of a signal processor's page table
struct McpxPageEntry {
    DWORD dwPhysical;
    DWORD dwFlags; // the library writes 0
};

// the pool memory a processor uses as scratch, locked while it is mapped
struct DspScratch {
    void *pvBase;
    DWORD unk_4;
    DWORD dwSize; // in bytes
    DWORD unk_c;
};

// the memory of the global processor or of the encoder. the memory and its page
// table are blocks of apu_memory, and only the scratch is this object's own
class CMcpxDsp
{
  public:
    DWORD m_dwEntries; // in the page table
    DWORD m_dwReserved; // reserved entries still available to MapBlocks
    BOOL m_fGlobal; // FALSE for the encoder
    McpxMemoryBlock *m_pPageTable;
    McpxMemoryBlock *m_pMemory;
    DspScratch m_Scratch;
    DWORD unk_24;

    CMcpxDsp(BOOL fGlobal);
    ~CMcpxDsp();
    // the memory is zeroed, so a member that no constructor sets starts at 0
    static void *operator new(DSOUND_OBJECT_SIZE size)
    {
        return dsound_alloc(DSOUND_TAG_OBJECT, size, 1);
    }
    static void operator delete(void *memory)
    {
        dsound_free(memory);
    }

    // map the processor's memory through all but the last dwReserved entries,
    // and give the APU the table. apu_memory must be allocated
    void Initialize(DWORD dwReserved);
    // copy dwSize bytes into the memory at its byte dwAddress
    void Write(DWORD dwAddress, const void *pvData, DWORD dwSize);

    // both MapBlocks and AllocateScratch use reserved page table entries to map
    // more pages into the global processor's memory. make all calls to
    // MapBlocks before the first call to AllocateScratch. a later call to
    // MapBlocks maps over the scratch space. MapBlocks maps the first page of
    // each of the dwCount blocks. dwCount must not exceed m_dwReserved.
    // MapBlocks does not check this limit. *pdwAddress receives the address of
    // the first such page in the processor's memory
    void MapBlocks(const McpxMemoryBlock *paBlocks, DWORD dwCount,
                   DWORD *pdwAddress);
    // allocate dwSize bytes of zeroed scratch space if the existing buffer is
    // too small. dwSize must be a multiple of PAGE_SIZE (unchecked).
    // insufficient table entries return E_OUTOFMEMORY and preserve the old
    // space. pool exhaustion gives the same error but loses the old space. a
    // retry for the same or fewer bytes then returns DS_OK with no scratch. a
    // larger successful request unlocks pages at address zero
    HRESULT AllocateScratch(DWORD dwSize);
};

// a key for dsp_decrypt
struct DspKey {
    union {
        unsigned __int64 qwKey;
        BYTE abKey[8];
    };
};

// set *pKey to the library's fixed key, which decrypts an image's key table
void dsp_fixed_key(DspKey *pKey);
// decrypt dwSize bytes of pvSource with *pKey into pvDestination, which may be
// pvSource. it returns 0, or -1 for a null pKey. with fKeyInSource, the first 8
// of those bytes are the key, encrypted with the fixed key, and only the bytes
// after them are decrypted. *pKey then takes that key, and pKey may be null
LONG dsp_decrypt(DspKey *pKey, const void *pvSource, DWORD dwSize,
                 void *pvDestination, BOOL fKeyInSource);

#endif
