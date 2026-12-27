// include before other DirectSound headers so inline functions and
// compiler-generated destructors share the DSOUND section with the rest of the
// library
#ifndef DSOUND_SECTION_H
#define DSOUND_SECTION_H

#ifndef NGB_ARM64
#pragma code_seg("DSOUND")
#pragma const_seg("DSOUNDRD")
#pragma data_seg("DSOUNDRW")
#pragma bss_seg("DSOUNDZI")
#pragma comment(linker, "/merge:DSOUNDRD=DSOUND /merge:DSOUNDRW=DSOUND")
#pragma comment(linker, "/merge:DSOUNDZI=DSOUND /section:DSOUND,ERW")
#endif

#endif
