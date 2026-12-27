// AC'97 controller, codec and bus-master channels

#include <dsound.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "dsound/section.h"
#include "dsound/ac97.h"
#include "dsound/guard.h"
#include "dsound/memory.h"

// offsets for 32-, 16- and 8-bit registers. codec registers come first,
// followed by bus master registers at AC97_BUS_MASTERS
#define AC97_REG(offset) (*(DWORD *)(0xfec00000 + (offset)))
#define AC97_REG16(offset) (*(WORD *)(0xfec00000 + (offset)))
#define AC97_REG8(offset) (*(BYTE *)(0xfec00000 + (offset)))
#define AC97_BUS_MASTERS 0x100

// WriteCodec indexes the codec registers in 16-bit words
#define AC97_CODEC_MASTER_VOLUME 0x1
#define AC97_CODEC_PCM_VOLUME 0xc
#define AC97_CODEC_POWERDOWN 0x13
#define AC97_POWER_UP 0x0 // all of the codec
#define AC97_MASTER_VOLUME_0DB 0x0
#define AC97_PCM_VOLUME_0DB 0x808

#define AC97_GLOBAL_CONTROL 0x12c
#define AC97_GLOBAL_STATUS 0x130
// AC97_CODEC_BUSY while the codec takes a write
#define AC97_CODEC_SEMAPHORE 0x134
#define AC97_CODEC_BUSY 0x1
#define AC97_SPDIF_CONTROL 0x17c

// AC97_GLOBAL_CONTROL's bits. the codec stays in its cold reset while the first
// is clear, and AC97_LINK_OFF shuts off the link to it
#define AC97_COLD_RESET_OFF 0x2
#define AC97_WARM_RESET 0x4
#define AC97_LINK_OFF 0x8
// AC97_GLOBAL_STATUS includes one interrupt bit per channel, listed in
// ac97_channel_status_bits, and one for changes to the general-purpose inputs
// on the codec
#define AC97_CODEC_READY 0x100
#define AC97_STATUS_INTERRUPTS 0x51
#define AC97_GPI_CHANGE 0x1

// a register of a channel's bus master, by its offset among them
#define AC97_CHANNEL_REG(dwIndex, offset)                                      \
    (AC97_BUS_MASTERS + ac97_channel_offsets[dwIndex] + (offset))
#define AC97_BM_RING 0x0 // the ring's physical address
#define AC97_BM_CURRENT 0x4 // the index of the entry it plays
#define AC97_BM_LAST 0x5 // the index of the last entry it is to play
#define AC97_BM_STATUS 0x6
#define AC97_BM_REMAINING 0x8 // the samples left of the entry it plays
#define AC97_BM_CONTROL 0xb
// AC97_BM_STATUS's bits: it has halted, and it has played an entry. writing one
// back clears it
#define AC97_BM_HALTED 0x1
#define AC97_BM_COMPLETED 0x8
// AC97_BM_CONTROL's bits. the hardware clears AC97_BM_RESET after the reset
#define AC97_BM_RUN 0x1
#define AC97_BM_RESET 0x2
#define AC97_BM_INTERRUPTS 0x1c

#define AC97_SAMPLE_BYTES 2
#define AC97_SILENCE_BYTES 0x2000 // m_pvSilence's
#define AC97_BUS_LEVEL 6 // the interrupt's
// the most stalls in a wait for the codec, and each one's microseconds
#define AC97_CODEC_STALLS 1000
#define AC97_CODEC_STALL 20
// every channel's bit of ServiceInterrupt's result
#define AC97_ALL_CHANNELS ((1 << AC97_CHANNELS) - 1)

// an entry of a channel's ring
struct Ac97BufferDescriptor {
    DWORD dwPhysical;
    DWORD wLength : 16; // in samples
    DWORD dwReserved : 14;
    DWORD fBufferUnderrunPolicy : 1;
    DWORD fInterruptOnCompletion : 1;
};

// nothing reads this or ac97_device
void *ac97_register_blocks[2] = {&AC97_REG(0), &AC97_REG(AC97_BUS_MASTERS)};

WAVEFORMATEX unread_3965dc = {
#include "dsound/ac97/unread_3965dc.inc"
};

