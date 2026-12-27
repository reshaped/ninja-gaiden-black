#include <ctype.h>
#include <limits.h>

// the classes of each value from SCHAR_MIN to UCHAR_MAX, so that a char can
// index _pctype signed or not. only ASCII has any
const unsigned short __newctype[UCHAR_MAX - SCHAR_MIN + 1] = {
#include "libcmt/ctype/isctype/__newctype.inc"
};

// the classes of WEOF, then of wide characters 0 to 256, Latin-1's included
const unsigned short _wctype[258] = {
#include "libcmt/ctype/isctype/_wctype.inc"
};

const unsigned short *_pctype = __newctype - SCHAR_MIN;

const unsigned short *_pwctype = _wctype + 1;

int _isctype(int c, int mask)
{
    // @hack spelling: one unsigned test checks both ends of the range, rather
    // than a separate test for each end
    if ((unsigned)(c + 1) <= UCHAR_MAX + 1) {
        return _pctype[c] & mask;
    }

    return 0;
}
