// the encoder: its programs, its memory's layout, and the map it is given

#include <windef.h>
#include <xboxkrnl.h>
#include "dsound/section.h"
#include "dsound/core.h"
#include "dsound/dsp.h"
#include "dsound/ep_dsp.h"
#include "dsound/gp_dsp.h"

// the sizes of the encoder's images, in words
#define EP_DATA_WORDS 0xc8
#define EP_LOADER_WORDS 0x17f
#define EP_PROGRAM_0_WORDS 0x2f2
#define EP_PROGRAM_1_WORDS 0x862
#define EP_PROGRAM_2_WORDS 0x652
#define EP_PROGRAM_3_WORDS 0x6d3
#define EP_PROGRAM_4_WORDS 0xbc
#define EP_PROGRAM_5_WORDS 0xc9
#define EP_COMMAND_WORDS 0x18
#define EP_PROGRAMS 6
// the encoder's memory holds its data, the map, the loader, the programs one
// after another, the command words and the scratch, in that order
#define EP_LOADER_OFFSET 0x600 // in bytes
#define EP_PROGRAMS_START 0x300 // in words
#define EP_SCRATCH_WORDS 0x2000
// half the words of the shared pages, though all of them are mapped
#define EP_SHARED_WORDS 0x600

struct McpxEpProgram {
    DWORD dwAddress;
    DWORD dwWords;
};

// the encoder's map of memory and outputs. each address and size is in words
struct McpxEpMap {
    DWORD dwWords; // the map's own size
    DWORD dwProgramCount;
    McpxEpProgram aPrograms[EP_PROGRAMS];
    DWORD dwSharedAddress;
    DWORD dwSharedWords;
    DWORD dwAnalogFifo; // the FIFO's index
    DWORD dwAnalogWords;
    DWORD dwDigitalFifo;
    DWORD dwDigitalWords;
    DWORD dwCommandAddress;
    DWORD dwCommandWords;
    // the library sets these five, and reads none of them
    DWORD unk_58[2]; // 0
    DWORD unk_60; // 1
    DWORD unk_64; // 0
    DWORD unk_68; // 1
    DWORD unk_6c; // 0
    DWORD unk_70[6];
    DWORD dwScratchAddress;
    DWORD dwScratchWords;
};

// the encoder's images have a section of their own
#pragma data_seg("DOLBY")
#pragma comment(linker, "/section:DOLBY,ER")

DWORD ep_data[EP_DATA_WORDS] = {
#include "dsound/ep_dsp/ep_data.inc"
};

DWORD ep_loader[EP_LOADER_WORDS] = {
#include "dsound/ep_dsp/ep_loader.inc"
};

DWORD ep_program_0[EP_PROGRAM_0_WORDS] = {
#include "dsound/ep_dsp/ep_program_0.inc"
};

DWORD ep_program_1[EP_PROGRAM_1_WORDS] = {
#include "dsound/ep_dsp/ep_program_1.inc"
};

DWORD ep_program_2[EP_PROGRAM_2_WORDS] = {
#include "dsound/ep_dsp/ep_program_2.inc"
};

DWORD ep_program_3[EP_PROGRAM_3_WORDS] = {
#include "dsound/ep_dsp/ep_program_3.inc"
};

DWORD ep_program_4[EP_PROGRAM_4_WORDS] = {
#include "dsound/ep_dsp/ep_program_4.inc"
};

DWORD ep_program_5[EP_PROGRAM_5_WORDS] = {
#include "dsound/ep_dsp/ep_program_5.inc"
};

DWORD ep_commands[EP_COMMAND_WORDS] = {
#include "dsound/ep_dsp/ep_commands.inc"
};
#pragma data_seg("DSOUNDRW")

DWORD dsound_ep_memory_size(void)
{
    return (EP_PROGRAMS_START + EP_PROGRAM_0_WORDS + EP_PROGRAM_1_WORDS +
            EP_PROGRAM_2_WORDS + EP_PROGRAM_3_WORDS + EP_PROGRAM_4_WORDS +
            EP_PROGRAM_5_WORDS + EP_COMMAND_WORDS + EP_SCRATCH_WORDS) *
           sizeof(DWORD);
}

// set *ppdwCode to program dwIndex and *pdwWords to its count of words, or both
// to 0 past the last
void dsound_ep_program(DWORD dwIndex, const DWORD **ppdwCode, DWORD *pdwWords)
{
    switch (dwIndex) {
    case 0:
        *ppdwCode = ep_program_0;
        *pdwWords = EP_PROGRAM_0_WORDS;
        break;
    case 1:
        *ppdwCode = ep_program_1;
        *pdwWords = EP_PROGRAM_1_WORDS;
        break;
    case 2:
        *ppdwCode = ep_program_2;
        *pdwWords = EP_PROGRAM_2_WORDS;
        break;
    case 3:
        *ppdwCode = ep_program_3;
        *pdwWords = EP_PROGRAM_3_WORDS;
        break;
    case 4:
        *ppdwCode = ep_program_4;
        *pdwWords = EP_PROGRAM_4_WORDS;
        break;
    case 5:
        *ppdwCode = ep_program_5;
        *pdwWords = EP_PROGRAM_5_WORDS;
        break;
    default:
        *ppdwCode = 0;
        *pdwWords = 0;
        break;
    }
}

