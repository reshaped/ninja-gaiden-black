// the global processor: its boot image, the effects' image and their state

#include <dsound.h>
#include <string.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include "dsound/section.h"
#include "dsound/core.h"
#include "dsound/dsp.h"
#include "dsound/gp_dsp.h"
#include "dsound/memory.h"

#define GP_CODE_OFFSET (GP_COMMAND_OFFSET + sizeof(DspCommand))

// reserve this many page table entries for mappings after the global
// processor's own pages
#define GP_RESERVED_ENTRIES 0x204
// scratch space starts at this address in the global processor's memory.
// the page table maps it after the pages for the processor, the encoder and
// the mix bins
#define GP_SCRATCH_ADDRESS 0xc000

// the processor's X, Y and program memory, as the APU's registers
#define PAPU_GPXMEM 0x30000
#define PAPU_GPYMEM 0x36000
#define PAPU_GPPMEM 0x3a000
// where the effects' state starts in X memory
#define GP_STATE_OFFSET 0x200

struct DspImageBlock {
    const void *pvData;
    DWORD dwSize; // in bytes

    DspImageBlock()
    {
        pvData = 0;
        dwSize = 0;
    }
    static void *operator new(unsigned int size)
    {
        return dsound_alloc(DSOUND_TAG_OBJECT, size, TRUE);
    }
};

// boot program for the general-purpose DSP
BYTE gp_boot_image[0x5cc] = {
#include "dsound/gp_dsp/gp_boot_image.inc"
};

CMcpxGpDsp::CMcpxGpDsp()
{
    m_pDsp = 0;
    m_pBootImage = 0;
    unk_14 = 0x1000;
    unk_10 = 0;
    m_dwDirtyStart = GP_DIRTY_NONE;
    m_dwDirtyLength = 0;
}

void CMcpxGpDsp::Initialize()
{
    DspImageBlock *pBootImage = new DspImageBlock;
    m_pBootImage = pBootImage;
    // @bug memory: neither allocation is checked before its object is used. the
    // test of m_pDsp below comes too late
    pBootImage->pvData = gp_boot_image;
    pBootImage->dwSize = sizeof(gp_boot_image);
    m_pDsp = new CMcpxDsp(TRUE);
    m_pDsp->Initialize(GP_RESERVED_ENTRIES);
    if (m_pDsp) {
        m_pDsp->Write(0, m_pBootImage->pvData, m_pBootImage->dwSize);
    }
}

