// APU registers and memory shared by the voice processor, both signal
// processors and the AC'97 controller
#ifndef DSOUND_CORE_H
#define DSOUND_CORE_H
#include <windef.h>
#include <winnt.h>

#include "dsound/ac97.h"
#include "dsound/memory.h"

class CDirectSoundSettings;
class CMcpxEpDsp;
class CMcpxGpDsp;
class CSlopHeap;

// a register of the APU, by its offset. a PAPU_ name is the hardware's own
#ifdef NGB_ARM64
// a Mac has no APU. the port supplies this, and it ends the run
volatile DWORD &mcpx_register(DWORD offset);
#define MCPX_REG(offset) mcpx_register(offset)
#else
#define MCPX_REG(offset) (*(volatile DWORD *)(0xfe800000 + (offset)))
#endif
// a method of the voice processor, by its offset. a PIO_ name is the hardware's
// own. methods go through a FIFO. a method that sets a hardware voice's word
// acts on the one last given to PIO_SET_CURRENT_VOICE
#ifdef NGB_ARM64
#define MCPX_VP_REG(offset) mcpx_register(0x20000 + (offset))
#else
#define MCPX_VP_REG(offset) (*(volatile DWORD *)(0xfe820000 + (offset)))
#endif
#define PIO_FREE 0x10 // the FIFO's room, in bytes
// wait until the FIFO has room for this many methods, each a word
#define MCPX_VP_WAIT(words)                                                    \
    do {                                                                       \
        while ((MCPX_VP_REG(PIO_FREE) >> 2) < (words))                         \
            ;                                                                  \
    } while (0)
#define MCPX_VP_WAIT_BYTES(bytes)                                              \
    do {                                                                       \
        while ((MCPX_VP_REG(PIO_FREE) & ~3) < (bytes))                         \
            ;                                                                  \
    } while (0)

// contiguous block of APU working memory
struct McpxMemoryBlock {
    void *pvBase;
    DWORD dwPhysical;
    DWORD dwSize; // in bytes
    // FALSE if the slop heap took the unused part of the final page. the slop
    // heap then frees the entire block
    BOOL fOwned;
};

// the blocks of apu_memory
enum McpxBlock {
    MCPX_BLOCK_GP_OUTPUT, // what the global processor puts out
    // the encoder's outputs, one after the other, by encoder_fifo_sizes
    MCPX_BLOCK_EP_OUTPUT,
    MCPX_BLOCK_FENCE, // the word CMcpxApu::SynchronizeFrontEnd waits for
    MCPX_BLOCK_VOICES, // a McpxHardwareVoice for each hardware voice
    MCPX_BLOCK_NOTIFICATIONS, // every McpxNotification
    // the next four are the voice processor's. the library never reads them
    MCPX_BLOCK_SGES, // its MCPX_SGES scatter-gather entries
    MCPX_BLOCK_SSLS, // its streams' segment lists
    MCPX_BLOCK_HRTF_TARGET, // the HRIRs its 3D voices move to
    MCPX_BLOCK_HRTF_CURRENT, // the HRIRs its 3D voices have now
    MCPX_BLOCK_GP_OUTPUT_PAGES, // page table for MCPX_BLOCK_GP_OUTPUT
    MCPX_BLOCK_EP_OUTPUT_PAGES,
    // MIXBIN_SAMPLES samples of each mix bin from DSMIXBIN_FXSEND_0, which a
    // VOICE_PLAYS_INPUT voice reads
    MCPX_BLOCK_MIXBINS,
    // CMcpxDsp::Initialize indexes the page table as the entry immediately
    // after the processor memory in apu_memory
    MCPX_BLOCK_GP_MEMORY,
    MCPX_BLOCK_GP_PAGES,
    MCPX_BLOCK_EP_MEMORY,
    MCPX_BLOCK_EP_PAGES,
    MCPX_BLOCKS
};
#define MIXBIN_SAMPLES 32

#define MCPX_SGES 0x800
// the entry that maps MCPX_BLOCK_MIXBINS. the heap hands out the others
#define MCPX_SGE_MIXBINS (MCPX_SGES - 1)
// the methods that map a scatter-gather entry: its index, and then the physical
// address of its page
#define PIO_SET_CURRENT_INBUF_SGE 0x804
#define PIO_SET_CURRENT_INBUF_SGE_OFFSET 0x808

#define PAPU_FECTL 0x1100 // the front end's control and status
#define PAPU_XGSCNT 0x200c // one of the setup engine's counts

// the reset registers of the global processor and the encoder, and what the
// library writes there. it starts a processor with DSP_HELD and then DSP_RUN
#define PAPU_GPRST 0x3fffc
#define PAPU_EPRST 0x5fffc
#define DSP_OFF 0x0
#define DSP_HELD 0x1
#define DSP_RUN 0x3
// processor startup timeout in microseconds
#define DSP_START_MICROSECONDS 10000

