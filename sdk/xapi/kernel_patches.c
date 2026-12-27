// patch one word of kernel code and end the code segment with the page where
// the kernel INIT section begins

#include <xboxkrnl.h>
#include "xapi/kernel_patches.h"
#include "xboxkrnl/console.h"
#include "xboxkrnl/memory.h"
#include "xboxkrnl/thread.h"

// kernel image base and DOS header offset of the NT header pointer
#define KERNEL_BASE 0x80010000
#define DOS_HEADER_LFANEW_OFFSET 0x3c
#define KERNEL_NT_HEADERS()                                                    \
    ((IMAGE_NT_HEADERS *)(KERNEL_BASE +                                        \
                          *(long *)(KERNEL_BASE + DOS_HEADER_LFANEW_OFFSET)))
// the section headers follow the optional header
#define IMAGE_FIRST_SECTION(nt)                                                \
    ((IMAGE_SECTION_HEADER *)((unsigned char *)((nt) + 1) +                    \
                              (nt)->SizeOfOptionalHeader))

typedef struct XBOX_KRNL_VERSION {
    unsigned short Major;
    unsigned short Minor;
    unsigned short Build;
    unsigned short Qfe;
} XBOX_KRNL_VERSION;

// a section's header in a PE image
typedef struct IMAGE_SECTION_HEADER {
    unsigned char Name[8];
    unsigned long VirtualSize;
    unsigned long VirtualAddress; // bytes from the image's start
    unsigned long SizeOfRawData;
    unsigned long PointerToRawData;
    unsigned long PointerToRelocations;
    unsigned long PointerToLinenumbers;
    unsigned short NumberOfRelocations;
    unsigned short NumberOfLinenumbers;
    unsigned long Characteristics;
} IMAGE_SECTION_HEADER;

// the NT headers of a PE image, less the optional header at their end
typedef struct IMAGE_NT_HEADERS {
    unsigned long Signature;
    unsigned short Machine;
    unsigned short NumberOfSections;
    unsigned long TimeDateStamp;
    unsigned long PointerToSymbolTable;
    unsigned long NumberOfSymbols;
    unsigned short SizeOfOptionalHeader;
    unsigned short Characteristics;
} IMAGE_NT_HEADERS;

// a section's name of INIT, as a word
#define INIT_SECTION_NAME 'TINI'

// KGDTENTRY's Type for code that may be read, already accessed
#define CODE_SEGMENT_TYPE 0x1b

// original and replacement words at the start of lea eax, [eax * 8 + disp32].
// the replacement adds 8 to the displacement
#define KERNEL_PATCH_OLD 0x20c5048d
#define KERNEL_PATCH_NEW 0x28c5048d

unsigned __int64 XapiOldCodeSelector;

void __stdcall XapiRestrictCodeSelectorLimit(void)
{
    IMAGE_NT_HEADERS *nt = KERNEL_NT_HEADERS();
    IMAGE_SECTION_HEADER *section =
        IMAGE_FIRST_SECTION(nt) + nt->NumberOfSections - 1;
    KGDTENTRY entry;
    unsigned long limit;

    if (*(unsigned long *)section->Name == INIT_SECTION_NAME) {
        // the limit is the number of the segment's last page
        limit = (KERNEL_BASE + section->VirtualAddress) >> PAGE_SHIFT;
        // @hack spelling: the high word's fields are set before the low word,
        // and LimitHi is taken from an unsigned short, rather than setting the
        // fields in order and using limit >> 16 alone
        entry.HighWord.Bits.BaseMid = 0;
        entry.HighWord.Bits.Type = CODE_SEGMENT_TYPE;
        entry.HighWord.Bits.Dpl = 0;
        entry.HighWord.Bits.Pres = 1;
        entry.HighWord.Bits.LimitHi = (unsigned short)(limit >> 16);
        entry.HighWord.Bits.Sys = 0;
        entry.HighWord.Bits.Reserved_0 = 0;
        entry.HighWord.Bits.Default_Big = 1;
        entry.HighWord.Bits.Granularity = 1;
        entry.HighWord.Bits.BaseHi = 0;
        entry.LimitLow = (unsigned short)limit;
        entry.BaseLow = 0;
        XapiOldCodeSelector = XapiChangeCodeSelectorLimit(entry);
    }
}

void __stdcall XapiApplyKernelPatches(void)
{
    BOOLEAN retail_kernel =
        !(XboxHardwareInfo.Flags & XBOX_HW_FLAG_DEVKIT_KERNEL);
    unsigned long *patch;
    unsigned long protect;

    // where the word lies in each kernel build XAPI knows
    switch (XboxKrnlVersion.Build) {
    case 4817:
    case 4818:
        patch = (unsigned long *)(retail_kernel ? 0x800299a0 : 0x8003838f);
        break;
    case 4039:
        patch = (unsigned long *)(retail_kernel ? 0x8002ab98 : 0x800398cd);
        break;
    case 4034:
        patch = (unsigned long *)(retail_kernel ? 0x8002ab88 : 0);
        break;
    case 3944:
        patch = (unsigned long *)(retail_kernel ? 0x8002abba : 0x80039749);
        break;
    default:
        patch = 0;
        break;
    }
    if (patch && *patch == KERNEL_PATCH_OLD) {
        protect = MmQueryAddressProtect(patch);
        MmSetAddressProtect(patch, sizeof(*patch), PAGE_READWRITE);
        // @asm opcode: cli
        // clang-format off
        __asm {
            cli
        }
        // clang-format on
        *patch = KERNEL_PATCH_NEW;
        // @asm opcode: sti
        // clang-format off
        __asm {
            sti
        }
        // clang-format on
        MmSetAddressProtect(patch, sizeof(*patch), protect);
    }
    if (!KeGetCurrentPrcb()->DebugMonitorData) {
        XapiRestrictCodeSelectorLimit();
    }
}
