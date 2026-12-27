// APU memory, processor and AC'97 setup and shutdown, including physical page
// enumeration for audio buffers

#include <dsound.h>
#include <stdlib.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "dsound/section.h"
#include "dsound/ac97.h"
#include "dsound/core.h"
#include "dsound/dsp.h"
#include "dsound/ep_dsp.h"
#include "dsound/gp_dsp.h"
#include "dsound/guard.h"
#include "dsound/heap.h"
#include "dsound/memory.h"
#include "dsound/ref_count.h"
#include "dsound/settings.h"
#include "dsound/voice.h"
#include "dsound/apu.h"

// the interrupts enabled, by PAPU_ISTS's bits. MCPX_INTERRUPT_ANY lets the APU
// interrupt at all. the library enables bit 7 too, and never looks for it
#define PAPU_IEN 0x1004
#define PAPU_IEN_FIRST                                                         \
    (MCPX_INTERRUPT_RESTART | MCPX_INTERRUPT_TRAP | MCPX_INTERRUPT_VOICES |    \
     0x80)
// the mode bits in PAPU_FECTL are 0 while the front end runs. the bits in
// PAPU_FECTL_TRAPS enable method traps
#define PAPU_FECTL_FEMETHMODE 0xe0
#define PAPU_FECTL_FEMETHMODE_HALTED 0x80
#define PAPU_FECTL_TRAPS 0x1007
// halted, and bit 3, whose meaning isn't known
#define PAPU_FECTL_FIRST (PAPU_FECTL_FEMETHMODE_HALTED | 0x8)
#define PAPU_FENADDR 0x115c // MCPX_BLOCK_NOTIFICATIONS' physical address
// the methods the front end must trap
#define PAPU_FETFORCE0 0x1500
#define PAPU_FETFORCE1 0x1504
#define PAPU_FETFORCE1_SE2FE_IDLE_VOICE 0x8000
// the setup engine's control. its mode's two bits are 0 while it is stopped
#define PAPU_SECTL 0x2000
#define PAPU_SECTL_XCNTMODE_LOW 0x8
#define PAPU_SECTL_XCNTMODE_HIGH 0x10
#define PAPU_SECTL_XCNTMODE (PAPU_SECTL_XCNTMODE_LOW | PAPU_SECTL_XCNTMODE_HIGH)
#define PAPU_SECTL_LOW_BITS 0x7
// the physical addresses of MCPX_BLOCK_VOICES, _SGES, _SSLS, _HRTF_TARGET and
// _HRTF_CURRENT, in turn
#define PAPU_VPVADDR 0x202c
#define PAPU_VPSGEADDR 0x2030
#define PAPU_VPSSLADDR 0x2034
#define PAPU_VPHTADDR 0x2038
#define PAPU_VPHCADDR 0x203c
// each signal processor output needs the physical address of its page table and
// the last page index. register 0x1148 also takes the last page index for the
// global processor
#define PAPU_GPFADDR 0x2044
#define PAPU_GPFMAXSGE 0x20d8
#define PAPU_EPFADDR 0x204c
#define PAPU_EPFMAXSGE 0x20e0
#define MCPX_FE_GP_OUTPUT_LAST_PAGE 0x1148
// the first, current and next hardware voice of an MCPX_LIST_
#define PAPU_TVL(list) (0x2054 + (list) * 0xc)
#define PAPU_CVL(list) (0x2058 + (list) * 0xc)
#define PAPU_NVL(list) (0x205c + (list) * 0xc)

// the method that signals notification 0 once the voice processor holds
#define MCPX_VP_NOTIFY 0x104
#define VP_NOTIFY_HELD 2
#define MCPX_VP_RUN 0x10c // 0 holds the voice processor, and 1 lets it run
// the four crosstalk mix bins, a byte each from the low byte
#define PIO_SET_HRTF_SUBMIXES 0x2c0
#define MIXBIN_BITS 0x1f
// the voice processor's output, by its first byte and its length in the pages
// that its own scatter-gather entries map. the last two methods map one of
// those entries, as PIO_SET_CURRENT_INBUF_SGE and
// PIO_SET_CURRENT_INBUF_SGE_OFFSET do
#define PIO_SET_OUTBUF_BA 0x1000
#define PIO_SET_OUTBUF_LEN 0x1004
#define PIO_SET_CURRENT_OUTBUF_SGE 0x1800
#define PIO_SET_CURRENT_OUTBUF_SGE_OFFSET 0x1808

