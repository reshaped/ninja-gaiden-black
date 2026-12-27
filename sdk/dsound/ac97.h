// the two AC'97 bus-master channels play encoder output from rings of
// contiguous 16-bit sample buffers. DirectSound gives each ring a single buffer
// to loop
#ifndef DSOUND_AC97_H
#define DSOUND_AC97_H
#include <windef.h>
#include <xboxkrnl.h>

#include "dsound/memory.h"

class CAc97Device;
struct Ac97BufferDescriptor;

// a channel's index
#define AC97_CHANNEL_ANALOG 0
#define AC97_CHANNEL_SPDIF 1
#define AC97_CHANNELS 2
#define AC97_DESCRIPTORS 32 // the most entries in a channel's ring

// called with the channel's context for each entry it has played
typedef void(__stdcall *Ac97Callback)(void *pvContext);

// both channels use the default loop mode with no flags set. AC97_CHANNEL_QUEUE
// plays each entry once and calls Reset when fewer than two remain
#define AC97_CHANNEL_QUEUE 0x1
// the next AddBuffer replaces the last entry
#define AC97_CHANNEL_REPLACE_LAST 0x2

// pass to CAc97Channel::Start to resume at the current hardware position
#define AC97_KEEP_PLACE 0xffffffff
// the S/PDIF channel's control words, for samples and for AC-3
#define AC97_SPDIF_PCM 0x2000000
#define AC97_SPDIF_AC3 0x2000002

// a bus-master channel, which CAc97Device::CreateChannel makes
class CAc97Channel
{
  public:
    DWORD m_dwIndex; // AC97_CHANNEL_ANALOG or AC97_CHANNEL_SPDIF
    DWORD m_dwPlayed; // the count of samples in the entries it has played
    CAc97Device *m_pDevice;
    DWORD m_dwFlags;
    Ac97Callback m_pfnCallback; // or null
    void *m_pvContext;
    Ac97BufferDescriptor *m_paDescriptors; // the ring, in contiguous memory
    DWORD m_dwDescriptorsPhysical;
    void *m_pvSilence; // for AC97_CHANNEL_QUEUE, else null. nothing plays it
    BYTE m_bCount; // the entries in the ring
    BYTE m_bCurrent; // the index of the one it plays
    DWORD m_dwSpdifControl;
    DWORD unk_2c; // set to 0, and never read

    CAc97Channel(DWORD dwIndex, CAc97Device *pDevice)
    {
        m_dwIndex = dwIndex;
        m_dwSpdifControl = AC97_SPDIF_PCM;
        m_pDevice = pDevice;
    }
    ~CAc97Channel();
    // the memory is zeroed, so a member that no constructor sets starts at 0
    static void *operator new(DSOUND_OBJECT_SIZE size)
    {
        return dsound_alloc(DSOUND_TAG_OBJECT, size, 1);
    }
    static void operator delete(void *memory)
    {
        dsound_free(memory);
    }

    // allocate the ring, and take the flags, the callback and its context. it
    // fails with E_OUTOFMEMORY, and the channel can then only be deleted
    HRESULT Initialize(DWORD dwFlags, Ac97Callback pfnCallback,
                       void *pvContext);
    void Stop();
    // start at byte dwBytes of the current entry, or resume at the current
    // hardware position with AC97_KEEP_PLACE
    void Start(DWORD dwBytes);
    // stop the channel, and set its registers up again to play the same
    // entries. it never returns unless the hardware resets at once
    void ResetBusMaster();
    // stop the channel and empty its ring. fClearCounts zeroes m_dwPlayed
    void Reset(BOOL fClearCounts);
    // take the bCount entries from bCurrent as the ones to play. an index wraps
    // at the ring's end with AC97_CHANNEL_QUEUE, and otherwise at bCount.
    // fSetCurrent gives the hardware the first entry, and fSetLast the last
    void SetEntries(BYTE bCurrent, BYTE bCount, BOOL fSetCurrent,
                    BOOL fSetLast);
    // set the S/PDIF channel's control word. the analog channel ignores it
    void SetSpdifControl(DWORD dwControl);
    // move the hardware to byte dwBytes of the current entry
    void SetPlayed(DWORD dwBytes);
    // append dwBytes of sample data at physical address dwPhysical.
    // AC97_CHANNEL_REPLACE_LAST replaces the last entry instead. without
    // AC97_CHANNEL_QUEUE, the channel must be on its first entry (unchecked)
    void AddBuffer(DWORD dwPhysical, DWORD dwBytes);
    // count the current entry as played, go on to the next and call the
    // callback. a channel with no entries does nothing
    void OnBufferComplete();
};

