// APU voice lists, interrupt handling and event callbacks
#ifndef DSOUND_APU_H
#define DSOUND_APU_H
#include <dsound.h>
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>

#include "dsound/core.h"
#include "dsound/heap.h"
#include "dsound/ref_count.h"

class CDirectSoundSettings;
class CMcpxVoice;

// the hardware voices. the first MCPX_3D_HW_VOICES are for VOICE_3D voices, and
// the rest for the others
#define MCPX_HW_VOICES 0x100
#define MCPX_3D_HW_VOICES 0x40
#define MCPX_NO_VOICE 0xffff // stands for no hardware voice
// total hardware voices that MCPX_VOICE_SYNCH_PAUSED voices can hold at once
#define MCPX_SYNCH_VOICES 29

// the voice processor's lists, in the order it plays them
#define MCPX_LIST_2D 0
#define MCPX_LIST_3D 1
#define MCPX_LIST_MIX 2 // VOICE_MIXES voices, after the voices they mix
#define MCPX_LISTS 3
#define MCPX_LIST_NONE 0xff

// the bits of the APU's interrupt status, PAPU_ISTS, that the library serves
#define MCPX_INTERRUPT_ANY 0x1 // the interrupt is the APU's
#define MCPX_INTERRUPT_RESTART 0x8 // the library restarts the encoder
#define MCPX_INTERRUPT_TRAP 0x10 // the front end trapped a method
#define MCPX_INTERRUPT_VOICES 0x40 // ServiceVoices is due

// the one trapped method the library handles: the setup engine reports a
// hardware voice idle. the parameter is its number
#define SE2FE_IDLE_VOICE 0x8000

// CMcpxApu::m_dwFlags: the last LoadEffectsImage succeeded. nothing reads it
#define APU_EFFECTS_LOADED 0x1

// a call of pVoice->OnEvent(dwEvent, dwParam) to make later
struct McpxEvent {
    LIST_ENTRY le; // on m_lstPending or m_lstTimers while EVENT_QUEUED
    DWORD dwFlags; // EVENT_ bits
    CMcpxVoice *pVoice;
    DWORD dwEvent;
    DWORD dwParam;
    // event time in 100 ns units. PostEvent converts a negative delay to
    // absolute system time by adding its magnitude to the current time
    LARGE_INTEGER liTime;
};
#define EVENT_WORK 0x1 // called by ServiceWork, not at a time
#define EVENT_QUEUED 0x2
#define EVENT_REPEAT 0x4 // work that stays queued until it is cancelled

// the single APU belongs to CDirectSound
class CMcpxApu : public CRefCount, public CMcpxCore
{
  public:
    // the counts of free hardware voices, which the library keeps in globals
    DWORD *m_pdwFree2dVoices;
    DWORD *m_pdwFree3dVoices;
    CMcpxSgeHeap m_SgeHeap;
    DWORD m_dwFlags; // APU_EFFECTS_LOADED, or 0
    // not 0 while the library walks or changes the voices, which the interrupt
    // must then leave alone
    volatile DWORD m_dwBusy;
    // the voice that holds each hardware voice, or null
    CMcpxVoice *m_apVoices[MCPX_HW_VOICES];
    // the voices playing or stopping, by m_leApu, in the voice processor's
    // order
    LIST_ENTRY m_alstVoices[MCPX_LISTS];
    // by m_leWork, the voices that ended without a Stop and wait for a turn
    LIST_ENTRY m_lstWork;
    LIST_ENTRY m_lstTimers; // the events posted for a time, earliest first
    LIST_ENTRY m_lstPending; // the EVENT_WORK events posted
    LONG m_lInterrupts; // MCPX_INTERRUPT_ bits for the DPC to collect
    DWORD unk_4bc;
    DWORD m_dwInterrupts; // the MCPX_INTERRUPT_ bits the DPC is serving
    DWORD unk_4c4;
    KDPC m_dpcInterrupt;
    KTIMER m_Timer;
    KDPC m_dpcTimer;
    HAL_SHUTDOWN_REGISTRATION m_ShutdownRegistration;
    DWORD m_dwReservedVoices; // counted against MCPX_SYNCH_VOICES

    // each base has an operator delete, and the two do the same
    using CRefCount::operator delete;

