// state of the Ethernet link, for titles with or without a stack. this source
// omits section.h, so its code lands in .text with XAPI code

#include <windef.h>
#include <xboxkrnl.h>
#include "xnet/xnet.h"

// its 0 is written out, since C makes a variable with no value a common, which
// the linker places after the zeroed data
XnStack *xnet_stack = 0;

// ISO 8859-1's upper case, with '?' for 0xff. nothing reads it
const unsigned char xnet_upper_case[256] = {
#include "xnet/link/xnet_upper_case.inc"
};

DWORD __stdcall XNetGetEthernetLinkStatus(void)
{
    // the stack's DPC calls PhyGetLinkState too
    KIRQL irql = KeRaiseIrqlToDpcLevel();
    DWORD state;

    if (xnet_stack == 0 && KeGetCurrentPrcb()->DmEnetFunc == 0) {
        PhyInitialize(FALSE, 0);
    }
    state = PhyGetLinkState(FALSE);
    KfLowerIrql(irql);
    return (state & XNET_ETHERNET_LINK_ACTIVE) ? state : 0;
}