// MCPX_BLOCK_GP_OUTPUT's pages, in the voice processor's output entries too
#define GP_OUTPUT_PAGES 2
#define GP_OUTPUT_BYTES (GP_OUTPUT_PAGES * PAGE_SIZE)
// block sizes in bytes. GP_PAGE_ENTRIES counts page table entries for memory,
// MapBlocks and scratch space
#define VP_SSL_BYTES 0x10000
#define VP_HRTF_BYTES 0x2000
#define GP_MEMORY_BYTES 0xc000 // the page table maps only the first 0x8000
#define GP_PAGE_ENTRIES 0x20c
// byte alignment for MCPX_BLOCK_NOTIFICATIONS and all subsequent blocks
#define MCPX_BLOCK_ALIGNMENT 0x4000
// the microseconds HoldVoiceProcessor gives the voice processor to hold
#define VP_HOLD_STALLS 667
#define CROSSTALK_PAIRS 4

// a register's word, for the two bits the library sets without the others
union ApuRegister {
    struct {
        DWORD fBit0 : 1;
        DWORD unk_0_1 : 2;
        DWORD fBit3 : 1;
        DWORD unk_0_4 : 28;
    };
    DWORD dw;
};

struct McpxBlockRequest {
    DWORD dwSize;
    DWORD dwAlignment;
};

extern const DSMIXBINVOLUMEPAIR crosstalk_mixbin_pairs[CROSSTALK_PAIRS];

DSMIXBINS crosstalk_mixbins = {
#include "dsound/apu_setup/crosstalk_mixbins.inc"
};

const DSMIXBINVOLUMEPAIR crosstalk_mixbin_pairs[CROSSTALK_PAIRS] = {
#include "dsound/apu_setup/crosstalk_mixbin_pairs.inc"
};

const DWORD encoder_fifo_sizes[EP_OUTPUTS] = {
#include "dsound/apu_setup/encoder_fifo_sizes.inc"
};

HRESULT CMcpxCore::InitializeVoiceProcessor()
{
    MCPX_VP_WAIT_BYTES(8 * sizeof(DWORD));
    for (DWORD i = 0; i < MCPX_HW_VOICES; i++) {
        // a voice's own number in dwPitchLink's low word puts it on no list
        MCPX_VOICES[i].dwPitchLink = i & 0xffff;
    }
    MCPX_REG(PAPU_VPVADDR) = apu_memory[MCPX_BLOCK_VOICES].dwPhysical;
    MCPX_REG(PAPU_VPHTADDR) = apu_memory[MCPX_BLOCK_HRTF_TARGET].dwPhysical;
    MCPX_REG(PAPU_VPHCADDR) = apu_memory[MCPX_BLOCK_HRTF_CURRENT].dwPhysical;
    MCPX_REG(PAPU_VPSGEADDR) = apu_memory[MCPX_BLOCK_SGES].dwPhysical;
    MCPX_REG(PAPU_VPSSLADDR) = apu_memory[MCPX_BLOCK_SSLS].dwPhysical;
    MCPX_REG(PAPU_FENADDR) = apu_memory[MCPX_BLOCK_NOTIFICATIONS].dwPhysical;
    MCPX_VP_REG(0x2a4) = 0xfff;
    MCPX_VP_REG(0x2b0) = 0xfff;
    MCPX_VP_REG(0x2a0) = 0xfff;
    MCPX_VP_REG(0x2a8) = 0xfff;
    MCPX_VP_REG(0x2ac) = 0xfff;
    MCPX_VP_REG(PIO_SET_CURRENT_INBUF_SGE) = MCPX_SGE_MIXBINS;
    MCPX_VP_REG(PIO_SET_CURRENT_INBUF_SGE_OFFSET) =
        apu_memory[MCPX_BLOCK_MIXBINS].dwPhysical;
    const DSMIXBINVOLUMEPAIR *pPairs = crosstalk_mixbins.lpMixBinVolumePairs;
    MCPX_VP_REG(PIO_SET_HRTF_SUBMIXES) =
        (pPairs[3].dwMixBin & MIXBIN_BITS) << 24 |
        (pPairs[2].dwMixBin & MIXBIN_BITS) << 16 |
        (pPairs[1].dwMixBin & MIXBIN_BITS) << 8 |
        (pPairs[0].dwMixBin & MIXBIN_BITS);
    return DS_OK;
}