// where each channel's registers begin, from AC97_BUS_MASTERS
DWORD ac97_channel_offsets[AC97_CHANNELS] = {
#include "dsound/ac97/ac97_channel_offsets.inc"
};

DWORD unread_3965f8 = {
#include "dsound/ac97/unread_3965f8.inc"
};

// each channel's bit of AC97_GLOBAL_STATUS
DWORD ac97_channel_status_bits[AC97_CHANNELS] = {
#include "dsound/ac97/ac97_channel_status_bits.inc"
};

CAc97Device *ac97_device;

KINTERRUPT ac97_interrupt;

CAc97Device::CAc97Device()
{
    ac97_device = this;
}

BOOL CAc97Device::WaitForCodec()
{
    DWORD dwStalls = AC97_CODEC_STALLS;
    BOOL fReady = TRUE;
    while (AC97_REG8(AC97_CODEC_SEMAPHORE) & AC97_CODEC_BUSY) {
        if (!dwStalls--) {
            fReady = FALSE;
            break;
        }
        KeStallExecutionProcessor(AC97_CODEC_STALL);
    }
    return fReady;
}

BOOL CAc97Device::ResetCodec()
{
    DWORD dwControl = AC97_REG(AC97_GLOBAL_CONTROL);
    BOOL fReady = TRUE;
    DWORD dwStalls = AC97_CODEC_STALLS;
    if (!(dwControl & AC97_COLD_RESET_OFF)) {
        dwControl |= AC97_COLD_RESET_OFF;
        AC97_REG(AC97_GLOBAL_CONTROL) = dwControl;
    }
    if (dwControl & AC97_LINK_OFF) {
        dwControl &= ~(AC97_LINK_OFF | AC97_WARM_RESET);
        AC97_REG(AC97_GLOBAL_CONTROL) = dwControl;
    }
    while (!(AC97_REG(AC97_GLOBAL_STATUS) & AC97_CODEC_READY)) {
        if (!dwStalls--) {
            fReady = FALSE;
            break;
        }
        KeStallExecutionProcessor(AC97_CODEC_STALL);
    }
    return fReady;
}

void CAc97Device::CollectCounts()
{
    for (int i = 0; i < AC97_CHANNELS; i++) {
        m_abCounts[i][AC97_COUNT_COLLECTED] +=
            m_abCounts[i][AC97_COUNT_INTERRUPT];
        m_abCounts[i][AC97_COUNT_INTERRUPT] = 0;
    }
}

BOOL CAc97Device::WriteCodec(DWORD dwRegister, WORD wValue)
{
    BOOL fReady = WaitForCodec();
    if (fReady) {
        AC97_REG16(dwRegister * sizeof(WORD)) = wValue;
    }
    return fReady;
}

HRESULT CAc97Device::PowerUpCodec()
{
    HRESULT hr = DS_OK;
    if (!WriteCodec(AC97_CODEC_POWERDOWN, AC97_POWER_UP)) {
        hr = E_FAIL;
    }
    return hr;
}

void CAc97Channel::Stop()
{
    AutoIrql irql;
    AC97_REG8(AC97_CHANNEL_REG(m_dwIndex, AC97_BM_CONTROL)) = 0;
}

void CAc97Channel::SetEntries(BYTE bCurrent, BYTE bCount, BOOL fSetCurrent,
                              BOOL fSetLast)
{
    AutoIrql irql;
    BYTE bLast;
    if (bCount) {
        bLast = bCurrent + bCount - 1;
        if (m_dwFlags & AC97_CHANNEL_QUEUE) {
            bCurrent &= AC97_DESCRIPTORS - 1;
            bLast &= AC97_DESCRIPTORS - 1;
        } else {
            bCurrent %= bCount;
            bLast %= bCount;
        }
    } else {
        bCurrent = 0;
        bLast = 0;
    }
    if (fSetCurrent) {
        AC97_REG8(AC97_CHANNEL_REG(m_dwIndex, AC97_BM_CURRENT)) = bCurrent;
    }
    if (fSetLast) {
        AC97_REG8(AC97_CHANNEL_REG(m_dwIndex, AC97_BM_LAST)) = bLast;
    }
    m_bCurrent = bCurrent;
    m_bCount = bCount;
}

