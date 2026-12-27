// hardware voice allocation and scheduling, APU interrupts, deferred calls,
// voice events, listener reverb and headroom

#include <d3d8types.h>
#include <dsound.h>
#include <float.h>
#include <stddef.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "dsound/section.h"
#include "dsound/ac97.h"
#include "dsound/apu.h"
#include "dsound/arithmetic.h"
#include "dsound/core.h"
#include "dsound/ds3d.h"
#include "dsound/gp_dsp.h"
#include "dsound/guard.h"
#include "dsound/heap.h"
#include "dsound/list.h"
#include "dsound/reverb.h"
#include "dsound/settings.h"
#include "dsound/voice.h"

// the interrupt's status. writing a bit back acknowledges it
#define PAPU_ISTS 0x1000
#define PAPU_ISTS_ALL 0xffffffff
// the method the front end trapped, and its parameter
#define PAPU_FEDECMETH 0x1300
#define PAPU_FEDECPARAM 0x1304
// front end trap reason mask in PAPU_FECTL and the code for a trap requested
// by the library
#define PAPU_FECTL_FETRAPREASON 0xf00
#define PAPU_FECTL_FETRAPREASON_REQUESTED 0xf00
// the front end writes PAPU_FEMEMDATA to the physical address in
// PAPU_FEMEMADDR, once it has done what it was given before
#define PAPU_FEMEMADDR 0x1324
#define PAPU_FEMEMDATA 0x1334

// the methods that set a headroom: each mix bin's, a word apart, and the
// HRTF's. each takes the MCPX_HEADROOM_BITS
#define PIO_SET_SUBMIX_HEADROOM 0x200
#define PIO_SET_HRTF_HEADROOM 0x280
#define MCPX_HEADROOM_BITS 0x7

#define MCPX_BUS_LEVEL 5 // the interrupt's
// maximum number of one-microsecond stalls in SynchronizeFrontEnd
#define FENCE_STALLS 100
// encoder program memory address and the value ServiceWork expects there
#define EP_CHECK 0x5a018
#define EP_CHECK_VALUE 0xcccccc

DWORD dsp_reset_count;

ULONG free_2d_voice_count;

ULONG free_3d_voice_count;

DWORD encoder_restart_count;

KINTERRUPT apu_interrupt;

McpxMemoryBlock apu_memory[MCPX_BLOCKS];

#ifdef NGB_ARM64
volatile DWORD *ep_check_word; // no encoder runs
#else
volatile DWORD *ep_check_word = &MCPX_REG(EP_CHECK);
#endif

void dsound_list_move_tail(LIST_ENTRY *pListHead, LIST_ENTRY *pEntry)
{
    // @hack spelling: write the links in this order instead of using
    // RemoveEntryList followed by InsertTailList
    pEntry->Flink->Blink = pEntry->Blink;
    pEntry->Blink->Flink = pEntry->Flink;
    pEntry->Flink = pListHead;
    pEntry->Blink = pListHead->Blink;
    pListHead->Blink = pEntry;
    pEntry->Blink->Flink = pEntry;
}

CMcpxApu::CMcpxApu(CDirectSoundSettings *pSettings)
    : CMcpxCore(pSettings), m_pdwFree2dVoices(&free_2d_voice_count),
      m_pdwFree3dVoices(&free_3d_voice_count)
{
    for (DWORD i = 0; i < MCPX_LISTS; i++) {
        InitializeListHead(&m_alstVoices[i]);
    }
    InitializeListHead(&m_lstWork);
    InitializeListHead(&m_lstTimers);
    InitializeListHead(&m_lstPending);
    *m_pdwFree2dVoices = MCPX_HW_VOICES - MCPX_3D_HW_VOICES;
    *m_pdwFree3dVoices = MCPX_3D_HW_VOICES;
}