CMcpxEpDsp::CMcpxEpDsp()
{
    m_pGpDsp = 0;
    m_pDsp = 0;
    m_pCommand = 0;
}

McpxEpCommand *CMcpxEpDsp::GetCommand()
{
    return m_pCommand;
}

void CMcpxEpDsp::MapSharedPages(DWORD dwAddress)
{
    McpxMemoryBlock aBlocks[EP_SHARED_PAGES];
    GetMap()->dwSharedAddress = dwAddress / sizeof(DWORD);
    GetMap()->dwSharedWords = EP_SHARED_WORDS;
    for (DWORD i = 0; i < EP_SHARED_PAGES; i++) {
        aBlocks[i].pvBase = (BYTE *)m_pDsp->m_pMemory->pvBase + dwAddress;
        aBlocks[i].dwPhysical = m_pDsp->m_pMemory->dwPhysical + dwAddress;
        aBlocks[i].dwSize = PAGE_SIZE;
        dwAddress += PAGE_SIZE;
    }
    m_pGpDsp->MapEncoderPages(aBlocks, EP_SHARED_PAGES);
}

void CMcpxEpDsp::SetAnalogOutput(DWORD dwFifo, DWORD dwBytes)
{
    GetMap()->dwAnalogFifo = dwFifo;
    GetMap()->dwAnalogWords = dwBytes / sizeof(DWORD);
}

void CMcpxEpDsp::SetDigitalOutput(DWORD dwFifo, DWORD dwBytes)
{
    GetMap()->dwDigitalFifo = dwFifo;
    GetMap()->unk_60 = 1;
    GetMap()->unk_68 = 1;
    GetMap()->dwDigitalWords = dwBytes / sizeof(DWORD);
}

CMcpxEpDsp::~CMcpxEpDsp()
{
    // @hack redundant: a test that delete makes, and a clear nothing reads
    if (m_pDsp) {
        delete m_pDsp;
        m_pDsp = 0;
    }
}

void CMcpxEpDsp::Initialize(CMcpxGpDsp *pGpDsp)
{
    m_pGpDsp = pGpDsp;
    m_pDsp = new CMcpxDsp(FALSE);
    // @bug memory: the allocation is used unchecked
    m_pDsp->Initialize(0);
    m_pDsp->Write(0, ep_data, sizeof(ep_data));
    const DWORD *pdwCode = ep_loader;
    DWORD dwWords = EP_LOADER_WORDS;
    m_pDsp->Write(EP_LOADER_OFFSET, pdwCode, dwWords * sizeof(DWORD));
    McpxEpMap map;
    map.dwWords = sizeof(map) / sizeof(DWORD);
    map.dwProgramCount = EP_PROGRAMS;
    DWORD dwWord = EP_PROGRAMS_START;
    for (DWORD i = 0; i < EP_PROGRAMS; i++) {
        dsound_ep_program(i, &pdwCode, &dwWords);
        m_pDsp->Write(dwWord * sizeof(DWORD), pdwCode, dwWords * sizeof(DWORD));
        map.aPrograms[i].dwAddress = dwWord;
        map.aPrograms[i].dwWords = dwWords;
        dwWord += dwWords;
    }
    map.dwCommandAddress = dwWord;
    map.dwCommandWords = EP_COMMAND_WORDS;
    m_pDsp->Write(dwWord * sizeof(DWORD), ep_commands, sizeof(ep_commands));
    m_pCommand = (McpxEpCommand *)((BYTE *)m_pDsp->m_pMemory->pvBase +
                                   dwWord * sizeof(DWORD));
    map.unk_58[0] = 0;
    map.unk_58[1] = 0;
    map.unk_64 = 0;
    map.unk_6c = 0;
    map.dwScratchAddress = dwWord + EP_COMMAND_WORDS;
    map.dwScratchWords = EP_SCRATCH_WORDS;
    // @bug uninitialized: nothing ever sets unk_70, so those six words hold
    // what the stack held. later calls set the map's other fields
    m_pDsp->Write(EP_MAP_OFFSET, &map, sizeof(map));
    MapSharedPages(apu_memory[MCPX_BLOCK_EP_MEMORY].dwSize -
                   EP_SHARED_PAGES * PAGE_SIZE);
}