// CAc97Device's flag: the interrupt calls OnBufferComplete itself, and queues
// no DPC to do it
#define AC97_DEVICE_IN_INTERRUPT 0x1

// CAc97Device::ServiceInterrupt's result, with 1 << i added for each channel i
// that played an entry
#define AC97_INTERRUPT_SERVICED 0x80000000

// the second index of CAc97Device::m_abCounts
#define AC97_COUNT_INTERRUPT 0 // completed entries counted by the interrupt
#define AC97_COUNT_COLLECTED 1 // completed entries collected by the DPC
#define AC97_COUNTS 2

// the controller, of which there is one, embedded in CMcpxCore
class CAc97Device
{
  public:
    // the channels, which the device deletes, or null
    CAc97Channel *m_apChannels[AC97_CHANNELS];
    DWORD m_dwFlags; // AC97_DEVICE_IN_INTERRUPT, or 0
    HAL_SHUTDOWN_REGISTRATION m_ShutdownRegistration;
    KDPC m_Dpc;
    // the entries each channel played that OnBufferComplete hasn't counted
    BYTE m_abCounts[AC97_CHANNELS][AC97_COUNTS];

    CAc97Device();
    ~CAc97Device();
    // bring up the codec and connect the interrupt. a codec that doesn't come
    // out of reset is DSERR_NODRIVER, and any other failure E_FAIL. Terminate,
    // which the destructor calls, cleans up after a failure
    HRESULT Initialize(DWORD dwFlags);
    // make the channel dwIndex, which must not be there yet, unchecked. it goes
    // in *ppChannel too, unless ppChannel is null. it fails with
    // E_OUTOFMEMORY
    HRESULT CreateChannel(DWORD dwIndex, CAc97Channel **ppChannel);
    void DeleteChannel(DWORD dwIndex); // ignore an empty slot
    // disconnect the interrupt, and delete both channels. a second call does
    // nothing
    void Terminate();
    // these return whether the codec was ready, after at most 20 ms
    static BOOL ResetCodec(); // take it out of reset
    static BOOL WaitForCodec(); // wait until it takes a write
    // write the register of word index dwRegister, if the codec is ready
    static BOOL WriteCodec(DWORD dwRegister, WORD wValue);
    HRESULT PowerUpCodec(); // fails with E_FAIL
    // return zero if the interrupt came from another device. otherwise return
    // AC97_INTERRUPT_SERVICED with one bit per channel serviced
    DWORD ServiceInterrupt();
    // collect the interrupt's counts. the interrupt must be held off
    void CollectCounts();
    // tell each channel of every entry counted
    void ServiceCounts();

    // the kernel's callbacks
    static BOOLEAN __stdcall CollectCountsRoutine(void *pvContext);
    static BOOLEAN __stdcall InterruptService(KINTERRUPT *pInterrupt,
                                              void *pvContext);
    static void __stdcall InterruptDpc(KDPC *pDpc, void *pvContext,
                                       void *pvArgument1, void *pvArgument2);
    static void __stdcall
    ShutdownNotification(HAL_SHUTDOWN_REGISTRATION *pRegistration);
};

#endif
