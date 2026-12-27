// every COM interface starts with IUnknown
#ifndef UNKNWN_H
#define UNKNWN_H
#include <winnt.h>

struct IUnknown {
    virtual HRESULT __stdcall QueryInterface(void *id, void **object) = 0;
    virtual unsigned long __stdcall AddRef() = 0;
    virtual unsigned long __stdcall Release() = 0;
};

#endif