// the registers for output FIFO i give its start, end and next write position.
// all three are byte offsets from the start of the signal processor's block,
// MCPX_BLOCK_GP_OUTPUT or MCPX_BLOCK_EP_OUTPUT
#define PAPU_GPOFBASE(i) (0x3024 + (i) * 0x10)
#define PAPU_GPOFEND(i) (0x3028 + (i) * 0x10)
#define PAPU_GPOFCUR(i) (0x302c + (i) * 0x10)
#define PAPU_EPOFBASE(i) (0x4024 + (i) * 0x10)
#define PAPU_EPOFEND(i) (0x4028 + (i) * 0x10)
#define PAPU_EPOFCUR(i) (0x402c + (i) * 0x10)

// CMcpxCore::AllocateMemory allocates the blocks, and the core's destructor
// frees them. at any other time each pvBase is null
extern McpxMemoryBlock apu_memory[MCPX_BLOCKS];
// the encoder's outputs, by the index of their FIFO
#define EP_ANALOG 0
#define EP_DIGITAL 1
#define EP_OUTPUTS 2
extern const DWORD encoder_fifo_sizes[EP_OUTPUTS]; // in bytes, whole pages
// byte offset at which the encoder starts in each output. both AC'97 channels
// play from offset zero
#define EP_ANALOG_LEAD 0x600
#define EP_DIGITAL_LEAD 0x1800

// CMcpxCore::SetFrontEndMode preserves the current run state when enabling or
// disabling traps
enum McpxFrontEndMode {
    FRONT_END_HALT,
    FRONT_END_RUN,
    FRONT_END_TRAP, // let it trap methods for the library to handle
    FRONT_END_NO_TRAP // nothing asks for this one
};

// for CMcpxCore::SetSetupEngineMode. the first four are the values of the
// engine's two mode bits
enum McpxSetupEngineMode {
    SETUP_ENGINE_STOP,
    SETUP_ENGINE_RUN,
    SETUP_ENGINE_MODE_2, // nothing asks for this one or the next
    SETUP_ENGINE_MODE_3,
    // these set and clear the low three bits of the engine's control
    SETUP_ENGINE_LOW_BITS_SET,
    SETUP_ENGINE_LOW_BITS_CLEAR // nothing asks for this one
};

// the APU's hardware, the second base of the one CMcpxApu. it owns the managers
// of the signal processors, which are null until InitializeProcessors
class CMcpxCore
{
  public:
    CDirectSoundSettings *m_pSettings; // a reference
    CSlopHeap *m_pSlopHeap; // a reference, or null until AllocateMemory
    CMcpxGpDsp *m_pGpDsp;
    CMcpxEpDsp *m_pEpDsp;
    CAc97Device m_Ac97;

    CMcpxCore(CDirectSoundSettings *pSettings);
    virtual ~CMcpxCore();
    static void operator delete(void *memory)
    {
        dsound_free(memory);
    }

    // bring the APU up from a Reset, with both channels playing. it returns the
    // first failure, and leaves what it made for the destructor
    HRESULT Initialize();

    // initialization order. if AllocateMemory returns E_OUTOFMEMORY,
    // it keeps any blocks already allocated
    HRESULT AllocateMemory();
    HRESULT InitializeRegisters(); // returns DS_OK
    HRESULT InitializeVoiceProcessor(); // returns DS_OK
    // create two looping channels. the analog channel plays the analog output.
    // S/PDIF uses the digital output with DSSPEAKER_ENABLE_AC3 and the analog
    // output otherwise
    HRESULT InitializeAc97();
    // start both signal processors, and wait DSP_START_MICROSECONDS
    HRESULT InitializeProcessors();

    // restart a signal processor from DSP_HELD. the first call allocates a
    // manager. allocation failure returns E_OUTOFMEMORY but still starts the
    // processor
    HRESULT InitializeGlobalProcessor();
    HRESULT InitializeEncodeProcessor();
    // give the setup engine its first registers, and the encoder its place in
    // each output
    void InitializeSetupEngine();
    // let the APU raise its interrupt, or stop it
    void EnableInterrupts(BOOL fEnable);
    // set or clear bit 0 of APU register 0x1510 according to fSet. keep it set
    // during the fence write and from Reset until InitializeRegisters
    void SetRegister1510(BOOL fSet);
    void SetFrontEndMode(McpxFrontEndMode eMode);
    void SetSetupEngineMode(McpxSetupEngineMode eMode);
    // with fHold set, request a hold and wait less than a millisecond. return
    // TRUE even on timeout. if the front end or setup engine is stopped, skip
    // the hold and return FALSE. clearing fHold resumes the processor and
    // returns FALSE
    BOOL HoldVoiceProcessor(BOOL fHold);
    // halt the APU, empty the voice lists and Terminate the controller
    void Reset();
};

#endif