void CAc97Channel::SetSpdifControl(DWORD dwControl)
{
    AutoIrql irql;
    if (m_dwIndex == AC97_CHANNEL_SPDIF) {
        m_dwSpdifControl = dwControl;
        AC97_REG(AC97_SPDIF_CONTROL) = dwControl;
    }
}

void CAc97Channel::SetPlayed(DWORD dwBytes)
{
    AC97_REG16(AC97_CHANNEL_REG(m_dwIndex, AC97_BM_REMAINING)) =
        m_paDescriptors[m_bCurrent].wLength - dwBytes / AC97_SAMPLE_BYTES;
    unk_2c = 0;
}

BOOLEAN __stdcall CAc97Device::CollectCountsRoutine(void *pvContext)
{
    ((CAc97Device *)pvContext)->CollectCounts();
    return TRUE;
}

HRESULT CAc97Device::CreateChannel(DWORD dwIndex, CAc97Channel **ppChannel)
{
    AutoIrql irql;
    m_apChannels[dwIndex] = new CAc97Channel(dwIndex, this);
    HRESULT hr = m_apChannels[dwIndex] ? DS_OK : E_OUTOFMEMORY;
    if (SUCCEEDED(hr) && ppChannel) {
        *ppChannel = m_apChannels[dwIndex];
    }
    return hr;
}

void CAc97Channel::AddBuffer(DWORD dwPhysical, DWORD dwBytes)
{
    AutoIrql irql;
    if (m_dwFlags & AC97_CHANNEL_REPLACE_LAST) {
        m_dwFlags &= ~AC97_CHANNEL_REPLACE_LAST;
        m_bCount--;
    }
    BYTE bEntry = (m_bCurrent + m_bCount) & (AC97_DESCRIPTORS - 1);
    m_paDescriptors[bEntry].dwPhysical = dwPhysical;
    m_paDescriptors[bEntry].wLength = dwBytes / AC97_SAMPLE_BYTES;
    m_paDescriptors[bEntry].dwReserved = 0;
    m_paDescriptors[bEntry].fBufferUnderrunPolicy = 1;
    m_paDescriptors[bEntry].fInterruptOnCompletion = 1;
    SetEntries(m_bCurrent, m_bCount + 1, FALSE, TRUE);
}

void CAc97Channel::ResetBusMaster()
{
    AutoIrql irql;
    AC97_REG8(AC97_CHANNEL_REG(m_dwIndex, AC97_BM_CONTROL)) = AC97_BM_RESET;
    // @bug logic: AC97_REG8 isn't volatile, so the loop reads AC97_BM_CONTROL
    // only once. if AC97_BM_RESET is still set, the loop never ends
    while (AC97_REG8(AC97_CHANNEL_REG(m_dwIndex, AC97_BM_CONTROL)) &
           AC97_BM_RESET)
        ;
    AC97_REG(AC97_CHANNEL_REG(m_dwIndex, AC97_BM_RING)) =
        m_dwDescriptorsPhysical;
    if (m_dwIndex == AC97_CHANNEL_SPDIF) {
        AC97_REG(AC97_SPDIF_CONTROL) = m_dwSpdifControl;
    }
    SetEntries(m_bCurrent, m_bCount, TRUE, TRUE);
}

void CAc97Channel::Reset(BOOL fClearCounts)
{
    AutoIrql irql;
    Stop();
    ResetBusMaster();
    SetEntries(0, 0, TRUE, TRUE);
    m_dwFlags &= ~AC97_CHANNEL_REPLACE_LAST;
    if (fClearCounts) {
        m_dwPlayed = 0;
        unk_2c = 0;
    }
}

void CAc97Channel::Start(DWORD dwBytes)
{
    AutoIrql irql;
    if (AC97_REG16(AC97_CHANNEL_REG(m_dwIndex, AC97_BM_STATUS)) &
        AC97_BM_HALTED) {
        ResetBusMaster();
    }
    if (dwBytes != AC97_KEEP_PLACE) {
        SetPlayed(dwBytes);
    }
    AC97_REG8(AC97_CHANNEL_REG(m_dwIndex, AC97_BM_CONTROL)) =
        AC97_BM_RUN | AC97_BM_INTERRUPTS;
}

