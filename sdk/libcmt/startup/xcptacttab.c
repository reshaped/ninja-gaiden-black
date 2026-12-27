#include "libcmt/mtdll.h"
#include "libcmt/startup/xcptacttab/values.inc"

_XCPT_ACTION _XcptActTab[10] = {
#include "libcmt/startup/xcptacttab/_XcptActTab.inc"
};

// first index and count of floating-point exceptions, then the byte size and
// entry count of the whole table. all four go unused
int _First_FPE_Indx = FIRST_FPE_INDEX;
int _Num_FPE = sizeof(_XcptActTab) / sizeof(_XcptActTab[0]) - FIRST_FPE_INDEX;
int _XcptActTabSize = sizeof(_XcptActTab);
int _XcptActTabCount = sizeof(_XcptActTab) / sizeof(_XcptActTab[0]);
