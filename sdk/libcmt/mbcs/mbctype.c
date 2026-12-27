#include <limits.h>
#include <mbctype.h>
#include <stdlib.h>
#include "libcmt/ctype/c_locale.h"
#include "libcmt/internal.h"
#include "libcmt/mtdll.h"

#define NUM_CPINFO 5
#define NUM_CTYPES 4
#define CLASS_RANGE_BYTES 8
#define NUM_ULINFO 12

typedef struct {
    int code_page;
    // the full-width Latin capitals, by ranges of three words: the first, the
    // last, and how far each is from its lower case
    unsigned short rgulinfo[NUM_ULINFO];
    // each class's ranges, as pairs of a first and a last byte. a pair that
    // holds a 0 ends them
    unsigned char rgrange[NUM_CTYPES][CLASS_RANGE_BYTES];
} code_page_info;

// whether the last call of _setmbcp asked for _MB_CP_LOCALE
int fSystemSet = 0;

#define _GBK_CP 936
#define _KOREAN_CP 949
#define _BIG5_CP 950
#define _JAPANESE_LCID 0x411
#define _CHINESE_SIMP_LCID 0x804
#define _KOREAN_LCID 0x412
#define _CHINESE_TRAD_LCID 0x404

static int CPtoLCID(int codepage)
{
    switch (codepage) {
    case _KANJI_CP:
        return _JAPANESE_LCID;
    case _GBK_CP:
        return _CHINESE_SIMP_LCID;
    case _KOREAN_CP:
        return _KOREAN_LCID;
    case _BIG5_CP:
        return _CHINESE_TRAD_LCID;
    }

    return 0;
}

static int flagAndResolveCP(int codepage)
{
    fSystemSet = 0;

    if (codepage == _MB_CP_LOCALE) {
        fSystemSet = 1;
        return __lc_codepage;
    }

    return codepage;
}

unsigned char __rgctypeflag[NUM_CTYPES] = {
#include "libcmt/mbcs/mbctype/__rgctypeflag.inc"
};

code_page_info __rgcode_page_info[NUM_CPINFO] = {
#include "libcmt/mbcs/mbctype/__rgcode_page_info.inc"
};

int __mblcid;
int __ismbcodepage;

// each byte's classes, as <mbctype.h>'s flags, with EOF's first
unsigned char _mbctype[NUM_CHARS];

int __mbcodepage;
unsigned short __mbulinfo[NUM_ULINFO];

// nothing writes it, so every entry stays 0
unsigned char _mbcasemap[UCHAR_MAX + 1];

int __mbctype_initialized;

static void setSBCS(void)
{
    int i;

    for (i = 0; i < NUM_CHARS; i++) {
        _mbctype[i] = 0;
    }

    __mbcodepage = _MB_CP_SBCS;
    __ismbcodepage = 0;
    __mblcid = 0;

    for (i = 0; i < NUM_ULINFO; i++) {
        __mbulinfo[i] = 0;
    }
}

// set the code page, with _MB_CP_LOCK held. it returns 0, or -1 for a page that
// __rgcode_page_info lacks, which leaves the code page as it was. while
// fSystemSet is set, such a page is taken for the single-byte one instead
int _setmbcp_lk(int codepage)
{
    unsigned int page;

    if (codepage == _MB_CP_SBCS) {
        setSBCS();
        return 0;
    }

    for (page = 0; page < NUM_CPINFO; page++) {
        if (__rgcode_page_info[page].code_page == codepage) {
            unsigned int class_index;
            unsigned int i;

            for (i = 0; i < NUM_CHARS; i++) {
                _mbctype[i] = 0;
            }

            for (class_index = 0; class_index < NUM_CTYPES; class_index++) {
                unsigned char *range;

                for (range = __rgcode_page_info[page].rgrange[class_index];
                     range[0] && range[1]; range += 2) {
                    unsigned int ch;

                    for (ch = range[0]; ch <= range[1]; ch++) {
                        _mbctype[ch + 1] |= __rgctypeflag[class_index];
                    }
                }
            }

            __mbcodepage = codepage;
            __ismbcodepage = 1;
            __mblcid = CPtoLCID(codepage);

            for (i = 0; i < NUM_ULINFO; i++) {
                __mbulinfo[i] = __rgcode_page_info[page].rgulinfo[i];
            }

            return 0;
        }
    }

    if (fSystemSet) {
        setSBCS();
        return 0;
    }

    return -1;
}

// set the code page, and __ptmbcinfo's copy of it. _MB_CP_LOCALE asks for
// __lc_codepage. it returns 0, or -1 for a page the runtime lacks or where no
// copy can be allocated, which leaves the code page as it was
int _setmbcp(int codepage)
{
    int retcode = -1;

    _lock(_MB_CP_LOCK);

    __try {
        codepage = flagAndResolveCP(codepage);

        if (codepage != __mbcodepage) {
            threadmbcinfostruct *mbcinfo;
            int i;

            mbcinfo = __ptmbcinfo;

            if (mbcinfo == NULL || mbcinfo->refcount != 0) {
                mbcinfo = malloc(sizeof(threadmbcinfostruct));
            }

            if (mbcinfo != NULL) {
                retcode = _setmbcp_lk(codepage);

                if (retcode == 0) {
                    mbcinfo->refcount = 0;
                    mbcinfo->mbcodepage = __mbcodepage;
                    mbcinfo->ismbcodepage = __ismbcodepage;
                    mbcinfo->mblcid = __mblcid;

                    // @bug uninitialized: the sixth word of mbcinfo->mbulinfo
                    // keeps what the heap left there. nothing reads a copy's
                    // mbulinfo
                    for (i = 0; i < 5; i++) {
                        mbcinfo->mbulinfo[i] = __mbulinfo[i];
                    }

                    for (i = 0; i < NUM_CHARS; i++) {
                        mbcinfo->mbctype[i] = _mbctype[i];
                    }

                    for (i = 0; i < UCHAR_MAX + 1; i++) {
                        mbcinfo->mbcasemap[i] = _mbcasemap[i];
                    }

                    // _freeptd frees the old block when the last thread
                    // releases it
                    __ptmbcinfo = mbcinfo;
                }
            }

            if (retcode == -1 && mbcinfo != __ptmbcinfo) {
                free(mbcinfo);
            }
        } else {
            retcode = 0;
        }
    } __finally {
        _unlock(_MB_CP_LOCK);
    }

    return retcode;
}

// _setmbcp skips the current page. __mbcodepage starts at _MB_CP_SBCS, so set
// it to the sentinel _MB_CP_ANSI to force the first table build. if allocation
// of __ptmbcinfo fails, the sentinel stays in place
int __initmbctable(void)
{
    if (__mbctype_initialized == 0) {
        __mbcodepage = _MB_CP_ANSI;
        _setmbcp(_MB_CP_SBCS);
        __mbctype_initialized = 1;
    }

    return 0;
}