HRESULT CMcpxCore::InitializeGlobalProcessor()
{
    MCPX_REG(PAPU_GPFADDR) = apu_memory[MCPX_BLOCK_GP_OUTPUT_PAGES].dwPhysical;
    MCPX_REG(0x3ff00) = 0;
    MCPX_REG(0x3ff04) = 0;
    DWORD dwLastPage = apu_memory[MCPX_BLOCK_GP_OUTPUT].dwSize / PAGE_SIZE - 1;
    MCPX_REG(PAPU_GPFMAXSGE) = dwLastPage;
    MCPX_REG(MCPX_FE_GP_OUTPUT_LAST_PAGE) = dwLastPage;
    MCPX_REG(PAPU_GPOFBASE(0)) = 0;
    MCPX_REG(PAPU_GPOFEND(0)) = GP_OUTPUT_BYTES;
    McpxPageEntry *paEntries =
        (McpxPageEntry *)apu_memory[MCPX_BLOCK_GP_OUTPUT_PAGES].pvBase;
    for (DWORD i = 0, dwOffset = 0; i < GP_OUTPUT_PAGES; i++, paEntries++) {
        DWORD dwPhysical =
            apu_memory[MCPX_BLOCK_GP_OUTPUT].dwPhysical + dwOffset;
        MCPX_VP_WAIT_BYTES(2 * sizeof(DWORD));
        dwOffset += PAGE_SIZE;
        MCPX_VP_REG(PIO_SET_CURRENT_OUTBUF_SGE) = i;
        MCPX_VP_REG(PIO_SET_CURRENT_OUTBUF_SGE_OFFSET) = dwPhysical;
        paEntries->dwPhysical = dwPhysical;
        paEntries->dwFlags = 0;
    }
    MCPX_VP_WAIT_BYTES(2 * sizeof(DWORD));
    // @hack redundant: both branches of if ((DWORD)this & 0x2000) make the same
    // two register writes. neither write needs the test
    if ((DWORD)this & 0x2000) {
        MCPX_VP_REG(PIO_SET_OUTBUF_BA) = 0;
        MCPX_VP_REG(PIO_SET_OUTBUF_LEN) = GP_OUTPUT_BYTES;
    } else {
        MCPX_VP_REG(PIO_SET_OUTBUF_BA) = 0;
        MCPX_VP_REG(PIO_SET_OUTBUF_LEN) = GP_OUTPUT_BYTES;
    }
    HRESULT hr = DS_OK;
    if (!m_pGpDsp) {
        m_pGpDsp = new CMcpxGpDsp;
        hr = m_pGpDsp ? DS_OK : E_OUTOFMEMORY;
        if (SUCCEEDED(hr)) {
            m_pGpDsp->Initialize();
        }
    }
    MCPX_REG(PAPU_GPRST) = DSP_HELD;
    // @bug uninitialized: the register's other bits are whatever the stack
    // held, which in the game is the object's own address
    ApuRegister reg;
    reg.fBit3 = 0;
    reg.fBit0 = 1;
    MCPX_REG(0x3ff10) = reg.dw;
    MCPX_REG(0x3ff14) = 0xff;
    MCPX_REG(PAPU_GPOFCUR(0)) = MCPX_REG(PAPU_GPOFBASE(0));
    MCPX_REG(PAPU_GPOFCUR(1)) = MCPX_REG(PAPU_GPOFBASE(1));
    MCPX_REG(PAPU_GPOFCUR(2)) = MCPX_REG(PAPU_GPOFBASE(2));
    MCPX_REG(PAPU_GPOFCUR(3)) = MCPX_REG(PAPU_GPOFBASE(3));
    MCPX_REG(PAPU_GPRST) = DSP_RUN;
    return hr;
}

