// Win32 scalar types
#ifndef WINDEF_H
#define WINDEF_H

#define FALSE 0
#define TRUE 1

#define MAX_PATH 260 // in characters, with the null

typedef int BOOL;
typedef unsigned char BYTE;
typedef unsigned short WORD;
typedef unsigned long DWORD;
typedef int INT;
typedef unsigned int UINT;
typedef float FLOAT;

// a function of any type
typedef int(__stdcall *FARPROC)(void);

#define MAKEWORD(a, b) ((WORD)(((BYTE)(a)) | ((WORD)((BYTE)(b))) << 8))

// the argument returned is evaluated twice
#define max(a, b) (((a) > (b)) ? (a) : (b))
#define min(a, b) (((a) < (b)) ? (a) : (b))

#endif
