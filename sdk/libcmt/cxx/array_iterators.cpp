// the compiler uses these helpers for arrays of objects with destructors when
// exception handling is enabled. if an element throws, the helpers destroy
// earlier elements in reverse order

#include <eh.h>
#include <excpt.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "libcmt/eh/ehdata.h"

// only the undocumented /d1Binl lets a pointer's type take __thiscall
typedef void(__thiscall *ElementConstructor)(void *);
typedef void(__thiscall *ElementDestructor)(void *);

// the compiler's names for the iterators, which no source can declare
// clang-format off
#pragma comment(linker, "/alternatename:??_L@YGXPAXIHP6EX0@Z1@Z=?eh_vector_constructor_iterator@@YGXPAXIHP6EX0@Z1@Z")
#pragma comment(linker, "/alternatename:??_M@YGXPAXIHP6EX0@Z@Z=?eh_vector_destructor_iterator@@YGXPAXIHP6EX0@Z@Z")
// clang-format on

static int ArrayUnwindFilter(EXCEPTION_POINTERS *pointers)
{
    EXCEPTION_RECORD *record = pointers->ExceptionRecord;

    if (record->ExceptionCode != EH_EXCEPTION_NUMBER) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    terminate();
}

// destroy the count elements of size bytes below element, the last first. a
// throw that leaves a destructor here ends the program
void __stdcall __ArrayUnwind(void *element, unsigned int size, int count,
                             ElementDestructor destructor)
{
    __try {
        while (--count >= 0) {
            element = (char *)element - size;
            (*destructor)(element);
        }
    } __except (ArrayUnwindFilter(GetExceptionInformation())) {
    }
}

void __stdcall eh_vector_destructor_iterator(void *element, unsigned int size,
                                             int count,
                                             ElementDestructor destructor)
{
    int success = 0;

    element = (char *)element + size * count;

    __try {
        while (--count >= 0) {
            element = (char *)element - size;
            (*destructor)(element);
        }
        success = 1;
    } __finally {
        if (!success) {
            __ArrayUnwind(element, size, count, destructor);
        }
    }
}

void __stdcall eh_vector_constructor_iterator(void *element, unsigned int size,
                                              int count,
                                              ElementConstructor constructor,
                                              ElementDestructor destructor)
{
    int constructed;
    int success = 0;

    __try {
        for (constructed = 0; constructed < count; constructed++) {
            (*constructor)(element);
            element = (char *)element + size;
        }
        success = 1;
    } __finally {
        if (!success) {
            __ArrayUnwind(element, size, constructed, destructor);
        }
    }
}