HRESULT CMcpxCore::InitializeEncodeProcessor()
{
    HRESULT hr = DS_OK;
    MCPX_REG(PAPU_EPRST) = DSP_HELD;
    BOOL fCreate = !m_pEpDsp;
    if (fCreate) {
        m_pEpDsp = new CMcpxEpDsp;
        hr = m_pEpDsp ? DS_OK : E_OUTOFMEMORY;
        if (SUCCEEDED(hr)) {
            m_pEpDsp->Initialize(m_pGpDsp);
        }
    }
    MCPX_REG(PAPU_EPFADDR) = apu_memory[MCPX_BLOCK_EP_OUTPUT_PAGES].dwPhysical;
    MCPX_REG(0x5ff00) = 0;
    MCPX_REG(0x5ff04) = 0;
    MCPX_REG(PAPU_EPFMAXSGE) =
        apu_memory[MCPX_BLOCK_EP_OUTPUT].dwSize / PAGE_SIZE - 1;
    McpxPageEntry *paEntries =
        (McpxPageEntry *)apu_memory[MCPX_BLOCK_EP_OUTPUT_PAGES].pvBase;
    DWORD dwPage = 0;
    for (DWORD i = 0; i < EP_OUTPUTS; i++) {
        DWORD j;
        for (j = 0; j < encoder_fifo_sizes[i] / PAGE_SIZE; j++) {
            paEntries[dwPage + j].dwPhysical =
                apu_memory[MCPX_BLOCK_EP_OUTPUT].dwPhysical +
                (dwPage + j) * PAGE_SIZE;
            paEntries[dwPage + j].dwFlags = 0;
        }
        MCPX_REG(PAPU_EPOFBASE(i)) = dwPage * PAGE_SIZE;
        MCPX_REG(PAPU_EPOFEND(i)) = dwPage * PAGE_SIZE + encoder_fifo_sizes[i];
        dwPage += j;
    }
    if (SUCCEEDED(hr) && fCreate) {
        m_pEpDsp->SetAnalogOutput(EP_ANALOG, encoder_fifo_sizes[EP_ANALOG]);
        m_pEpDsp->SetDigitalOutput(EP_DIGITAL, encoder_fifo_sizes[EP_DIGITAL]);
        m_pGpDsp->MapMixBinPage(&apu_memory[MCPX_BLOCK_MIXBINS], 1);
        if ((speaker_config & SPEAKER_LAYOUT) != DSSPEAKER_SURROUND &&
            !(speaker_config & DSSPEAKER_ENABLE_AC3)) {
            McpxEpCommand *pCommand = m_pEpDsp->GetCommand();
            pCommand->unk_4 = 0;
            pCommand->unk_8 = 0;
            pCommand->dwDownmix =
                (speaker_config & SPEAKER_LAYOUT) == DSSPEAKER_MONO
                    ? EP_DOWNMIX_MONO
                    : EP_DOWNMIX_STEREO;
        }
    }
    MCPX_REG(0x5ff5c) = 0;
    MCPX_REG(0x5ff10) = 1;
    MCPX_REG(0x5ff14) = 0xffffffff;
    MCPX_REG(PAPU_EPRST) = DSP_RUN;
    return hr;
}

HRESULT CMcpxCore::InitializeAc97()
{
    DWORD dwPhysical = apu_memory[MCPX_BLOCK_EP_OUTPUT].dwPhysical;
    HRESULT hr = m_Ac97.Initialize(AC97_DEVICE_IN_INTERRUPT);
    if (SUCCEEDED(hr)) {
        hr = m_Ac97.CreateChannel(AC97_CHANNEL_ANALOG, 0);
    }
    if (SUCCEEDED(hr)) {
        hr = m_Ac97.m_apChannels[AC97_CHANNEL_ANALOG]->Initialize(0, 0, 0);
    }
    if (SUCCEEDED(hr)) {
        m_Ac97.m_apChannels[AC97_CHANNEL_ANALOG]->AddBuffer(
            dwPhysical, encoder_fifo_sizes[EP_ANALOG]);
        hr = m_Ac97.CreateChannel(AC97_CHANNEL_SPDIF, 0);
    }
    if (SUCCEEDED(hr)) {
        hr = m_Ac97.m_apChannels[AC97_CHANNEL_SPDIF]->Initialize(0, 0, 0);
    }
    if (SUCCEEDED(hr)) {
        if (speaker_config & DSSPEAKER_ENABLE_AC3) {
            m_Ac97.m_apChannels[AC97_CHANNEL_SPDIF]->AddBuffer(
                dwPhysical + encoder_fifo_sizes[EP_ANALOG],
                encoder_fifo_sizes[EP_DIGITAL]);
            m_Ac97.m_apChannels[AC97_CHANNEL_SPDIF]->SetSpdifControl(
                AC97_SPDIF_AC3);
        } else {
            m_Ac97.m_apChannels[AC97_CHANNEL_SPDIF]->AddBuffer(
                dwPhysical, encoder_fifo_sizes[EP_ANALOG]);
            m_Ac97.m_apChannels[AC97_CHANNEL_SPDIF]->SetSpdifControl(
                AC97_SPDIF_PCM);
        }
    }
    return hr;
}

void CMcpxCore::EnableInterrupts(BOOL fEnable)
{
    AutoIrql irql;
    ApuRegister reg;
    reg.dw = MCPX_REG(PAPU_IEN);
    reg.fBit0 = fEnable != 0;
    MCPX_REG(PAPU_IEN) = reg.dw;
}

void CMcpxCore::SetRegister1510(BOOL fSet)
{
    AutoIrql irql;
    ApuRegister reg;
    reg.dw = MCPX_REG(0x1510);
    reg.fBit0 = fSet != 0;
    MCPX_REG(0x1510) = reg.dw;
}

