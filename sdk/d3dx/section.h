// each D3DX source file includes this header before its first definition to put
// its code in the D3DX section
#ifndef D3DX_SECTION_H
#define D3DX_SECTION_H

#pragma code_seg("D3DX")
// the section is writable in the game's image, though it holds only code
#pragma comment(linker, "/section:D3DX,ERW")

#endif
