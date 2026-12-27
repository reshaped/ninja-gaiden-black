// an exception owns its _m_what string only when _m_doFree is nonzero. this
// build never sets that flag

#include <exception>
#include <stdlib.h>
#include <string.h>
#include "libcmt/cxx/exception/text.inc"

exception::exception()
{
    _m_what = 0;
    _m_doFree = 0;
}

exception::exception(const exception &that)
{
    _m_doFree = that._m_doFree;
    if (_m_doFree) {
        char *copy = (char *)malloc(strlen(that._m_what) + 1);
        _m_what = copy;
        if (copy != 0) {
            strcpy(copy, that._m_what);
        }
    } else {
        _m_what = that._m_what;
    }
}

exception::~exception()
{
    if (_m_doFree) {
        free((void *)_m_what);
    }
}

const char *exception::what() const
{
    if (_m_what != 0) {
        return _m_what;
    }
    return WHAT_DEFAULT_TEXT;
}