void CMcpxCore::SetFrontEndMode(McpxFrontEndMode eMode)
{
    AutoIrql irql;
    DWORD dw = MCPX_REG(PAPU_FECTL);
    switch (eMode) {
    case FRONT_END_HALT:
        dw = (dw & ~PAPU_FECTL_FEMETHMODE) | PAPU_FECTL_FEMETHMODE_HALTED;
        break;
    case FRONT_END_RUN:
        dw &= ~PAPU_FECTL_FEMETHMODE;
        break;
    case FRONT_END_TRAP:
        dw |= PAPU_FECTL_TRAPS;
        break;
    case FRONT_END_NO_TRAP:
        dw &= ~PAPU_FECTL_TRAPS;
        break;
    }
    MCPX_REG(PAPU_FECTL) = dw;
}

void CMcpxCore::SetSetupEngineMode(McpxSetupEngineMode eMode)
{
    AutoIrql irql;
    DWORD dw = MCPX_REG(PAPU_SECTL);
    switch (eMode) {
    case SETUP_ENGINE_STOP:
        dw &= ~PAPU_SECTL_XCNTMODE;
        break;
    case SETUP_ENGINE_RUN:
        dw = (dw & ~PAPU_SECTL_XCNTMODE_HIGH) | PAPU_SECTL_XCNTMODE_LOW;
        break;
    case SETUP_ENGINE_MODE_2:
        dw = (dw & ~PAPU_SECTL_XCNTMODE_LOW) | PAPU_SECTL_XCNTMODE_HIGH;
        break;
    case SETUP_ENGINE_MODE_3:
        dw |= PAPU_SECTL_XCNTMODE;
        break;
    case SETUP_ENGINE_LOW_BITS_SET:
        dw |= PAPU_SECTL_LOW_BITS;
        break;
    case SETUP_ENGINE_LOW_BITS_CLEAR:
        dw &= ~PAPU_SECTL_LOW_BITS;
        break;
    }
    MCPX_REG(PAPU_SECTL) = dw;
}

// return the physical address of pvBuffer. pdwOffset receives the byte offset
// within the page. pdwContiguous receives the number of physically contiguous
// bytes starting at pvBuffer, up to dwSize. either output pointer may be null
ULONG dsound_physical_address(void *pvBuffer, DWORD dwSize, DWORD *pdwOffset,
                              DWORD *pdwContiguous)
{
    ULONG ulPhysical = MmGetPhysicalAddress(pvBuffer);
    DWORD dwOffset = (DWORD)pvBuffer & (PAGE_SIZE - 1);
    if (pdwOffset) {
        *pdwOffset = dwOffset;
    }
    if (pdwContiguous) {
        DWORD dwContiguous;
        for (dwContiguous = PAGE_SIZE - dwOffset; dwContiguous < dwSize;
             dwContiguous += PAGE_SIZE) {
            if (ulPhysical + dwContiguous !=
                MmGetPhysicalAddress((BYTE *)pvBuffer + dwContiguous)) {
                break;
            }
        }
        *pdwContiguous = __min(dwContiguous, dwSize);
    }
    return ulPhysical;
}

ULONG dsound_next_physical_page(void **ppvBuffer, DWORD *pdwSize,
                                DWORD *pdwLength)
{
    DWORD dwOffset;
    ULONG ulPhysical =
        dsound_physical_address(*ppvBuffer, *pdwSize, &dwOffset, 0);
    DWORD dwLength = __min(PAGE_SIZE - dwOffset, *pdwSize);
    *ppvBuffer = (BYTE *)*ppvBuffer + dwLength;
    *pdwSize -= dwLength;
    if (pdwLength) {
        *pdwLength = dwLength;
    }
    return ulPhysical;
}

// allocate pBlock's dwSize bytes, zeroed, at a multiple of dwAlignment. it
// fails with E_OUTOFMEMORY, and leaves pBlock->pvBase null
HRESULT dsound_allocate_block(McpxMemoryBlock *pBlock, DWORD dwAlignment,
                              DWORD dwProtect)
{
    pBlock->pvBase =
        dsound_contiguous_alloc(pBlock->dwSize, dwAlignment, dwProtect, TRUE);
    HRESULT hr = pBlock->pvBase ? DS_OK : E_OUTOFMEMORY;
    if (SUCCEEDED(hr)) {
        pBlock->dwPhysical = MmGetPhysicalAddress(pBlock->pvBase);
    }
    return hr;
}

