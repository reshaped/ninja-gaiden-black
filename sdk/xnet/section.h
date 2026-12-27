// the section the library's code and constants go into. each C++ source
// includes this before the library's other headers
#ifndef XNET_SECTION_H
#define XNET_SECTION_H

#pragma code_seg("XNET")
#pragma const_seg("XNET_RD")
#pragma comment(linker, "/merge:XNET_RD=XNET")

#endif
