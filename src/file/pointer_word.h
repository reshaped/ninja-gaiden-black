// casts between a pointer and a word of the game's data. the word holds an
// offset or a number that is not an address yet, and has 32 bits in both
// builds. the arm64 build refuses these casts anywhere else, since one would
// cut a live address short
#ifndef FILE_POINTER_WORD_H
#define FILE_POINTER_WORD_H
#ifdef NGB_ARM64
#define WORD_AS_POINTER(type, word) ((type)(__INTPTR_TYPE__)(word))
#define POINTER_AS_WORD(type, pointer) ((type)(__INTPTR_TYPE__)(pointer))
// a size, count or difference that has 64 bits in the arm64 build only, and
// always fits the type. never an address
#define SHORT_VALUE(type, value) ((type)(value))
#else
#define WORD_AS_POINTER(type, word) (type) word
#define POINTER_AS_WORD(type, pointer) (type) pointer
#define SHORT_VALUE(type, value) value
#endif
#endif