void CMcpxApu::Shutdown()
{
    AutoIrql irql;
    m_dwBusy++;
    for (DWORD i = 0; i < MCPX_LISTS; i++) {
        for (LIST_ENTRY *pEntry = m_alstVoices[i].Flink;
             pEntry != &m_alstVoices[i]; pEntry = pEntry->Flink) {
            CONTAINING_RECORD(pEntry, CMcpxVoice, m_leApu)->Stop(FALSE);
        }
    }
    m_dwBusy--;
    CMcpxCore::Reset();
}

HRESULT CMcpxApu::AllocateVoices(CMcpxVoice *pVoice)
{
    AutoIrql irql;
    HRESULT hr;
    DWORD *pdwFree;
    WORD wFirst;
    m_dwBusy++;
    if (pVoice->m_pSettings->m_dwFlags & VOICE_3D) {
        pdwFree = m_pdwFree3dVoices;
        wFirst = 0;
    } else {
        pdwFree = m_pdwFree2dVoices;
        wFirst = MCPX_3D_HW_VOICES;
    }
    if (pVoice->m_bVoiceCount <= *pdwFree) {
        *pdwFree -= pVoice->m_bVoiceCount;
        BYTE i = 0;
        for (WORD wVoice = wFirst; i < pVoice->m_bVoiceCount; wVoice++) {
            if (!m_apVoices[wVoice]) {
                pVoice->m_awVoices[i] = wVoice;
                m_apVoices[wVoice] = pVoice;
                i++;
            }
        }
        hr = DS_OK;
    } else {
        hr = DSERR_INVALIDCALL;
    }
    m_dwBusy--;
    return hr;
}

void CMcpxApu::FreeVoices(CMcpxVoice *pVoice)
{
    AutoIrql irql;
    m_dwBusy++;
    for (WORD i = 0; i < pVoice->m_bVoiceCount; i++) {
        DWORD dwVoice = pVoice->m_awVoices[i];
        pVoice->m_awVoices[i] = MCPX_NO_VOICE;
        m_apVoices[dwVoice] = 0;
        if (dwVoice < MCPX_3D_HW_VOICES) {
            (*m_pdwFree3dVoices)++;
        } else {
            (*m_pdwFree2dVoices)++;
        }
    }
    m_dwBusy--;
}

void CMcpxApu::SynchronizeFrontEnd()
{
    static DWORD dwCount;
    // the front end writes the fence
    volatile DWORD *pdwFence =
        (volatile DWORD *)apu_memory[MCPX_BLOCK_FENCE].pvBase;
    DWORD dwTries = FENCE_STALLS;
    // start from the new count's complement, so that only the front end's write
    // ends the wait
    *pdwFence = ~++dwCount;
    CMcpxCore::SetRegister1510(TRUE);
    MCPX_REG(PAPU_FEMEMADDR) = apu_memory[MCPX_BLOCK_FENCE].dwPhysical;
    MCPX_REG(PAPU_FEMEMDATA) = dwCount;
    CMcpxCore::SetRegister1510(FALSE);
    while (*pdwFence != dwCount && dwTries--) {
        KeStallExecutionProcessor(1);
    }
}

void CMcpxApu::ServiceVoices()
{
    LIST_ENTRY *pEntry;
    SynchronizeFrontEnd();
    // a voice may take itself off its list in its turn. its entry then links to
    // itself, and the walk starts the list again
    for (DWORD i = 0; i < MCPX_LISTS; i++) {
        pEntry = m_alstVoices[i].Flink;
        while (pEntry != &m_alstVoices[i]) {
            CONTAINING_RECORD(pEntry, CMcpxVoice, m_leApu)->ServiceVoice();
            m_dwBusy++;
            if (pEntry->Flink != pEntry) {
                pEntry = pEntry->Flink;
            } else {
                pEntry = m_alstVoices[i].Flink;
            }
            m_dwBusy--;
        }
    }
    // @hack spelling: test pEntry twice instead of breaking out of the loop
    // when pEntry is the list head
    do {
        m_dwBusy++;
        pEntry = dsound_list_remove(m_lstWork.Flink);
        m_dwBusy--;
        if (&m_lstWork != pEntry) {
            CONTAINING_RECORD(pEntry, CMcpxVoice, m_leWork)->ServiceVoice();
        }
    } while (&m_lstWork != pEntry);
}

