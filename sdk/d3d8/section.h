// include before the first definition in each Direct3D source. D3D contains
// code, constants and mutable data in that order
#ifndef D3D8_SECTION_H
#define D3D8_SECTION_H

#ifndef NGB_ARM64
#pragma code_seg("D3D")
#pragma const_seg("D3D_RD")
#pragma data_seg("D3D_RW")
#pragma bss_seg("D3D_ZI")
#pragma comment(linker, "/merge:D3D_RD=D3D /merge:D3D_RW=D3D")
#pragma comment(linker, "/merge:D3D_ZI=D3D /section:D3D,ERW")
#endif

#endif