HRESULT CAc97Channel::Initialize(DWORD dwFlags, Ac97Callback pfnCallback,
                                 void *pvContext)
{
    AutoIrql irql;
    m_dwFlags = dwFlags;
    m_pfnCallback = pfnCallback;
    m_pvContext = pvContext;
    m_paDescriptors = (Ac97BufferDescriptor *)dsound_contiguous_alloc(
        AC97_DESCRIPTORS * sizeof(Ac97BufferDescriptor), PAGE_SIZE,
        PAGE_READWRITE, TRUE);
    HRESULT hr = m_paDescriptors ? DS_OK : E_OUTOFMEMORY;
    if (SUCCEEDED(hr)) {
        m_dwDescriptorsPhysical = MmGetPhysicalAddress(m_paDescriptors);
        if (dwFlags & AC97_CHANNEL_QUEUE) {
            m_pvSilence = dsound_contiguous_alloc(AC97_SILENCE_BYTES, PAGE_SIZE,
                                                  PAGE_READWRITE, TRUE);
            hr = m_pvSilence ? DS_OK : E_OUTOFMEMORY;
        }
        if (SUCCEEDED(hr)) {
            ResetBusMaster();
        }
    }
    return hr;
}

CAc97Channel::~CAc97Channel()
{
    AutoIrql irql;
    Reset(TRUE);
    // @hack redundant: three members cleared, which nothing reads again
    if (m_paDescriptors) {
        dsound_contiguous_free(m_paDescriptors);
        m_paDescriptors = 0;
    }
    if (m_pvSilence) {
        dsound_contiguous_free(m_pvSilence);
        m_pvSilence = 0;
    }
    m_dwDescriptorsPhysical = 0;
}

void CAc97Channel::OnBufferComplete()
{
    if (!m_bCount) {
        return;
    }
    m_dwPlayed += m_paDescriptors[m_bCurrent].wLength;
    if (m_dwFlags & AC97_CHANNEL_QUEUE) {
        if (m_bCount > 2) {
            SetEntries(m_bCurrent + 1, m_bCount - 1, FALSE, FALSE);
        } else {
            Reset(FALSE);
        }
    } else {
        SetEntries(m_bCurrent + 1, m_bCount, FALSE, FALSE);
    }
    if (m_pfnCallback) {
        m_pfnCallback(m_pvContext);
    }
}

DWORD CAc97Device::ServiceInterrupt()
{
    DWORD dwStatus = AC97_REG(AC97_GLOBAL_STATUS) & AC97_STATUS_INTERRUPTS;
    DWORD dwResult;
    if (dwStatus) {
        dwResult = AC97_INTERRUPT_SERVICED;
        for (DWORD i = 0; i < AC97_CHANNELS; i++) {
            if ((ac97_channel_status_bits[i] & dwStatus) && m_apChannels[i]) {
                WORD wStatus = AC97_REG16(AC97_CHANNEL_REG(
                    m_apChannels[i]->m_dwIndex, AC97_BM_STATUS));
                if (wStatus & AC97_BM_COMPLETED) {
                    dwResult |= 1 << i;
                    if (m_dwFlags & AC97_DEVICE_IN_INTERRUPT) {
                        m_apChannels[i]->OnBufferComplete();
                    } else {
                        m_abCounts[i][AC97_COUNT_INTERRUPT]++;
                    }
                }
                AC97_REG16(AC97_CHANNEL_REG(m_apChannels[i]->m_dwIndex,
                                            AC97_BM_STATUS)) = wStatus;
            }
        }
        if (!(m_dwFlags & AC97_DEVICE_IN_INTERRUPT) &&
            (dwResult & AC97_ALL_CHANNELS)) {
            KeInsertQueueDpc(&m_Dpc, 0, 0);
        }
        AC97_REG(AC97_GLOBAL_STATUS) = dwStatus & ~AC97_GPI_CHANGE;
    } else {
        dwResult = 0;
    }
    return dwResult;
}

