// the global processor, which runs the title's effects: its boot image, the
// effects image the title downloads, and the state of each effect
#ifndef DSOUND_GP_DSP_H
#define DSOUND_GP_DSP_H
#include <dsound.h>
#include <windef.h>
#include <winnt.h>

#include "dsound/core.h"
#include "dsound/memory.h"

class CMcpxDsp;
struct DspImageBlock;

// where DspCommand lies in the processor's memory, and in an image. an image's
// code follows it
#define GP_COMMAND_OFFSET 0x800

// what the library last asked of the processor
struct DspCommand {
    // the first word of the state to commit, counted from dwStateStart
    DWORD dwCommitStart;
    // where the state starts, in words from the code's start
    DWORD dwStateStart;
    DWORD dwCommitAddress; // processor byte address of dwCommitStart
    DWORD dwCommitWords;
    // a DSP_COMMAND_. the processor clears it when it has done as asked
    volatile DWORD dwCommand;
    DWORD unk_14; // set by the image. the library only copies it
};
#define DSP_COMMAND_NONE 0
#define DSP_COMMAND_COMMIT 2 // take the state to commit
#define DSP_COMMAND_LOADED 3 // the effects are in place

// CMcpxGpDsp::m_dwDirtyStart while nothing waits to be committed. it is the
// first byte past the processor's own memory
#define GP_DIRTY_NONE 0x8000

// the global processor's manager, which CMcpxCore makes and owns
class CMcpxGpDsp
{
  public:
    // processor addresses assigned by MapEncoderPages and MapMixBinPage.
    // neither address is read back
    DWORD m_dwEncoderPagesAddress;
    DWORD m_dwMixBinPageAddress;
    CMcpxDsp *m_pDsp;
    DspImageBlock *m_pBootImage;
    DWORD unk_10; // set to 0, and never read
    DWORD unk_14; // set to 0x1000, and never read
    // the DS3D_DEFERRED state not yet committed, in bytes of the memory
    DWORD m_dwDirtyStart; // or GP_DIRTY_NONE
    DWORD m_dwDirtyLength;
    // the image's effects, with their addresses turned into the library's. it
    // is null before the first image. after a failed load it is null or all
    // zeros
    DSEFFECTIMAGEDESC *m_pImageDesc;
    // a copy of the command block after an image's load. nothing reads it
    DspCommand m_Command;

    CMcpxGpDsp();
    ~CMcpxGpDsp();
    // the memory is zeroed, so a member that no constructor sets starts at 0
    static void *operator new(DSOUND_OBJECT_SIZE size)
    {
        return dsound_alloc(DSOUND_TAG_OBJECT, size, 1);
    }
    static void operator delete(void *memory)
    {
        dsound_free(memory);
    }

    // write the boot image into the processor's memory. the allocations of
    // m_pBootImage and m_pDsp go unchecked
    void Initialize();
    // map the first page of each block after the private processor pages. call
    // MapEncoderPages and MapMixBinPage before the first LoadImage
    void MapEncoderPages(const McpxMemoryBlock *paBlocks, DWORD dwCount);
    void MapMixBinPage(const McpxMemoryBlock *paBlocks, DWORD dwCount);

    // replace the effects image without validating it and wait for the
    // processor to load it. if ppImageDesc is nonnull, return m_pImageDesc
    // there. the next load frees the description. E_OUTOFMEMORY leaves no
    // effects loaded. a later load can return DS_OK without scratch space
    HRESULT LoadImage(const void *pvImageBuffer, DWORD dwImageSize,
                      DSEFFECTIMAGEDESC **ppImageDesc);
    // LoadImage's last step: decrypt the image it wrote into the processor's
    // memory, and hand it over. pbImage goes unread
    HRESULT LoadEffects(const BYTE *pbImage);

    // the calls below need an image loaded, unchecked. those that take a
    // dwEffectIndex fail with DSERR_INVALIDCALL past the image's last effect.
    // dwOffset is in bytes of the effect's state
    HRESULT GetEffectMap(DWORD dwEffectIndex, DSEFFECTMAP **ppMap);
    // write effect state. DS3D_DEFERRED collects writes in one range including
    // gaps until CommitEffectData(0, 0). overlapping writes can extend the
    // commit beyond the end of the pending range
    HRESULT SetEffectData(DWORD dwEffectIndex, DWORD dwOffset,
                          const void *pvData, DWORD dwDataSize, DWORD dwApply);
    // read an effect's state as the processor has it
    HRESULT GetEffectData(DWORD dwEffectIndex, DWORD dwOffset, void *pvData,
                          DWORD dwDataSize);
    // wait for the previous command, then commit dwSize bytes of state starting
    // at processor byte address dwAddress. zero size commits the pending
    // deferred writes. either operation clears the pending range
    void CommitEffectData(DWORD dwAddress, DWORD dwSize);
};

#endif