BOOLEAN __stdcall CMcpxApu::CollectInterrupts(void *pvContext)
{
    CMcpxApu *pThis = (CMcpxApu *)pvContext;
    pThis->m_dwInterrupts |= InterlockedExchange(&pThis->m_lInterrupts, 0);
    return TRUE;
}

void CMcpxApu::RestartEncoder()
{
    encoder_restart_count++;
    CMcpxCore::SetSetupEngineMode(SETUP_ENGINE_STOP);
    if (m_Ac97.m_apChannels[AC97_CHANNEL_ANALOG]) {
        m_Ac97.m_apChannels[AC97_CHANNEL_ANALOG]->ResetBusMaster();
    }
    if (m_Ac97.m_apChannels[AC97_CHANNEL_SPDIF]) {
        m_Ac97.m_apChannels[AC97_CHANNEL_SPDIF]->ResetBusMaster();
    }
    CMcpxCore::InitializeSetupEngine();
    MCPX_REG(PAPU_EPRST) = DSP_HELD;
    CMcpxCore::InitializeEncodeProcessor();
    if (m_Ac97.m_apChannels[AC97_CHANNEL_ANALOG]) {
        m_Ac97.m_apChannels[AC97_CHANNEL_ANALOG]->Start(AC97_KEEP_PLACE);
    }
    if (m_Ac97.m_apChannels[AC97_CHANNEL_SPDIF]) {
        m_Ac97.m_apChannels[AC97_CHANNEL_SPDIF]->Start(AC97_KEEP_PLACE);
    }
    CMcpxCore::SetSetupEngineMode(SETUP_ENGINE_RUN);
}

void CMcpxApu::ResetProcessors()
{
    dsp_reset_count++;
    m_Ac97.m_apChannels[AC97_CHANNEL_SPDIF]->ResetBusMaster();
    m_Ac97.m_apChannels[AC97_CHANNEL_ANALOG]->ResetBusMaster();
    CMcpxCore::SetSetupEngineMode(SETUP_ENGINE_STOP);
    MCPX_REG(PAPU_GPRST) = DSP_HELD;
    MCPX_REG(0x3ff10) = 1;
    MCPX_REG(0x3ff14) = 0xff;
    MCPX_REG(PAPU_GPOFCUR(0)) = 0;
    MCPX_REG(PAPU_GPRST) = DSP_RUN;
    MCPX_REG(PAPU_EPRST) = DSP_HELD;
    MCPX_REG(0x5ff10) = 1;
    MCPX_REG(0x5ff14) = 0xffffffff;
    MCPX_REG(PAPU_EPRST) = DSP_RUN;
    static const DWORD dwWords = encoder_fifo_sizes[EP_ANALOG] / sizeof(DWORD);
    MCPX_REG(0x2008) = dwWords;
    MCPX_REG(PAPU_XGSCNT) = 0;
    MCPX_REG(0x2020) = 0x600;
    MCPX_REG(PAPU_EPOFCUR(EP_ANALOG)) = EP_ANALOG_LEAD;
    MCPX_REG(PAPU_EPOFCUR(EP_DIGITAL)) =
        encoder_fifo_sizes[EP_ANALOG] + EP_DIGITAL_LEAD;
    KeStallExecutionProcessor(DSP_START_MICROSECONDS);
    CMcpxCore::SetSetupEngineMode(SETUP_ENGINE_RUN);
    m_Ac97.m_apChannels[AC97_CHANNEL_SPDIF]->Start(AC97_KEEP_PLACE);
    m_Ac97.m_apChannels[AC97_CHANNEL_ANALOG]->Start(AC97_KEEP_PLACE);
}

