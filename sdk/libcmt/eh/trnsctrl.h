// a funclet runs a catch block or unwind action using the enclosing function's
// ebp
#ifndef LIBCMT_EH_TRNSCTRL_H
#define LIBCMT_EH_TRNSCTRL_H
#include <excpt.h>
#include <windef.h>
#include "libcmt/eh/ehdata.h"

// the object that a running catch block holds, which must not be destroyed
// until the block is left. a thread's records are a list from
// _tiddata.frame_info_chain, the newest first
typedef struct FRAMEINFO {
    void *pExceptionObject;
    struct FRAMEINFO *pNext;
} FRAMEINFO;

// handle the exception in record, for the function whose registration is node.
// catch_depth is how many of its catch blocks the exception was raised inside.
//
// a record with an EXCEPTION_UNWIND flag is an unwind. at catch_depth 0 it runs
// the function's unwind actions back to EH_EMPTY_STATE, and deeper it does
// nothing.
//
// any other exception goes to the first catch block that takes it. before the
// block runs, the registrations newer than unwind_to are unwound, or those
// newer than node where unwind_to is null. where the block rethrows, the search
// goes on after its try block. the call returns only once no block is left to
// take the exception.
//
// where translated is nonzero, record is what a translator raised. an object
// that no catch block takes is then destroyed, and an exception that isn't a
// throw ends the program.
//
// it returns ExceptionContinueSearch, or what pForwardCompat returns for a
// throw of a later version
extern "C" EXCEPTION_DISPOSITION __InternalCxxFrameHandler(
    EHExceptionRecord *record, EHRegistrationNode *node, void *context,
    void *dispatcher_context, const FuncInfo *func_info, int catch_depth,
    EHRegistrationNode *unwind_to, unsigned char translated);

// _CallSettingFrame's notify_code for a catch block
#define EH_CATCH_NOTIFY 0x100

// run a funclet of node's function and return its result, which for a catch
// block is its continuation: the address where the function goes on.
// notify_code is for a debugger: _NLG_Notify1 records it, and nothing in the
// program reads it
extern "C" void *__stdcall _CallSettingFrame(void *funclet,
                                             EHRegistrationNode *node,
                                             unsigned long notify_code);
// call member, a member function, on object. the first calls a destructor, and
// the second a copy constructor. the third calls the copy constructor of a
// class with a virtual base
extern "C" void __stdcall _CallMemberFunction0(void *object, void *member);
extern "C" void __stdcall _CallMemberFunction1(void *object, void *member,
                                               void *from);
extern "C" void __stdcall _CallMemberFunction2(void *object, void *member,
                                               void *from, int most_derived);

// resume at target on the stack of node's function. call _UnwindNestedFrames
// first. this jump removes the registration that _UnwindNestedFrames put back
// at the head of the list
void __stdcall _JumpToContinuation(void *target, EHRegistrationNode *node);
// unwind all registrations newer than node for this exception, then put the old
// head of the list back just before node
void __stdcall _UnwindNestedFrames(EHRegistrationNode *node,
                                   EHExceptionRecord *record);
// run the thread's translator on record and context. the thread must have a
// translator. pass any exception it raises to __InternalCxxFrameHandler with
// node, func_info, catch_depth and unwind_to
//
// return 0 if the translator returns normally and 1 if it raises an exception
// that no catch block handles. this call never returns if a block handles it
int _CallSETranslator(EHExceptionRecord *record, EHRegistrationNode *node,
                      void *context, void *dispatcher_context,
                      const FuncInfo *func_info, int catch_depth,
                      EHRegistrationNode *unwind_to);
// find the candidate try blocks for an exception at state, nested inside
// catch_depth catch blocks. return the first candidate and set *lower and
// *upper to the half-open range of indices. the caller skips any blocks that
// don't cover state
const TryBlockMapEntry *_GetRangeOfTrysToCheck(const FuncInfo *func_info,
                                               int catch_depth, int state,
                                               unsigned int *lower,
                                               unsigned int *upper);
// record in frame that a running catch block holds object, add frame to the
// thread's list and return it. frame must last until _FindAndUnlinkFrame takes
// it off
FRAMEINFO *_CreateFrameInfo(FRAMEINFO *frame, void *object);
// return 1 where no running catch block of the thread holds object, else 0
int IsExceptionObjectToBeDestroyed(void *object);
// take frame off the thread's list, which must hold it
void _FindAndUnlinkFrame(FRAMEINFO *frame);
// run catch_block in node's frame and return its continuation. exceptions from
// the block go to __InternalCxxFrameHandler for node at depth catch_depth + 1
void *_CallCatchBlock2(EHRegistrationNode *node, const FuncInfo *func_info,
                       void *catch_block, int catch_depth,
                       unsigned long notify_code);

// return 1 if the requested access succeeds, else 0. _ValidateExecute only
// checks that the first byte of the function is readable
int _ValidateRead(const void *data, unsigned int size);
int _ValidateWrite(void *data, unsigned int size);
int _ValidateExecute(FARPROC function);

#endif
