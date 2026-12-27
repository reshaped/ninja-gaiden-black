// the XGraphics section holds code followed by initialized variables. every
// XGraphics source includes this header before its first definition
#ifndef XGRAPHICS_SECTION_H
#define XGRAPHICS_SECTION_H

#ifndef NGB_ARM64
#pragma code_seg("XGRPH")
#pragma data_seg("XGRPH_RW")
#pragma comment(linker, "/merge:XGRPH_RW=XGRPH")
// the section is writable in the game's image
#pragma comment(linker, "/section:XGRPH,ERW")
#endif

#endif