void CMcpxApu::HandleIdleVoice(DWORD dwVoice)
{
    if (dwVoice < MCPX_HW_VOICES && !m_dwBusy &&
        !(MCPX_VOICES[dwVoice].dwFormat & MCPX_FORMAT_PERSIST)) {
        CMcpxVoice *pVoice = m_apVoices[dwVoice];
        if (dwVoice == pVoice->m_awVoices[pVoice->m_bVoiceCount - 1] &&
            pVoice->m_leApu.Flink != &pVoice->m_leApu) {
            pVoice->LeaveList(TRUE);
        }
    }
}

BOOL CMcpxApu::QueueWork(McpxEvent *pEvent)
{
    if (!(pEvent->dwFlags & EVENT_QUEUED)) {
        dsound_list_insert_tail(&m_lstPending, &pEvent->le);
    }
    return TRUE;
}

void CMcpxApu::CancelTimer(McpxEvent *pEvent)
{
    BOOL fFirst = &pEvent->le == m_lstTimers.Flink;
    dsound_list_remove(&pEvent->le);
    if (m_lstTimers.Flink == &m_lstTimers) {
        KeCancelTimer(&m_Timer);
        KeRemoveQueueDpc(&m_dpcTimer);
    } else if (fFirst) {
        KeSetTimer(&m_Timer,
                   CONTAINING_RECORD(m_lstTimers.Flink, McpxEvent, le)->liTime,
                   &m_dpcTimer);
    }
}

void CMcpxApu::ServiceTimers()
{
    AutoIrql irql;
    while (!IsListEmpty(&m_lstTimers)) {
        McpxEvent *pEvent = CONTAINING_RECORD(m_lstTimers.Flink, McpxEvent, le);
        LARGE_INTEGER liNow;
        KeQuerySystemTime(&liNow);
        if (pEvent->liTime.QuadPart > liNow.QuadPart) {
            KeSetTimer(&m_Timer, pEvent->liTime, &m_dpcTimer);
            break;
        }
        pEvent->dwFlags &= ~EVENT_QUEUED;
        dsound_list_remove(&pEvent->le);
        pEvent->pVoice->OnEvent(pEvent->dwEvent, pEvent->dwParam);
    }
}

void CMcpxApu::ServiceWork()
{
    LIST_ENTRY lstWork;
    LIST_ENTRY *pEntry;
    InitializeListHead(&lstWork);
    {
        AutoIrql irql;
        while (!IsListEmpty(&m_lstPending)) {
            dsound_list_move_tail(&lstWork, m_lstPending.Flink);
        }
        while ((pEntry = dsound_list_remove(lstWork.Flink)) != &lstWork) {
            McpxEvent *pEvent = CONTAINING_RECORD(pEntry, McpxEvent, le);
            if (pEvent->dwFlags & EVENT_REPEAT) {
                dsound_list_insert_tail(&m_lstPending, &pEvent->le);
            } else {
                pEvent->dwFlags &= ~EVENT_QUEUED;
            }
            irql.Lower();
            pEvent->pVoice->OnEvent(pEvent->dwEvent, pEvent->dwParam);
            irql.Raise();
        }
    }
    if (*ep_check_word != EP_CHECK_VALUE) {
        ResetProcessors();
    }
}

HRESULT CMcpxApu::CommitHrtfHeadroom(DWORD dwHeadroom)
{
    AutoIrql irql;
    MCPX_VP_WAIT_BYTES(sizeof(DWORD));
    MCPX_VP_REG(PIO_SET_HRTF_HEADROOM) = dwHeadroom & MCPX_HEADROOM_BITS;
    return DS_OK;
}

HRESULT CMcpxApu::CommitMixBinHeadroom(DWORD dwMixBin)
{
    AutoIrql irql;
    MCPX_VP_WAIT_BYTES(sizeof(DWORD));
    MCPX_VP_REG(PIO_SET_SUBMIX_HEADROOM + dwMixBin * sizeof(DWORD)) =
        m_pSettings->m_abMixBinHeadroom[dwMixBin] & MCPX_HEADROOM_BITS;
    return DS_OK;
}

