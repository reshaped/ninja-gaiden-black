// include before the first definition to place code, constants and initialized
// variables in the XPP section
#ifndef XPP_SECTION_H
#define XPP_SECTION_H

#pragma code_seg("XPP")
#pragma const_seg("XPP_RD")
// merged sections lie in the order of their names, so the dot in .XPP_RW puts
// the variables first
#pragma data_seg(".XPP_RW")
#pragma comment(linker, "/merge:XPP_RD=XPP")
#pragma comment(linker, "/merge:.XPP_RW=XPP")
// the section is writable for its variables, and for mu_device_name, a constant
// that mu_init writes into
#pragma comment(linker, "/section:XPP,ERW")

#endif
