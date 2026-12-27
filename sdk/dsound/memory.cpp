// DirectSound allocation and wave format conversion to VoiceFormat

#include <dsound.h>
#include <guiddef.h>
#include <string.h>
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "dsound/section.h"
#include "dsound/heap.h"
#include "dsound/memory.h"
#include "dsound/settings.h"
#include "xboxkrnl/memory.h"

// the word before a block dsound_alloc took from the pool, "pool" in memory
#define POOL_BLOCK_TAG 'loop'

#define ADPCM_BITS_PER_SAMPLE 4

// IMA ADPCM's tables, which no code reads: the change to the step index for
// each nibble, and the step for each index
short adpcm_index_changes[16] = {
#include "dsound/memory/adpcm_index_changes.inc"
};

short adpcm_steps[89] = {
#include "dsound/memory/adpcm_steps.inc"
};

GUID KSDATAFORMAT_SUBTYPE_XBOX_ADPCM = {
#include "dsound/memory/KSDATAFORMAT_SUBTYPE_XBOX_ADPCM.inc"
};

GUID KSDATAFORMAT_SUBTYPE_PCM = {
#include "dsound/memory/KSDATAFORMAT_SUBTYPE_PCM.inc"
};

// byte counts for pool and contiguous allocations. the allocator updates both
// through pointers
ULONG pool_bytes;

ULONG contiguous_bytes;

CSlopHeap *dsound_slop_heap;

ULONG *contiguous_bytes_counter;

ULONG *pool_bytes_counter;

MemoryCountLink pool_bytes_link(&pool_bytes_counter, &pool_bytes);

MemoryCountLink contiguous_bytes_link(&contiguous_bytes_counter,
                                      &contiguous_bytes);

void *dsound_pool_alloc(ULONG tag, ULONG size, BOOL zero)
{
    void *memory = ExAllocatePoolWithTag(size, tag);
    if (memory) {
        ULONG block_size = ExQueryPoolBlockSize(memory);
        *pool_bytes_counter += block_size;
        if (zero) {
            memset(memory, 0, block_size);
        }
    }
    return memory;
}

void dsound_pool_free(void *memory)
{
    *pool_bytes_counter -= ExQueryPoolBlockSize(memory);
    ExFreePool(memory);
}

void *dsound_contiguous_alloc(ULONG size, ULONG alignment, ULONG protect,
                              BOOL zero)
{
    void *memory =
        MmAllocateContiguousMemoryEx(size, 0, MAXULONG_PTR, alignment, protect);
    if (memory) {
        ULONG allocation_size = MmQueryAllocationSize(memory);
        *contiguous_bytes_counter += allocation_size;
        if (zero) {
            memset(memory, 0, allocation_size);
        }
    }
    return memory;
}

void dsound_contiguous_free(void *memory)
{
    *contiguous_bytes_counter -= MmQueryAllocationSize(memory);
    MmFreeContiguousMemory(memory);
}

void *dsound_alloc(ULONG tag, ULONG size, BOOL zero)
{
    void *memory;
    if (dsound_slop_heap) {
        memory = dsound_slop_heap->Alloc(size);
        if (memory && zero) {
            memset(memory, 0, size);
        }
    } else {
        memory = 0;
    }
    if (!memory) {
        memory = dsound_pool_alloc(tag, size + sizeof(DWORD), zero);
        if (memory) {
            *(DWORD *)memory = POOL_BLOCK_TAG;
            memory = (DWORD *)memory + 1;
        }
    }
    return memory;
}

void dsound_free(void *memory)
{
    DWORD *header = (DWORD *)memory - 1;
    if (*header == POOL_BLOCK_TAG) {
        dsound_pool_free(header);
    } else if (*header == SLOP_BLOCK_TAG && dsound_slop_heap) {
        dsound_slop_heap->Free(memory);
    }
}

void dsound_copy_pcm_format(VoiceFormat *pFormat,
                            const WAVEFORMATEX *pwfxFormat)
{
    pFormat->wFormatTag = WAVE_FORMAT_PCM;
    pFormat->bChannelCount = pwfxFormat->nChannels;
    pFormat->bBitsPerSample = pwfxFormat->wBitsPerSample;
    pFormat->dwSamplesPerSec = pwfxFormat->nSamplesPerSec;
    pFormat->dwBlockAlign = (BYTE)pwfxFormat->nBlockAlign;
}

void dsound_copy_adpcm_format(VoiceFormat *pFormat,
                              const WAVEFORMATEX *pwfxFormat)
{
    pFormat->wFormatTag = WAVE_FORMAT_XBOX_ADPCM;
    pFormat->bChannelCount = pwfxFormat->nChannels;
    pFormat->bBitsPerSample = ADPCM_BITS_PER_SAMPLE;
    pFormat->dwSamplesPerSec = pwfxFormat->nSamplesPerSec;
    pFormat->dwBlockAlign = (BYTE)pwfxFormat->nBlockAlign;
}

DWORD dsound_copy_extensible_format(VoiceFormat *pFormat,
                                    const WAVEFORMATEXTENSIBLE *pwfxFormat)
{
    if (!memcmp(&pwfxFormat->SubFormat, &KSDATAFORMAT_SUBTYPE_PCM,
                sizeof(GUID))) {
        dsound_copy_pcm_format(pFormat, &pwfxFormat->Format);
    } else if (!memcmp(&pwfxFormat->SubFormat, &KSDATAFORMAT_SUBTYPE_XBOX_ADPCM,
                       sizeof(GUID))) {
        dsound_copy_adpcm_format(pFormat, &pwfxFormat->Format);
    }
    return pwfxFormat->dwChannelMask;
}

DWORD dsound_copy_format(VoiceFormat *pFormat, const WAVEFORMATEX *pwfxFormat)
{
    DWORD dwChannelMask = 0;
    switch (pwfxFormat->wFormatTag) {
    case WAVE_FORMAT_PCM:
        dsound_copy_pcm_format(pFormat, pwfxFormat);
        break;
    case WAVE_FORMAT_XBOX_ADPCM:
        dsound_copy_adpcm_format(pFormat, pwfxFormat);
        break;
    case WAVE_FORMAT_EXTENSIBLE:
        dwChannelMask = dsound_copy_extensible_format(
            pFormat, (const WAVEFORMATEXTENSIBLE *)pwfxFormat);
        break;
    }
    return dwChannelMask;
}