HRESULT CMcpxApu::ReserveVoices(CMcpxVoice *pVoice)
{
    HRESULT hr = DS_OK;
    if (m_dwReservedVoices + pVoice->m_bVoiceCount > MCPX_SYNCH_VOICES) {
        hr = DSERR_INVALIDCALL;
    } else {
        m_dwReservedVoices += pVoice->m_bVoiceCount;
    }
    return hr;
}

void CMcpxApu::UnreserveVoices(CMcpxVoice *pVoice)
{
    m_dwReservedVoices -= pVoice->m_bVoiceCount;
}

void CMcpxApu::CommitI3dl2Listener()
{
    AutoFpState fp;
    ReverbParams state;
    if ((m_pSettings->m_I3dl2Listener.dwFlags & I3DL2_LISTENER_ALL) &&
        m_pSettings->m_EffectLocations.dwI3DL2ReverbIndex !=
            DSFX_IMAGELOC_UNUSED) {
        if (SUCCEEDED(m_pGpDsp->GetEffectData(
                m_pSettings->m_EffectLocations.dwI3DL2ReverbIndex, 0, &state,
                offsetof(ReverbParams, adwReflectionsDelay)))) {
            dsound_calculate_reverb(&m_pSettings->m_I3dl2Listener, &state);
            state.dwFlags |= REVERB_CHANGED;
            m_pGpDsp->SetEffectData(
                m_pSettings->m_EffectLocations.dwI3DL2ReverbIndex,
                offsetof(ReverbParams, dwFlags), &state.dwFlags,
                sizeof(state.dwFlags), DS3D_DEFERRED);
            m_pGpDsp->SetEffectData(
                m_pSettings->m_EffectLocations.dwI3DL2ReverbIndex,
                offsetof(ReverbParams, adwReflectionsDelay),
                state.adwReflectionsDelay,
                sizeof(ReverbParams) -
                    offsetof(ReverbParams, adwReflectionsDelay),
                DS3D_DEFERRED);
            m_pGpDsp->CommitEffectData(0, 0);
        }
    }
}

void __stdcall CMcpxApu::TimerDpc(KDPC *pDpc, void *pvContext,
                                  void *pvArgument1, void *pvArgument2)
{
    ((CMcpxApu *)pvContext)->ServiceTimers();
}

void __stdcall CMcpxApu::ShutdownNotification(
    HAL_SHUTDOWN_REGISTRATION *pRegistration)
{
    dsound_stopped = TRUE;
    CONTAINING_RECORD(pRegistration, CMcpxApu, m_ShutdownRegistration)
        ->Shutdown();
}

CMcpxApu::~CMcpxApu()
{
    Shutdown();
    if (apu_interrupt.ServiceRoutine) {
        KeDisconnectInterrupt(&apu_interrupt);
        apu_interrupt.ServiceRoutine = 0;
    }
    KeCancelTimer(&m_Timer);
    if (m_dpcInterrupt.Type == DpcObject) {
        KeRemoveQueueDpc(&m_dpcInterrupt);
        m_dpcInterrupt.Type = ~m_dpcInterrupt.Type;
    }
    if (m_dpcTimer.Type == DpcObject) {
        KeRemoveQueueDpc(&m_dpcTimer);
        // @bug logic: the timer DPC gets the complement of the already inverted
        // interrupt DPC type, leaving the timer type at DpcObject. the APU is
        // freed before another read of that field
        m_dpcTimer.Type = ~m_dpcInterrupt.Type;
    }
    if (m_ShutdownRegistration.NotificationRoutine) {
        HalRegisterShutdownNotification(&m_ShutdownRegistration, FALSE);
        m_ShutdownRegistration.NotificationRoutine = 0;
    }
    *m_pdwFree2dVoices = 0;
    *m_pdwFree3dVoices = 0;
}

void CMcpxApu::ServiceInterrupts()
{
    for (;;) {
        KeSynchronizeExecution(&apu_interrupt, CollectInterrupts, this);
        if (!(m_dwInterrupts & MCPX_INTERRUPT_ANY)) {
            break;
        }
        if (m_dwInterrupts & MCPX_INTERRUPT_VOICES) {
            ServiceVoices();
        }
        m_dwInterrupts = 0;
    }
}

