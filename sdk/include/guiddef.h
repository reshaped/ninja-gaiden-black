// 128-bit globally unique identifier
#ifndef GUIDDEF_H
#define GUIDDEF_H

typedef struct GUID {
    unsigned long Data1;
    unsigned short Data2;
    unsigned short Data3;
    unsigned char Data4[8];
} GUID, *LPGUID;

#endif