void CMcpxCore::InitializeSetupEngine()
{
    static const DWORD dwWords = encoder_fifo_sizes[EP_ANALOG] / sizeof(DWORD);
    MCPX_REG(0x2008) = dwWords;
    MCPX_REG(PAPU_XGSCNT) = 0;
    MCPX_REG(0x2010) = dwWords;
    MCPX_REG(0x2014) = dwWords / 2;
    MCPX_REG(0x2018) = dwWords - 1;
    MCPX_REG(0x201c) = 0;
    MCPX_REG(0x2020) = 0x600;
    MCPX_REG(0x2024) = 0x100;
    MCPX_REG(0x2028) = 0x100;
    MCPX_REG(PAPU_EPOFCUR(EP_ANALOG)) = EP_ANALOG_LEAD;
    MCPX_REG(PAPU_EPOFCUR(EP_DIGITAL)) =
        encoder_fifo_sizes[EP_ANALOG] + EP_DIGITAL_LEAD;
}

HRESULT CMcpxCore::InitializeProcessors()
{
    HRESULT hr = InitializeGlobalProcessor();
    if (SUCCEEDED(hr)) {
        hr = InitializeEncodeProcessor();
    }
    if (SUCCEEDED(hr)) {
        KeStallExecutionProcessor(DSP_START_MICROSECONDS);
    }
    return hr;
}

CMcpxCore::CMcpxCore(CDirectSoundSettings *pSettings)
{
    m_pSettings = (CDirectSoundSettings *)dsound_add_ref(pSettings);
}

CMcpxCore::~CMcpxCore()
{
    // @hack redundant: the managers tested, which delete does itself, and all
    // four pointers cleared, which nothing reads again
    if (m_pGpDsp) {
        delete m_pGpDsp;
        m_pGpDsp = 0;
    }
    if (m_pEpDsp) {
        delete m_pEpDsp;
        m_pEpDsp = 0;
    }
    for (DWORD i = 0; i < MCPX_BLOCKS; i++) {
        if (apu_memory[i].fOwned) {
            if (apu_memory[i].pvBase) {
                dsound_contiguous_free(apu_memory[i].pvBase);
                apu_memory[i].pvBase = 0;
            }
        } else {
            apu_memory[i].pvBase = 0;
        }
        apu_memory[i].dwPhysical = 0;
        apu_memory[i].dwSize = 0;
    }
    RELEASE(m_pSettings);
    RELEASE(m_pSlopHeap);
}

HRESULT CMcpxCore::InitializeRegisters()
{
    MCPX_REG(PAPU_IEN) = PAPU_IEN_FIRST;
    MCPX_REG(PAPU_FECTL) = PAPU_FECTL_FIRST;
    MCPX_REG(PAPU_SECTL) = 0;
    MCPX_REG(PAPU_FETFORCE0) = 0;
    MCPX_REG(PAPU_FETFORCE1) = PAPU_FETFORCE1_SE2FE_IDLE_VOICE;
    MCPX_REG(0x1508) = 0x800040;
    MCPX_REG(0x150c) = 0;
    InitializeSetupEngine();
    MCPX_REG(0x1104) = 0xff;
    MCPX_REG(0x1108) = 0x3f;
    MCPX_REG(0x111c) = 0x7f;
    MCPX_REG(0x1124) = 0x1fff;
    MCPX_REG(0x1138) = 0x7ff;
    MCPX_REG(0x1158) = 0x20;
    MCPX_REG(0x112c) = 0;
    MCPX_REG(0x1130) = 0x8000000;
    MCPX_REG(0x1140) = 0;
    MCPX_REG(0x1144) = 0x8000000;
    MCPX_REG(0x1150) = 0;
    MCPX_REG(0x1154) = 0x8000000;
    SetRegister1510(FALSE);
    SetFrontEndMode(FRONT_END_RUN);
    SetFrontEndMode(FRONT_END_TRAP);
    SetSetupEngineMode(SETUP_ENGINE_LOW_BITS_SET);
    return DS_OK;
}