void CMcpxApu::HandleMethod(DWORD dwMethod, DWORD dwParameter)
{
    if (dwMethod == SE2FE_IDLE_VOICE) {
        HandleIdleVoice(dwParameter);
    }
}

void CMcpxApu::CancelEvent(McpxEvent *pEvent)
{
    AutoIrql irql;
    if (pEvent->dwFlags & EVENT_QUEUED) {
        if (pEvent->dwFlags & EVENT_WORK) {
            dsound_list_remove(&pEvent->le);
        } else {
            CancelTimer(pEvent);
        }
    }
    pEvent->dwFlags &= ~EVENT_QUEUED;
}

void __stdcall CMcpxApu::InterruptDpc(KDPC *pDpc, void *pvContext,
                                      void *pvArgument1, void *pvArgument2)
{
    ((CMcpxApu *)pvContext)->ServiceInterrupts();
}

void CMcpxApu::HandleFrontEndTrap()
{
    DWORD dwStatus = MCPX_REG(PAPU_FECTL);
    DWORD dwMethod = MCPX_REG(PAPU_FEDECMETH);
    DWORD dwParameter = MCPX_REG(PAPU_FEDECPARAM);
    if ((dwStatus & PAPU_FECTL_FETRAPREASON) ==
        PAPU_FECTL_FETRAPREASON_REQUESTED) {
        HandleMethod(dwMethod & 0xffff, dwParameter);
    }
    CMcpxCore::SetFrontEndMode(FRONT_END_HALT);
    CMcpxCore::SetFrontEndMode(FRONT_END_RUN);
}

BOOL CMcpxApu::ScheduleTimer(McpxEvent *pEvent)
{
    BOOL fScheduled;
    LIST_ENTRY *pEntry;
    if (pEvent->liTime.QuadPart) {
        LARGE_INTEGER liNow;
        KeQuerySystemTime(&liNow);
        // @hack redundant: the test for 0, which the one above rules out
        if (pEvent->liTime.QuadPart <= 0) {
            pEvent->liTime.QuadPart = liNow.QuadPart - pEvent->liTime.QuadPart;
        }
        if (pEvent->liTime.QuadPart > liNow.QuadPart) {
            fScheduled = TRUE;
            if (pEvent->dwFlags & EVENT_QUEUED) {
                CancelEvent(pEvent);
            }
            for (pEntry = m_lstTimers.Flink; pEntry != &m_lstTimers;
                 pEntry = pEntry->Flink) {
                if (CONTAINING_RECORD(pEntry, McpxEvent, le)->liTime.QuadPart >
                    pEvent->liTime.QuadPart) {
                    break;
                }
            }
            dsound_list_insert_tail(pEntry, &pEvent->le);
            if (&pEvent->le == m_lstTimers.Flink) {
                KeSetTimer(&m_Timer, pEvent->liTime, &m_dpcTimer);
            }
        } else {
            fScheduled = FALSE;
        }
    } else {
        fScheduled = FALSE;
    }
    return fScheduled;
}

BOOL CMcpxApu::HandleInterrupt()
{
    DWORD dwStatus = MCPX_REG(PAPU_ISTS);
    BOOL fOurs = dwStatus & MCPX_INTERRUPT_ANY;
    if (fOurs) {
        MCPX_REG(PAPU_ISTS) = dwStatus;
        m_lInterrupts |= dwStatus;
        if (dwStatus & MCPX_INTERRUPT_TRAP) {
            HandleFrontEndTrap();
        }
        if (dwStatus & MCPX_INTERRUPT_RESTART) {
            RestartEncoder();
        }
        if (dwStatus & MCPX_INTERRUPT_VOICES) {
            KeInsertQueueDpc(&m_dpcInterrupt, 0, 0);
        }
        // read it back, so that the write has reached the APU
        MCPX_REG(PAPU_ISTS);
    }
    return fOurs;
}