    CMcpxApu(CDirectSoundSettings *pSettings);
    ~CMcpxApu();
    // bring the hardware up, connect the interrupt and set every headroom. it
    // fails with E_OUTOFMEMORY, DSERR_NODRIVER or E_FAIL, and the APU can then
    // only be released
    HRESULT Initialize();
    // call CMcpxGpDsp::LoadImage and set APU_EFFECTS_LOADED on success or
    // clear it on failure
    HRESULT LoadEffectsImage(const void *pvImageBuffer, DWORD dwImageSize,
                             DSEFFECTIMAGEDESC **ppImageDesc);
    // stop every voice, and halt the APU
    void Shutdown();
    // allocate m_bVoiceCount hardware voices for pVoice. if too few are free,
    // return DSERR_INVALIDCALL without allocating any
    HRESULT AllocateVoices(CMcpxVoice *pVoice);
    void FreeVoices(CMcpxVoice *pVoice);
    // reserve hardware voices for pVoice against the MCPX_SYNCH_VOICES limit.
    // return DSERR_INVALIDCALL if the limit would be exceeded. reserve before
    // calling UnreserveVoices (unchecked)
    HRESULT ReserveVoices(CMcpxVoice *pVoice);
    void UnreserveVoices(CMcpxVoice *pVoice);
    // give the hardware the low 3 bits of a headroom: the HRTF's from
    // dwHeadroom, and a mix bin's from the settings. dwMixBin must be below
    // MCPX_MIXBINS, unchecked. they return DS_OK
    HRESULT CommitHrtfHeadroom(DWORD dwHeadroom);
    HRESULT CommitMixBinHeadroom(DWORD dwMixBin);
    // give the global processor the listener's reverb. it does nothing unless
    // m_I3dl2Listener has changed and the title has placed a reverb. a reverb
    // placed in an image that failed to load makes it read through null
    void CommitI3dl2Listener();
    // wait up to about 100 microseconds for the front end to finish its work
    void SynchronizeFrontEnd();

    // keep pEvent in place while EVENT_QUEUED. EVENT_WORK ignores the time,
    // queues for ServiceWork and returns TRUE. timed events run at
    // DISPATCH_LEVEL and can be rescheduled by posting again. return FALSE
    // without posting if the time is zero or the deadline has passed
    BOOL PostEvent(McpxEvent *pEvent);
    void CancelEvent(McpxEvent *pEvent); // does nothing for one not posted
    // run pending EVENT_WORK callbacks at the current interrupt level. reset
    // the signal processors if the encoder lost its check word. the first call
    // comes after the title releases its IDirectSound and all buffers
    void ServiceWork();

    // handle the interrupt and leave voice processing to the DPC. return TRUE
    // if the APU raised the interrupt
    BOOL HandleInterrupt();
    // service voices if the interrupt requested it
    void ServiceInterrupts();
    // call ServiceVoice on each voice in m_alstVoices, then each in m_lstWork
    void ServiceVoices();
    // invoke all due callbacks from the timer DPC
    void ServiceTimers();

    // PostEvent and CancelEvent helpers at DISPATCH_LEVEL
    BOOL QueueWork(McpxEvent *pEvent); // returns TRUE
    BOOL ScheduleTimer(McpxEvent *pEvent);
    void CancelTimer(McpxEvent *pEvent);
    // HandleInterrupt's parts
    void HandleFrontEndTrap();
    void HandleMethod(DWORD dwMethod, DWORD dwParameter);
    // remove the owner of idle hardware voice dwVoice from its list only if
    // dwVoice is the last hardware voice for that owner, MCPX_FORMAT_PERSIST is
    // clear and m_dwBusy is zero. dwVoice must have an owner (unchecked)
    void HandleIdleVoice(DWORD dwVoice);
    // start both channels again from the beginning of the encoder's outputs,
    // with the encoder EP_ANALOG_LEAD and EP_DIGITAL_LEAD ahead of them
    void RestartEncoder();
    void ResetProcessors(); // reset both signal processors and both channels

    // the kernel's callbacks. CollectInterrupts moves m_lInterrupts to
    // m_dwInterrupts with the interrupt held off. ShutdownNotification sets
    // dsound_stopped
    static BOOLEAN __stdcall CollectInterrupts(void *pvContext);
    static BOOLEAN __stdcall InterruptService(KINTERRUPT *pInterrupt,
                                              void *pvContext);
    static void __stdcall InterruptDpc(KDPC *pDpc, void *pvContext,
                                       void *pvArgument1, void *pvArgument2);
    static void __stdcall TimerDpc(KDPC *pDpc, void *pvContext,
                                   void *pvArgument1, void *pvArgument2);
    static void __stdcall
    ShutdownNotification(HAL_SHUTDOWN_REGISTRATION *pRegistration);
};

#endif
