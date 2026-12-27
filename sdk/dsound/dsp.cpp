// memory, page table and scratch space for a signal processor. the cipher for
// the global processor's effects images

#include <dsound.h>
#include <string.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "dsound/section.h"
#include "dsound/core.h"
#include "dsound/dsp.h"
#include "dsound/memory.h"

// each processor's page table, by physical address, and its count of entries
#define PAPU_GPSADDR 0x2040
#define PAPU_GPSMAXSGE 0x20d4
#define PAPU_EPSADDR 0x2048
#define PAPU_EPSMAXSGE 0x20dc

// the fixed key is the cipher's state DSP_FIXED_STEPS steps after the one that
// takes the seed
#define DSP_FIXED_SEED 0x7fa49bca49de12baUI64
#define DSP_FIXED_STEPS 80

// the cipher's state, a shift register. each step moves it down a bit
unsigned __int64 dsp_cipher_state;

CMcpxDsp::CMcpxDsp(BOOL fGlobal)
{
    m_dwEntries = 0;
    m_fGlobal = fGlobal;
    memset(&m_Scratch, 0, sizeof(m_Scratch));
}

CMcpxDsp::~CMcpxDsp()
{
    if (m_Scratch.pvBase && m_Scratch.dwSize) {
        MmLockUnlockBufferPages(m_Scratch.pvBase, m_Scratch.dwSize, TRUE);
        // @hack redundant: pvBase tested again, and a clear nothing reads
        if (m_Scratch.pvBase) {
            dsound_pool_free(m_Scratch.pvBase);
            m_Scratch.pvBase = 0;
        }
    }
}

void CMcpxDsp::Initialize(DWORD dwReserved)
{
    DWORD dwBlock =
        m_fGlobal == TRUE ? MCPX_BLOCK_GP_MEMORY : MCPX_BLOCK_EP_MEMORY;
    m_pMemory = &apu_memory[dwBlock];
    m_pPageTable = &apu_memory[dwBlock + 1];
    // @hack type: narrow the quotient to WORD before storing the entry count
    m_dwEntries = (WORD)(m_pPageTable->dwSize / sizeof(McpxPageEntry));
    m_dwReserved = dwReserved;
    McpxPageEntry *paEntries = (McpxPageEntry *)m_pPageTable->pvBase;
    DWORD dwSize = m_pMemory->dwSize;
    // @hack redundant: pass a length variable even though nothing reads it and
    // pdwLength can be null
    DWORD dwLength = 0;
    void *pvMemory = m_pMemory->pvBase;
    for (DWORD i = 0; i < m_dwEntries - dwReserved; i++) {
        paEntries[i].dwPhysical =
            dsound_next_physical_page(&pvMemory, &dwSize, &dwLength);
        paEntries[i].dwFlags = 0;
    }
    if (m_fGlobal) {
        MCPX_REG(PAPU_GPSADDR) = m_pPageTable->dwPhysical;
        MCPX_REG(PAPU_GPSMAXSGE) = m_dwEntries - m_dwReserved;
    } else {
        MCPX_REG(PAPU_EPSADDR) = m_pPageTable->dwPhysical;
        MCPX_REG(PAPU_EPSMAXSGE) = m_dwEntries;
    }
}

void CMcpxDsp::MapBlocks(const McpxMemoryBlock *paBlocks, DWORD dwCount,
                         DWORD *pdwAddress)
{
    DWORD dwFirst = m_dwEntries - m_dwReserved;
    m_dwReserved -= dwCount;
    McpxPageEntry *paEntries =
        (McpxPageEntry *)apu_memory[MCPX_BLOCK_GP_PAGES].pvBase;
    for (DWORD i = 0; i < dwCount; i++) {
        paEntries[dwFirst + i].dwPhysical = paBlocks[i].dwPhysical;
        paEntries[dwFirst + i].dwFlags = 0;
    }
    MCPX_REG(PAPU_GPSMAXSGE) = m_dwEntries - m_dwReserved;
    *pdwAddress = dwFirst * PAGE_SIZE;
}

void CMcpxDsp::Write(DWORD dwAddress, const void *pvData, DWORD dwSize)
{
    memcpy((BYTE *)m_pMemory->pvBase + dwAddress, pvData, dwSize);
}

