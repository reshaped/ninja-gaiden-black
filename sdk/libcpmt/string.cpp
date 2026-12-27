// the error reporters of _String_base, a base of every basic_string

#include <stdexcept>

#include "libcpmt/string/text.inc"

void std::_String_base::_Xran() const
{
    throw out_of_range(POSITION_ERROR_TEXT);
}

void std::_String_base::_Xlen() const
{
    throw length_error(LENGTH_ERROR_TEXT);
}
