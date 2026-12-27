// programs and memory map for the encoder DSP, which feeds both analog and
// digital outputs
#ifndef DSOUND_EP_DSP_H
#define DSOUND_EP_DSP_H
#include <windef.h>
#include <winnt.h>

#include "dsound/core.h"
#include "dsound/dsp.h"
#include "dsound/memory.h"

class CMcpxGpDsp;
struct McpxEpMap;

// the first four of the encoder's command words
struct McpxEpCommand {
    DWORD unk_0;
    // the library sets these two to 0
    DWORD unk_4;
    DWORD unk_8;
    // an EP_DOWNMIX_, set only for mono or stereo speakers without AC-3
    DWORD dwDownmix;
};
#define EP_DOWNMIX_MONO 1
#define EP_DOWNMIX_STEREO 2

#define EP_MAP_OFFSET 0x400 // byte offset of the map in encoder memory
// the encoder's last pages of memory, which the global processor sees too
#define EP_SHARED_PAGES 3

// the encoder's manager, which CMcpxCore makes and owns
class CMcpxEpDsp
{
  public:
    CMcpxDsp *m_pDsp;
    CMcpxGpDsp *m_pGpDsp; // CMcpxCore owns it
    McpxEpCommand *m_pCommand; // in the encoder's memory

    CMcpxEpDsp();
    ~CMcpxEpDsp();
    // the memory is zeroed, so a member that no constructor sets starts at 0
    static void *operator new(DSOUND_OBJECT_SIZE size)
    {
        return dsound_alloc(DSOUND_TAG_OBJECT, size, 1);
    }
    static void operator delete(void *memory)
    {
        dsound_free(memory);
    }

    // write the encoder's programs and its map into its memory, and share its
    // last pages with pGpDsp's processor. an allocation goes unchecked. every
    // other method needs this first
    void Initialize(CMcpxGpDsp *pGpDsp);
    McpxEpCommand *GetCommand();
    McpxEpMap *GetMap()
    {
        return (McpxEpMap *)((BYTE *)m_pDsp->m_pMemory->pvBase + EP_MAP_OFFSET);
    }
    // Initialize's last step: map the EP_SHARED_PAGES pages from byte dwAddress
    // of the encoder's memory into the global processor's too
    void MapSharedPages(DWORD dwAddress);
    // tell the encoder an output's FIFO, and the FIFO's size in bytes
    void SetAnalogOutput(DWORD dwFifo, DWORD dwBytes);
    void SetDigitalOutput(DWORD dwFifo, DWORD dwBytes);
};

// return the bytes of memory the encoder needs ahead of its EP_SHARED_PAGES
DWORD dsound_ep_memory_size(void);

#endif