HRESULT CMcpxCore::AllocateMemory()
{
    HRESULT hr = DS_OK;
    McpxBlockRequest aRequests[MCPX_BLOCKS];
    aRequests[MCPX_BLOCK_GP_OUTPUT].dwSize = GP_OUTPUT_BYTES;
    aRequests[MCPX_BLOCK_GP_OUTPUT].dwAlignment = PAGE_SIZE;
    DWORD dwEncoderOutput = 0;
    for (DWORD i = 0; i < EP_OUTPUTS; i++) {
        dwEncoderOutput += encoder_fifo_sizes[i];
    }
    aRequests[MCPX_BLOCK_EP_OUTPUT].dwSize = dwEncoderOutput;
    aRequests[MCPX_BLOCK_EP_OUTPUT].dwAlignment = PAGE_SIZE;
    aRequests[MCPX_BLOCK_FENCE].dwSize = sizeof(DWORD);
    aRequests[MCPX_BLOCK_FENCE].dwAlignment = PAGE_SIZE;
    aRequests[MCPX_BLOCK_VOICES].dwSize =
        MCPX_HW_VOICES * sizeof(McpxHardwareVoice);
    aRequests[MCPX_BLOCK_VOICES].dwAlignment =
        MCPX_HW_VOICES * sizeof(McpxHardwareVoice);
    aRequests[MCPX_BLOCK_NOTIFICATIONS].dwSize =
        (VOICE_FIRST_NOTIFICATION + MCPX_HW_VOICES * VOICE_NOTIFICATIONS) *
        sizeof(McpxNotification);
    aRequests[MCPX_BLOCK_NOTIFICATIONS].dwAlignment = MCPX_BLOCK_ALIGNMENT;
    aRequests[MCPX_BLOCK_SGES].dwSize = MCPX_SGES * sizeof(McpxPageEntry);
    aRequests[MCPX_BLOCK_SGES].dwAlignment = MCPX_BLOCK_ALIGNMENT;
    aRequests[MCPX_BLOCK_SSLS].dwSize = VP_SSL_BYTES;
    aRequests[MCPX_BLOCK_SSLS].dwAlignment = MCPX_BLOCK_ALIGNMENT;
    aRequests[MCPX_BLOCK_HRTF_TARGET].dwSize = VP_HRTF_BYTES;
    aRequests[MCPX_BLOCK_HRTF_TARGET].dwAlignment = MCPX_BLOCK_ALIGNMENT;
    aRequests[MCPX_BLOCK_HRTF_CURRENT].dwSize = VP_HRTF_BYTES;
    aRequests[MCPX_BLOCK_HRTF_CURRENT].dwAlignment = MCPX_BLOCK_ALIGNMENT;
    aRequests[MCPX_BLOCK_GP_OUTPUT_PAGES].dwSize =
        GP_OUTPUT_PAGES * sizeof(McpxPageEntry);
    aRequests[MCPX_BLOCK_GP_OUTPUT_PAGES].dwAlignment = MCPX_BLOCK_ALIGNMENT;
    aRequests[MCPX_BLOCK_EP_OUTPUT_PAGES].dwSize =
        dwEncoderOutput / PAGE_SIZE * sizeof(McpxPageEntry);
    aRequests[MCPX_BLOCK_EP_OUTPUT_PAGES].dwAlignment = MCPX_BLOCK_ALIGNMENT;
    aRequests[MCPX_BLOCK_MIXBINS].dwSize = PAGE_SIZE;
    aRequests[MCPX_BLOCK_MIXBINS].dwAlignment = MCPX_BLOCK_ALIGNMENT;
    aRequests[MCPX_BLOCK_GP_MEMORY].dwSize = GP_MEMORY_BYTES;
    aRequests[MCPX_BLOCK_GP_MEMORY].dwAlignment = MCPX_BLOCK_ALIGNMENT;
    aRequests[MCPX_BLOCK_GP_PAGES].dwSize =
        GP_PAGE_ENTRIES * sizeof(McpxPageEntry);
    aRequests[MCPX_BLOCK_GP_PAGES].dwAlignment = MCPX_BLOCK_ALIGNMENT;
    // count whole pages of encoder memory, add one page even for an exact
    // multiple of PAGE_SIZE, then add EP_SHARED_PAGES
    DWORD dwEncoderMemory =
        (dsound_ep_memory_size() / PAGE_SIZE + 1 + EP_SHARED_PAGES) * PAGE_SIZE;
    aRequests[MCPX_BLOCK_EP_MEMORY].dwSize = dwEncoderMemory;
    aRequests[MCPX_BLOCK_EP_MEMORY].dwAlignment = MCPX_BLOCK_ALIGNMENT;
    aRequests[MCPX_BLOCK_EP_PAGES].dwSize =
        dwEncoderMemory / PAGE_SIZE * sizeof(McpxPageEntry);
    aRequests[MCPX_BLOCK_EP_PAGES].dwAlignment = MCPX_BLOCK_ALIGNMENT;
    if (dsound_slop_heap) {
        m_pSlopHeap = (CSlopHeap *)dsound_add_ref(dsound_slop_heap);
    } else {
        m_pSlopHeap = new CSlopHeap;
        hr = m_pSlopHeap ? DS_OK : E_OUTOFMEMORY;
    }
    for (DWORD i = 0; i < MCPX_BLOCKS && SUCCEEDED(hr); i++) {
        apu_memory[i].dwSize = aRequests[i].dwSize;
        hr = dsound_allocate_block(&apu_memory[i], aRequests[i].dwAlignment,
                                   PAGE_READWRITE);
        if (SUCCEEDED(hr)) {
            apu_memory[i].fOwned = !m_pSlopHeap->AddMemory(
                apu_memory[i].pvBase,
                (apu_memory[i].dwSize + PAGE_SIZE - 1) / PAGE_SIZE * PAGE_SIZE,
                apu_memory[i].dwSize);
        }
    }
    return hr;
}

