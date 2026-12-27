// XAPI patches one kernel code word and changes the code segment limit at title
// start. shutdown restores the limit
#ifndef XAPI_KERNEL_PATCHES_H
#define XAPI_KERNEL_PATCHES_H

// an entry of the global descriptor table, under NT's names
typedef struct KGDTENTRY {
    unsigned short LimitLow;
    unsigned short BaseLow;
    union {
        struct {
            unsigned char BaseMid;
            unsigned char Flags1;
            unsigned char Flags2;
            unsigned char BaseHi;
        } Bytes;
        struct {
            unsigned long BaseMid : 8;
            unsigned long Type : 5;
            unsigned long Dpl : 2;
            unsigned long Pres : 1;
            unsigned long LimitHi : 4;
            unsigned long Sys : 1;
            unsigned long Reserved_0 : 1;
            unsigned long Default_Big : 1;
            unsigned long Granularity : 1; // the limit counts pages
            unsigned long BaseHi : 8;
        } Bits;
    } HighWord;
} KGDTENTRY;

#ifdef __cplusplus
extern "C" {
#endif

// the code segment's KGDTENTRY before XapiApplyKernelPatches narrowed it, or 0
// when it is as the kernel made it
extern unsigned __int64 XapiOldCodeSelector;

// mend a word of the kernel's code, in the builds XAPI knows. then end the code
// segment with the page the kernel's INIT section begins in, unless a debug
// monitor is loaded
void __stdcall XapiApplyKernelPatches(void);
// write descriptor over the code segment's entry of the global descriptor
// table, and reload cs. it returns the entry it replaced
unsigned __int64 __stdcall XapiChangeCodeSelectorLimit(KGDTENTRY descriptor);

#ifdef __cplusplus
}
#endif

#endif