HRESULT CMcpxGpDsp::LoadEffects(const BYTE *pbImage)
{
    BYTE *pbMemory = (BYTE *)m_pDsp->m_pMemory->pvBase;
    DspCommand *pCommand = (DspCommand *)(pbMemory + GP_COMMAND_OFFSET);
    // in the image, the effects' description follows their code and state
    DSEFFECTIMAGEDESC *pDesc = (DSEFFECTIMAGEDESC *)(pbMemory + GP_CODE_OFFSET +
                                                     (pCommand->dwCommitWords +
                                                      pCommand->dwStateStart) *
                                                         sizeof(DWORD));
    DWORD dwDescSize = sizeof(DSEFFECTIMAGEDESC) +
                       (pDesc->dwEffectCount - 1) * sizeof(DSEFFECTMAP);
    if (m_pImageDesc) {
        dsound_free(m_pImageDesc);
        // @hack redundant: a clear that the allocation overwrites
        m_pImageDesc = 0;
    }
    m_pImageDesc =
        (DSEFFECTIMAGEDESC *)dsound_alloc(DSOUND_TAG_OBJECT, dwDescSize, TRUE);
    if (!m_pImageDesc) {
        return E_OUTOFMEMORY;
    }
    HRESULT hr = m_pDsp->AllocateScratch(pDesc->dwTotalScratchSize);
    if (FAILED(hr)) {
        return hr;
    }
    BYTE *pbCode = pbMemory + GP_CODE_OFFSET;
    // a key for each effect's code follows, encrypted with the fixed key
    DspKey *paKeys = (DspKey *)((BYTE *)pDesc + dwDescSize);
    DspKey FixedKey;
    dsp_fixed_key(&FixedKey);
    hr = dsp_decrypt(&FixedKey, paKeys, pDesc->dwEffectCount * sizeof(DspKey),
                     paKeys, 0);
    hr = HRESULT_FROM_WIN32(hr);
    if (FAILED(hr)) {
        return hr;
    }
    for (DWORD i = 0; i < pDesc->dwEffectCount; i++) {
        hr = dsp_decrypt(&paKeys[i], pbCode, pDesc->aEffectMaps[i].dwCodeSize,
                         pbCode, 0);
        hr = HRESULT_FROM_WIN32(hr);
        if (FAILED(hr)) {
            return hr;
        }
        pbCode += pDesc->aEffectMaps[i].dwCodeSize;
        // convert processor addresses to library addresses. the effects code
        // follows the boot image in program memory
        pDesc->aEffectMaps[i].lpvCodeSegment =
            (BYTE *)pDesc->aEffectMaps[i].lpvCodeSegment +
            m_pBootImage->dwSize + (DWORD)&MCPX_REG(PAPU_GPPMEM) -
            GP_CODE_OFFSET;
        pDesc->aEffectMaps[i].lpvYMemorySegment =
            (BYTE *)pDesc->aEffectMaps[i].lpvYMemorySegment +
            (DWORD)&MCPX_REG(PAPU_GPYMEM);
        pDesc->aEffectMaps[i].lpvStateSegment =
            (BYTE *)pDesc->aEffectMaps[i].lpvStateSegment +
            (DWORD)&MCPX_REG(PAPU_GPXMEM + GP_STATE_OFFSET) - GP_CODE_OFFSET -
            pCommand->dwStateStart * sizeof(DWORD);
        pDesc->aEffectMaps[i].lpvScratchSegment =
            (BYTE *)pDesc->aEffectMaps[i].lpvScratchSegment +
            (DWORD)m_pDsp->m_Scratch.pvBase - GP_SCRATCH_ADDRESS;
    }
    memcpy(m_pImageDesc, pDesc, dwDescSize);
    pCommand->dwCommand = DSP_COMMAND_LOADED;
    while (pCommand->dwCommand)
        ;
    return DS_OK;
}

HRESULT CMcpxGpDsp::GetEffectMap(DWORD dwEffectIndex, DSEFFECTMAP **ppMap)
{
    // @bug arithmetic: failed scratch allocation leaves dwEffectCount at zero.
    // subtracting one wraps, so every index passes. the returned map contains
    // zeros or lies beyond the description
    if (dwEffectIndex > m_pImageDesc->dwEffectCount - 1) {
        return DSERR_INVALIDCALL;
    }
    *ppMap = &m_pImageDesc->aEffectMaps[dwEffectIndex];
    return DS_OK;
}

void CMcpxGpDsp::CommitEffectData(DWORD dwAddress, DWORD dwSize)
{
    if (!dwSize) {
        dwAddress = m_dwDirtyStart;
        dwSize = m_dwDirtyLength;
        if (dwAddress == GP_DIRTY_NONE || !dwSize) {
            return;
        }
    }
    DspCommand *pCommand =
        (DspCommand *)((BYTE *)m_pDsp->m_pMemory->pvBase + GP_COMMAND_OFFSET);
    while (pCommand->dwCommand)
        ;
    pCommand->dwCommitStart = dwAddress / sizeof(DWORD) -
                              pCommand->dwStateStart -
                              GP_CODE_OFFSET / sizeof(DWORD);
    pCommand->dwCommitAddress = dwAddress;
    pCommand->dwCommitWords = dwSize / sizeof(DWORD);
    pCommand->dwCommand = DSP_COMMAND_COMMIT;
    m_dwDirtyLength = 0;
    m_dwDirtyStart = GP_DIRTY_NONE;
}

void CMcpxGpDsp::MapEncoderPages(const McpxMemoryBlock *paBlocks, DWORD dwCount)
{
    m_pDsp->MapBlocks(paBlocks, dwCount, &m_dwEncoderPagesAddress);
}

void CMcpxGpDsp::MapMixBinPage(const McpxMemoryBlock *paBlocks, DWORD dwCount)
{
    m_pDsp->MapBlocks(paBlocks, dwCount, &m_dwMixBinPageAddress);
}