void CAc97Device::ServiceCounts()
{
    BOOL fCounted;
    do {
        KeSynchronizeExecution(&ac97_interrupt, CollectCountsRoutine, this);
        fCounted = FALSE;
        for (DWORD i = 0; i < AC97_CHANNELS; i++) {
            if (m_abCounts[i][AC97_COUNT_COLLECTED]) {
                fCounted = TRUE;
                if (m_apChannels[i]) {
                    do {
                        m_apChannels[i]->OnBufferComplete();
                    } while (--m_abCounts[i][AC97_COUNT_COLLECTED]);
                } else {
                    m_abCounts[i][AC97_COUNT_COLLECTED] = 0;
                }
            }
        }
    } while (fCounted);
}

BOOLEAN __stdcall CAc97Device::InterruptService(KINTERRUPT *pInterrupt,
                                                void *pvContext)
{
    return ((CAc97Device *)pvContext)->ServiceInterrupt() != 0;
}

void __stdcall CAc97Device::InterruptDpc(KDPC *pDpc, void *pvContext,
                                         void *pvArgument1, void *pvArgument2)
{
    ((CAc97Device *)pvContext)->ServiceCounts();
}

void CAc97Device::DeleteChannel(DWORD dwIndex)
{
    AutoIrql irql;
    if (m_apChannels[dwIndex]) {
        delete m_apChannels[dwIndex];
        m_apChannels[dwIndex] = 0;
    }
}

void CAc97Device::Terminate()
{
    AutoIrql irql;
    if (ac97_interrupt.ServiceRoutine) {
        KeDisconnectInterrupt(&ac97_interrupt);
        ac97_interrupt.ServiceRoutine = 0;
    }
    // change the DPC's type, so that a second Terminate leaves it alone
    if (m_Dpc.Type == DpcObject) {
        KeRemoveQueueDpc(&m_Dpc);
        m_Dpc.Type = ~m_Dpc.Type;
    }
    if (m_ShutdownRegistration.NotificationRoutine) {
        HalRegisterShutdownNotification(&m_ShutdownRegistration, FALSE);
        m_ShutdownRegistration.NotificationRoutine = 0;
    }
    for (DWORD i = 0; i < AC97_CHANNELS; i++) {
        DeleteChannel(i);
    }
}

void __stdcall CAc97Device::ShutdownNotification(
    HAL_SHUTDOWN_REGISTRATION *pRegistration)
{
    CONTAINING_RECORD(pRegistration, CAc97Device, m_ShutdownRegistration)
        ->Terminate();
}

CAc97Device::~CAc97Device()
{
    Terminate();
    ac97_device = 0;
}

HRESULT CAc97Device::Initialize(DWORD dwFlags)
{
    HRESULT hr;
    m_dwFlags = dwFlags;
    if (!ResetCodec()) {
        hr = DSERR_NODRIVER;
    } else {
        hr = PowerUpCodec();
        if (SUCCEEDED(hr)) {
            for (DWORD i = 0; i < AC97_CHANNELS; i++) {
                AC97_REG8(AC97_CHANNEL_REG(i, AC97_BM_CONTROL)) = AC97_BM_RESET;
            }
            if (!(m_dwFlags & AC97_DEVICE_IN_INTERRUPT)) {
                KeInitializeDpc(&m_Dpc, InterruptDpc, this);
            }
            KIRQL irql;
            ULONG ulVector = HalGetInterruptVector(AC97_BUS_LEVEL, &irql);
            KeInitializeInterrupt(&ac97_interrupt, InterruptService, this,
                                  ulVector, irql, LevelSensitive, TRUE);
            if (!KeConnectInterrupt(&ac97_interrupt)) {
                hr = E_FAIL;
            }
            if (SUCCEEDED(hr) &&
                !WriteCodec(AC97_CODEC_MASTER_VOLUME, AC97_MASTER_VOLUME_0DB)) {
                hr = E_FAIL;
            }
            if (SUCCEEDED(hr) &&
                !WriteCodec(AC97_CODEC_PCM_VOLUME, AC97_PCM_VOLUME_0DB)) {
                hr = E_FAIL;
            }
            if (SUCCEEDED(hr)) {
                m_ShutdownRegistration.NotificationRoutine =
                    ShutdownNotification;
                HalRegisterShutdownNotification(&m_ShutdownRegistration, TRUE);
            }
        }
    }
    return hr;
}
