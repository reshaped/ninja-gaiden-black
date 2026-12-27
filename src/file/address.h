// addresses in live file blocks. pack offsets and file sizes stay 32 bits
#ifndef FILE_ADDRESS_H
#define FILE_ADDRESS_H
#ifdef NGB_ARM64
typedef __UINTPTR_TYPE__ FileAddress;
#else
typedef unsigned int FileAddress;
#endif
#endif