BOOL CMcpxCore::HoldVoiceProcessor(BOOL fHold)
{
    DWORD dwStalls = VP_HOLD_STALLS;
    CMcpxNotifier notifier;
    AutoIrql irql;
    if (fHold) {
        fHold = FALSE;
        if (!(MCPX_REG(PAPU_FECTL) & PAPU_FECTL_FEMETHMODE) &&
            0 != (MCPX_REG(PAPU_SECTL) & PAPU_SECTL_XCNTMODE)) {
            fHold = TRUE;
            MCPX_VP_WAIT_BYTES(sizeof(DWORD));
            MCPX_VP_REG(MCPX_VP_RUN) = 0;
            if (apu_memory[MCPX_BLOCK_NOTIFICATIONS].pvBase) {
                notifier.m_paNotifications =
                    (McpxNotification *)apu_memory[MCPX_BLOCK_NOTIFICATIONS]
                        .pvBase;
                notifier.m_dwCount = 1;
                notifier.Reset();
                MCPX_VP_REG(MCPX_VP_NOTIFY) = VP_NOTIFY_HELD;
                while (!notifier.IsSignaled(0)) {
                    KeStallExecutionProcessor(1);
                    if (!dwStalls--) {
                        break;
                    }
                }
                notifier.Reset();
            } else {
                KeStallExecutionProcessor(dwStalls);
            }
        }
    } else {
        MCPX_VP_WAIT_BYTES(sizeof(DWORD));
        MCPX_VP_REG(MCPX_VP_RUN) = 1;
    }
    return fHold;
}

void CMcpxCore::Reset()
{
    HoldVoiceProcessor(TRUE);
    EnableInterrupts(FALSE);
    SetRegister1510(TRUE);
    SetFrontEndMode(FRONT_END_HALT);
    SetSetupEngineMode(SETUP_ENGINE_STOP);
    MCPX_REG(PAPU_TVL(MCPX_LIST_2D)) = MCPX_NO_VOICE;
    MCPX_REG(PAPU_TVL(MCPX_LIST_3D)) = MCPX_NO_VOICE;
    MCPX_REG(PAPU_TVL(MCPX_LIST_MIX)) = MCPX_NO_VOICE;
    MCPX_REG(PAPU_CVL(MCPX_LIST_2D)) = MCPX_NO_VOICE;
    MCPX_REG(PAPU_CVL(MCPX_LIST_3D)) = MCPX_NO_VOICE;
    MCPX_REG(PAPU_CVL(MCPX_LIST_MIX)) = MCPX_NO_VOICE;
    MCPX_REG(PAPU_NVL(MCPX_LIST_2D)) = MCPX_NO_VOICE;
    MCPX_REG(PAPU_NVL(MCPX_LIST_3D)) = MCPX_NO_VOICE;
    MCPX_REG(PAPU_NVL(MCPX_LIST_MIX)) = MCPX_NO_VOICE;
    MCPX_REG(PAPU_GPRST) = DSP_OFF;
    MCPX_REG(PAPU_EPRST) = DSP_HELD;
    m_Ac97.Terminate();
}

HRESULT CMcpxCore::Initialize()
{
    Reset();
    HRESULT hr = AllocateMemory();
    if (SUCCEEDED(hr)) {
        hr = InitializeRegisters();
    }
    if (SUCCEEDED(hr)) {
        hr = InitializeVoiceProcessor();
    }
    if (SUCCEEDED(hr)) {
        hr = InitializeAc97();
    }
    if (SUCCEEDED(hr)) {
        hr = InitializeProcessors();
    }
    if (SUCCEEDED(hr)) {
        SetSetupEngineMode(SETUP_ENGINE_RUN);
        m_Ac97.m_apChannels[AC97_CHANNEL_SPDIF]->Start(AC97_KEEP_PLACE);
        m_Ac97.m_apChannels[AC97_CHANNEL_ANALOG]->Start(AC97_KEEP_PLACE);
    }
    return hr;
}