HRESULT CMcpxDsp::AllocateScratch(DWORD dwSize)
{
    DWORD dwFirst = m_dwEntries - m_dwReserved;
    McpxPageEntry *paEntries =
        (McpxPageEntry *)apu_memory[MCPX_BLOCK_GP_PAGES].pvBase;
    DWORD dwPages = dwSize / PAGE_SIZE;
    DspScratch Old;
    if (dwPages > m_dwReserved) {
        goto OutOfMemory;
    }
    if (m_Scratch.dwSize < dwSize) {
        Old = m_Scratch;
        // @bug memory: m_Scratch takes the new size and pointer before the
        // allocation check. on failure the old pages remain locked and
        // allocated. retrying with the same or fewer bytes succeeds without
        // scratch space. a larger successful request unlocks the failed byte
        // count at address zero
        m_Scratch.dwSize = dwSize;
        m_Scratch.pvBase = dsound_pool_alloc(DSOUND_TAG_DATA, dwSize, TRUE);
        if (!m_Scratch.pvBase) {
        OutOfMemory:
            return E_OUTOFMEMORY;
        }
        MmLockUnlockBufferPages(m_Scratch.pvBase, dwSize, FALSE);
        for (DWORD i = 0; i < dwPages; i++) {
            paEntries[dwFirst + i].dwPhysical =
                MmGetPhysicalAddress((BYTE *)m_Scratch.pvBase + i * PAGE_SIZE);
            paEntries[dwFirst + i].dwFlags = 0;
        }
        MCPX_REG(PAPU_GPSMAXSGE) = m_dwEntries - m_dwReserved + dwPages;
        if (Old.dwSize) {
            MmLockUnlockBufferPages(Old.pvBase, Old.dwSize, TRUE);
            if (Old.pvBase) {
                dsound_pool_free(Old.pvBase);
            }
        }
    }
    return DS_OK;
}

// step the cipher, from qwSeed unless it is 0, and copy the first dwSize bytes
// of its new state to pvOutput, unless that is null
void dsp_cipher_next(unsigned __int64 qwSeed, void *pvOutput, DWORD dwSize)
{
    if (qwSeed) {
        dsp_cipher_state = qwSeed;
    }
    unsigned __int64 qwFeedback =
        (dsp_cipher_state ^ dsp_cipher_state >> 2 ^ dsp_cipher_state >> 3 ^
         dsp_cipher_state >> 63) &
        1;
    dsp_cipher_state = dsp_cipher_state >> 1 | qwFeedback << 63;
    if (pvOutput) {
        memcpy(pvOutput, &dsp_cipher_state, dwSize);
    }
}

void dsp_fixed_key(DspKey *pKey)
{
    dsp_cipher_next(DSP_FIXED_SEED, 0, 0);
    for (int i = 0; i < DSP_FIXED_STEPS; i++) {
        dsp_cipher_next(0, pKey, sizeof(*pKey));
    }
}

LONG dsp_decrypt(DspKey *pKey, const void *pvSource, DWORD dwSize,
                 void *pvDestination, BOOL fKeyInSource)
{
    // @hack type: cast pvSource at each use instead of reading through a single
    // const BYTE *
    DspKey Fixed;
    dsp_fixed_key(&Fixed);
    DspKey Key;
    if (fKeyInSource) {
        for (DWORD i = 0; i < sizeof(DspKey); i++) {
            Key.abKey[i] = ((const BYTE *)pvSource)[i] ^ Fixed.abKey[i];
        }
        if (pKey) {
            *pKey = Key;
        }
    } else {
        if (!pKey) {
            return -1;
        }
        Key = *pKey;
    }
    dsp_cipher_next(Fixed.qwKey, 0, 0);
    if (fKeyInSource) {
        pvSource = (const BYTE *)pvSource + sizeof(DspKey);
        dwSize -= sizeof(DspKey);
    }
    BYTE *pbDestination = (BYTE *)pvDestination;
    for (DWORD i = 0; i < dwSize; i++) {
        BYTE bDifference =
            ((const BYTE *)pvSource)[i] -
            Key.abKey[i % sizeof(DspKey)] * Fixed.abKey[i % sizeof(DspKey)];
        BYTE bRandom;
        dsp_cipher_next(0, &bRandom, sizeof(bRandom));
        pbDestination[i] =
            Fixed.abKey[i % sizeof(DspKey)] ^ bRandom ^ bDifference;
    }
    return 0;
}