BOOL CMcpxApu::PostEvent(McpxEvent *pEvent)
{
    AutoIrql irql;
    BOOL fPosted;
    if (pEvent->dwFlags & EVENT_WORK) {
        fPosted = QueueWork(pEvent);
    } else {
        fPosted = ScheduleTimer(pEvent);
    }
    if (fPosted) {
        pEvent->dwFlags |= EVENT_QUEUED;
    }
    return fPosted;
}

BOOLEAN __stdcall CMcpxApu::InterruptService(KINTERRUPT *pInterrupt,
                                             void *pvContext)
{
    return ((CMcpxApu *)pvContext)->HandleInterrupt();
}

HRESULT CMcpxApu::Initialize()
{
    HRESULT hr = CMcpxCore::Initialize();
    if (SUCCEEDED(hr)) {
        hr = m_SgeHeap.Initialize(MCPX_SGE_MIXBINS);
    }
    if (SUCCEEDED(hr)) {
        KeInitializeDpc(&m_dpcInterrupt, InterruptDpc, this);
        KeInitializeTimerEx(&m_Timer, NotificationTimer);
        KeInitializeDpc(&m_dpcTimer, TimerDpc, this);
        KIRQL irql;
        ULONG ulVector = HalGetInterruptVector(MCPX_BUS_LEVEL, &irql);
        KeInitializeInterrupt(&apu_interrupt, InterruptService, this, ulVector,
                              irql, LevelSensitive, TRUE);
        if (!KeConnectInterrupt(&apu_interrupt)) {
            hr = E_FAIL;
        }
        if (SUCCEEDED(hr)) {
            MCPX_REG(PAPU_ISTS) = PAPU_ISTS_ALL;
            CMcpxCore::EnableInterrupts(TRUE);
            m_ShutdownRegistration.NotificationRoutine = ShutdownNotification;
            HalRegisterShutdownNotification(&m_ShutdownRegistration, TRUE);
            hr = CommitHrtfHeadroom(0);
        }
    }
    for (DWORD i = 0; i < MCPX_MIXBINS && SUCCEEDED(hr); i++) {
        hr = CommitMixBinHeadroom(i);
    }
    return hr;
}

BOOL CMcpxNotifier::IsSignaled(DWORD dwIndex)
{
    switch (m_paNotifications[dwIndex].bStatus) {
    case NOTIFICATION_SIGNALED:
        return TRUE;
    case NOTIFICATION_RESET:
        return FALSE;
    }
    return FALSE;
}

DWORD CMcpxVoice::SamplesToBytes(DWORD dwSamples)
{
    if (m_pSettings->m_Format.wFormatTag == WAVE_FORMAT_XBOX_ADPCM) {
        return dwSamples / ADPCM_BLOCK_SAMPLES *
               m_pSettings->m_Format.dwBlockAlign;
    }
    return dwSamples * m_pSettings->m_Format.dwBlockAlign;
}

float dsound_vector_normalize(D3DVECTOR *v)
{
    if (v->x == 0.0F && v->y == 0.0F && v->z == 0.0F) {
        return 0.0F;
    }
    // @hack spelling: put FLT_MAX on the left of each comparison instead of
    // on the right
    if (FLT_MAX == v->x || FLT_MAX == v->y || FLT_MAX == v->z) {
        return FLT_MAX;
    }
    float flLength = dsound_vector_length(v);
    float flScale = 1.0F / flLength;
    v->x *= flScale;
    v->y *= flScale;
    v->z *= flScale;
    return flLength;
}

// @asm opcode: fyl2x
LONG dsound_ratio_to_pitch(float ratio)
{
    float flScale = OCTAVE_PITCH;
    LONG lPitch;
#ifdef NGB_ARM64
    lPitch = lrint(flScale * log2((double)ratio));
#else
    // clang-format off
    __asm {
        fld flScale
        fld ratio
        fyl2x
        fistp lPitch
    }
    // clang-format on
#endif
    return lPitch;
}