CMcpxGpDsp::~CMcpxGpDsp()
{
    // @hack redundant: delete's test, and three clears that nothing reads
    if (m_pDsp) {
        delete m_pDsp;
        m_pDsp = 0;
    }
    if (m_pBootImage) {
        dsound_free(m_pBootImage);
        m_pBootImage = 0;
    }
    if (m_pImageDesc) {
        dsound_free(m_pImageDesc);
        m_pImageDesc = 0;
    }
}

HRESULT CMcpxGpDsp::LoadImage(const void *pvImageBuffer, DWORD dwImageSize,
                              DSEFFECTIMAGEDESC **ppImageDesc)
{
    const BYTE *pbImage = (const BYTE *)pvImageBuffer;
    const DspCommand *pImageCommand =
        (const DspCommand *)(pbImage + GP_COMMAND_OFFSET);
    DspCommand *pCommand =
        (DspCommand *)((BYTE *)m_pDsp->m_pMemory->pvBase + GP_COMMAND_OFFSET);
    memset(pCommand, 0, sizeof(DspCommand));
    pCommand->dwCommitStart = pImageCommand->dwCommitStart;
    pCommand->dwStateStart = pImageCommand->dwStateStart;
    pCommand->dwCommitAddress = pImageCommand->dwCommitAddress;
    pCommand->dwCommitWords = pImageCommand->dwCommitWords;
    pCommand->unk_14 = pImageCommand->unk_14;
    m_pDsp->Write(GP_CODE_OFFSET, pbImage + GP_CODE_OFFSET,
                  dwImageSize - GP_CODE_OFFSET);
    HRESULT hr = LoadEffects(pbImage);
    if (SUCCEEDED(hr)) {
        if (ppImageDesc) {
            *ppImageDesc = m_pImageDesc;
        }
        memcpy(&m_Command, pCommand, sizeof(DspCommand));
    }
    return hr;
}

HRESULT CMcpxGpDsp::SetEffectData(DWORD dwEffectIndex, DWORD dwOffset,
                                  const void *pvData, DWORD dwDataSize,
                                  DWORD dwApply)
{
    DSEFFECTMAP *pMap;
    HRESULT hr = GetEffectMap(dwEffectIndex, &pMap);
    if (FAILED(hr)) {
        return hr;
    }
    DspCommand *pCommand =
        (DspCommand *)((BYTE *)m_pDsp->m_pMemory->pvBase + GP_COMMAND_OFFSET);
    // back to the processor's address, the reverse of LoadEffects
    DWORD dwAddress = (DWORD)pMap->lpvStateSegment -
                      (DWORD)&MCPX_REG(PAPU_GPXMEM + GP_STATE_OFFSET) +
                      GP_CODE_OFFSET + pCommand->dwStateStart * sizeof(DWORD) +
                      dwOffset;
    m_pDsp->Write(dwAddress, pvData, dwDataSize);
    if (dwApply & DS3D_DEFERRED) {
        DWORD dwStart = m_dwDirtyStart;
        // dwDataSize becomes what the range grows by, any gap included
        if (dwStart != GP_DIRTY_NONE) {
            if (m_dwDirtyLength + dwStart < dwAddress) {
                dwDataSize += dwAddress - m_dwDirtyLength - dwStart;
            } else if (dwStart > dwAddress + dwDataSize) {
                dwDataSize = dwStart - dwAddress;
            }
            // @bug logic: for a write that overlaps the range, the overlap
            // counts twice, and the commit runs past the last byte written. the
            // library's own two writes lie apart
        }
        if (dwStart >= dwAddress) {
            dwStart = dwAddress;
        }
        m_dwDirtyLength += dwDataSize;
        m_dwDirtyStart = dwStart;
    } else {
        memcpy((BYTE *)pMap->lpvStateSegment + dwOffset, pvData, dwDataSize);
    }
    return DS_OK;
}

HRESULT CMcpxGpDsp::GetEffectData(DWORD dwEffectIndex, DWORD dwOffset,
                                  void *pvData, DWORD dwDataSize)
{
    DSEFFECTMAP *pMap;
    HRESULT hr = GetEffectMap(dwEffectIndex, &pMap);
    if (SUCCEEDED(hr)) {
        memcpy(pvData, (BYTE *)pMap->lpvStateSegment + dwOffset, dwDataSize);
        // @hack redundant: hr is DS_OK already
        hr = DS_OK;
    }
    return hr;
}
