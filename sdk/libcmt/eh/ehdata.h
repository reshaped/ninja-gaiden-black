// compiler-generated C++ exception tables and throw records. a function state
// indexes its unwind map or equals EH_EMPTY_STATE
#ifndef LIBCMT_EH_EHDATA_H
#define LIBCMT_EH_EHDATA_H

struct EXCEPTION_RECORD;
struct EHExceptionRecord;
struct EHRegistrationNode;
struct FuncInfo;

// the ExceptionCode of every throw, whose low three bytes spell "msc"
#define EH_EXCEPTION_NUMBER 0xe06d7363
// the version of these tables and of a throw
#define EH_MAGIC_NUMBER1 0x19930520
// how many words EHExceptionRecord.params holds
#define EH_EXCEPTION_PARAMETERS 3
// the state of a function that has nothing to undo and is in no try block
#define EH_EMPTY_STATE (-1)

// where a base class's part lies in an object. the offset of a virtual base
// comes from a table that the object points to
typedef struct PMD {
    int mdisp; // the part's offset in the object, or in its virtual base
    int pdisp; // the offset of the pointer to the table, or below 0 for none
    // offset within the table of the int giving the displacement from the table
    // pointer to the virtual base
    int vdisp;
} PMD;

// a type, which typeid gives as a type_info. two records are one type where
// their names are equal
typedef struct TypeDescriptor {
    const void *pVFTable; // type_info's table of virtual functions
    void *spare; // type_info's _m_data
    char name[1]; // the decorated name, which runs on past the array
} TypeDescriptor;

// CatchableType.properties
#define CT_IsSimpleType 0x1 // copied as bytes, whole
#define CT_ByReferenceOnly 0x2 // only a catch of a reference takes it
// a class with a virtual base, whose copyFunction takes a flag
#define CT_HasVirtualBase 0x4

// a type a thrown object can be caught as
typedef struct CatchableType {
    unsigned int properties; // CT_ bits
    TypeDescriptor *pType;
    // adjustment to locate this type within the thrown object. treat a
    // four-byte CT_IsSimpleType value as a pointer. apply thisDisplacement to
    // the copied pointer unless it is null
    PMD thisDisplacement;
    // the object's size in bytes, for a copy without copyFunction
    int sizeOrOffset;
    void (*copyFunction)(void); // the copy constructor, or null
} CatchableType;

typedef struct CatchableTypeArray {
    int nCatchableTypes;
    CatchableType *arrayOfCatchableTypes[1]; // nCatchableTypes entries
} CatchableTypeArray;

// a frame handler for a throw of a later version than EH_MAGIC_NUMBER1. it
// stands in for __InternalCxxFrameHandler and takes its arguments
typedef int(__cdecl *ForwardCompatHandler)(struct EHExceptionRecord *,
                                           struct EHRegistrationNode *, void *,
                                           void *, const struct FuncInfo *, int,
                                           struct EHRegistrationNode *, int);

// ThrowInfo.attributes: the object's qualifiers, which a catch must have too
#define TI_IsConst 0x1
#define TI_IsVolatile 0x2

// how to catch and destroy a thrown object
typedef struct ThrowInfo {
    unsigned int attributes; // TI_ bits
    void (*pmfnUnwind)(void); // the object's destructor, or null
    ForwardCompatHandler pForwardCompat; // or null
    CatchableTypeArray *pCatchableTypeArray;
} ThrowInfo;

// HandlerType.adjectives
#define HT_IsConst 0x1
#define HT_IsVolatile 0x2
#define HT_IsReference 0x8 // the catch's object points at the thrown one
// the catch's object is at the function's registration, not at dispCatchObj
#define HT_IsComplusEh 0x80000000

// a catch block
typedef struct HandlerType {
    unsigned int adjectives; // HT_ bits
    TypeDescriptor *pType; // null, or an empty name, catches any type
    // the catch object's offset from its function's ebp, or 0 for none
    int dispCatchObj;
    // the block's code, which returns the address where the function goes on
    void *addressOfHandler;
} HandlerType;

// a try block. it covers the states tryLow to tryHigh, and its catch blocks
// run in the states after tryHigh up to catchHigh
typedef struct TryBlockMapEntry {
    int tryLow;
    int tryHigh;
    int catchHigh;
    int nCatches;
    HandlerType *pHandlerArray; // nCatches entries, tried in order
} TryBlockMapEntry;

// how to leave a state
typedef struct UnwindMapEntry {
    int toState; // state entered on leaving the current state
    void (*action)(void); // the funclet that undoes it, or null
} UnwindMapEntry;

// a function's tables
typedef struct FuncInfo {
    unsigned int magicNumber : 29; // EH_MAGIC_NUMBER1
    unsigned int bbtFlags : 3; // nothing reads them
    int maxState; // the entries of pUnwindMap
    UnwindMapEntry *pUnwindMap;
    unsigned int nTryBlocks;
    TryBlockMapEntry *pTryBlockMap; // a try block before any around it
    unsigned int nIPMapEntries; // nothing reads this or pIPtoStateMap
    void *pIPtoStateMap;
} FuncInfo;

// a throw's record: an EXCEPTION_RECORD whose ExceptionInformation is params
typedef struct EHExceptionRecord {
    unsigned long ExceptionCode; // EH_EXCEPTION_NUMBER
    unsigned long ExceptionFlags;
    struct EXCEPTION_RECORD *ExceptionRecord;
    void *ExceptionAddress;
    unsigned long NumberParameters; // EH_EXCEPTION_PARAMETERS
    struct {
        unsigned long magicNumber; // EH_MAGIC_NUMBER1 or a later version
        void *pExceptionObject;
        // null for a rethrow, which throws the current exception again
        ThrowInfo *pThrowInfo;
    } params;
} EHExceptionRecord;

// what a function with a FuncInfo links into the list at fs:[0]. it lies in
// the function's frame, just above the dword where the function saves its
// esp
typedef struct EHRegistrationNode {
    struct EHRegistrationNode *pNext; // the registration linked before
    void *frameHandler;
    int state;
} EHRegistrationNode;
// the function's ebp, in bytes above its registration
#define EH_REGISTRATION_EBP 12

// whether *p, an EHExceptionRecord, is a throw of EH_MAGIC_NUMBER1's version
#define PER_IS_MSVC_EH(p)                                                      \
    ((p)->ExceptionCode == EH_EXCEPTION_NUMBER &&                              \
     (p)->NumberParameters == EH_EXCEPTION_PARAMETERS &&                       \
     (p)->params.magicNumber == EH_MAGIC_NUMBER1)

#endif
