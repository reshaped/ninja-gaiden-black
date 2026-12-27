// the C++ frame handler finds a catch block, constructs its catch object and
// unwinds the function

#include <eh.h>
#include <excpt.h>
#include <string.h>
#include <windef.h>
#include <winnt.h>
#include "libcmt/eh/ehdata.h"
#include "libcmt/eh/hooks.h"
#include "libcmt/eh/trnsctrl.h"
#include "libcmt/mtdll.h"

#pragma intrinsic(strcmp)

#define PER_IS_RETHROW(p) (PER_IS_MSVC_EH(p) && (p)->params.pThrowInfo == 0)

// the filter around a catch block: take only a rethrow
static inline int ExFilterRethrow(EXCEPTION_POINTERS *pointers)
{
    EHExceptionRecord *record = (EHExceptionRecord *)pointers->ExceptionRecord;

    if (PER_IS_RETHROW(record)) {
        return EXCEPTION_EXECUTE_HANDLER;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

// return 1 where handler can catch the thrown object as catchable, else 0
static int TypeMatch(HandlerType *handler, CatchableType *catchable,
                     ThrowInfo *throw_info)
{
    if (handler->pType == 0 || handler->pType->name[0] == '\0') {
        return 1;
    }
    if (handler->pType != catchable->pType &&
        strcmp(handler->pType->name, catchable->pType->name) != 0) {
        return 0;
    }
    if ((catchable->properties & CT_ByReferenceOnly) &&
        !(handler->adjectives & HT_IsReference)) {
        return 0;
    }
    if ((throw_info->attributes & TI_IsConst) &&
        !(handler->adjectives & HT_IsConst)) {
        return 0;
    }
    if ((throw_info->attributes & TI_IsVolatile) &&
        !(handler->adjectives & HT_IsVolatile)) {
        return 0;
    }
    return 1;
}

// the filter around an unwind action. a throw out of one ends the program
static int FrameUnwindFilter(EXCEPTION_POINTERS *pointers)
{
    if (pointers->ExceptionRecord->ExceptionCode != EH_EXCEPTION_NUMBER) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    _getptd()->processing_throw = 0;
    terminate();
}

// _CallSettingFrame's notify_code for an unwind action
#define EH_UNWIND_NOTIFY 0x103

// run the unwind actions of node's function from its state back to
// target_state. node leaves a state before its action runs, so that an action
// that raises isn't run again
// @hack redundant: dispatcher_context, a parameter nothing reads
extern "C" void __FrameUnwindToState(EHRegistrationNode *node,
                                     void *dispatcher_context,
                                     const FuncInfo *func_info,
                                     int target_state)
{
    int state = node->state;

    _getptd()->processing_throw++;
    __try {
        while (state != target_state) {
            if (state <= EH_EMPTY_STATE || state >= func_info->maxState) {
                _inconsistency();
            }
            int next_state = func_info->pUnwindMap[state].toState;
            __try {
                if (func_info->pUnwindMap[state].action != 0) {
                    node->state = next_state;
                    _CallSettingFrame(
                        (void *)func_info->pUnwindMap[state].action, node,
                        EH_UNWIND_NOTIFY);
                }
            } __except (FrameUnwindFilter(GetExceptionInformation())) {
            }
            state = next_state;
        }
    } __finally {
        if (_getptd()->processing_throw > 0) {
            _getptd()->processing_throw--;
        }
    }

    // @hack redundant: a test that can't fail after the loop
    if (state != target_state) {
        _inconsistency();
    }
    node->state = state;
}

// destroy record's thrown object, if its type has a destructor. where
// throw_not_allowed is nonzero, an exception the destructor raises ends the
// program
extern "C" void __DestructExceptionObject(EHExceptionRecord *record,
                                          unsigned char throw_not_allowed)
{
    if (record != 0 && record->params.pThrowInfo->pmfnUnwind != 0) {
        __try {
            _CallMemberFunction0(record->params.pExceptionObject,
                                 (void *)record->params.pThrowInfo->pmfnUnwind);
        } __except (throw_not_allowed ? EXCEPTION_EXECUTE_HANDLER
                                      : EXCEPTION_CONTINUE_SEARCH) {
            terminate();
        }
    }
}

// return the address of the part of object that pmd places
static void *AdjustPointer(void *object, const PMD &pmd)
{
    char *part = (char *)object + pmd.mdisp;

    if (pmd.pdisp >= 0) {
        char *offsets = *(char **)((char *)object + pmd.pdisp);

        part += *(int *)(offsets + pmd.vdisp) + pmd.pdisp;
    }
    return part;
}

// run catch_block of node's function, with record as the thread's current
// exception, and return its continuation. where the block rethrows, its states
// are unwound and the result is null. else the thrown object is destroyed,
// unless another running catch block holds it
static void *CallCatchBlock(EHExceptionRecord *record, EHRegistrationNode *node,
                            void *context, const FuncInfo *func_info,
                            void *catch_block, int catch_depth,
                            unsigned long notify_code)
{
    // not null, so that the object is destroyed too where an exception other
    // than a rethrow leaves the block
    void *continuation = catch_block;
    // @hack redundant: destroyed, a flag nothing sets
    int destroyed = 0;
    void *saved_esp = ((void **)node)[-1];
    FRAMEINFO frame;

    FRAMEINFO *running =
        _CreateFrameInfo(&frame, record->params.pExceptionObject);
    EHExceptionRecord *saved_exception = _getptd()->current_exception;
    void *saved_context = _getptd()->current_context;
    _getptd()->current_exception = record;
    _getptd()->current_context = context;

    __try {
        __try {
            continuation = _CallCatchBlock2(node, func_info, catch_block,
                                            catch_depth, notify_code);
        } __except (ExFilterRethrow(GetExceptionInformation())) {
            UnwindMapEntry *unwind_map = func_info->pUnwindMap;
            int state = node->state;
            TryBlockMapEntry *try_block_map = func_info->pTryBlockMap;

            // find the innermost try block containing the current catch. unwind
            // to the state named by unwind_map[tryHigh + 1].toState, outside
            // that catch
            for (unsigned int i = 0; i < func_info->nTryBlocks; i++) {
                if (state > try_block_map[i].tryHigh &&
                    state <= try_block_map[i].catchHigh) {
                    state = try_block_map[i].tryHigh + 1;
                    state = unwind_map[state].toState;
                    break;
                }
            }
            __FrameUnwindToState(node, 0, func_info, state);
            continuation = 0;
        }
    } __finally {
        ((void **)node)[-1] = saved_esp;
        _FindAndUnlinkFrame(running);
        _getptd()->current_exception = saved_exception;
        _getptd()->current_context = saved_context;
        if (PER_IS_MSVC_EH(record) && !destroyed && continuation != 0 &&
            IsExceptionObjectToBeDestroyed(record->params.pExceptionObject)) {
            __DestructExceptionObject(record, AbnormalTermination());
        }
    }
    return continuation;
}

// build handler's object, if it has one, from the thrown object as catchable
// describes it. an exception raised on the way ends the program
static void BuildCatchObject(EHExceptionRecord *record,
                             EHRegistrationNode *node, HandlerType *handler,
                             CatchableType *catchable)
{
    void **object;

    if (handler->pType == 0 || handler->pType->name[0] == '\0') {
        return;
    }
    if (handler->dispCatchObj == 0 && !(handler->adjectives & HT_IsComplusEh)) {
        return;
    }

    if (handler->adjectives & HT_IsComplusEh) {
        object = (void **)node;
    } else {
        object = (void **)((char *)node + handler->dispCatchObj +
                           EH_REGISTRATION_EBP);
    }

    __try {
        // @hack spelling: each case repeats the two tests. a single pair could
        // move above the cases
        if (handler->adjectives & HT_IsReference) {
            if (_ValidateRead(record->params.pExceptionObject, 1) &&
                _ValidateWrite(object, 1)) {
                *object = record->params.pExceptionObject;
                *object = AdjustPointer(*object, catchable->thisDisplacement);
            } else {
                _inconsistency();
            }
        } else if (catchable->properties & CT_IsSimpleType) {
            if (_ValidateRead(record->params.pExceptionObject, 1) &&
                _ValidateWrite(object, 1)) {
                memcpy(object, record->params.pExceptionObject,
                       catchable->sizeOrOffset);
                if (catchable->sizeOrOffset == sizeof(void *) && *object != 0) {
                    *object =
                        AdjustPointer(*object, catchable->thisDisplacement);
                }
            } else {
                _inconsistency();
            }
        } else if (catchable->copyFunction == 0) {
            if (_ValidateRead(record->params.pExceptionObject, 1) &&
                _ValidateWrite(object, 1)) {
                memcpy(object,
                       AdjustPointer(record->params.pExceptionObject,
                                     catchable->thisDisplacement),
                       catchable->sizeOrOffset);
            } else {
                _inconsistency();
            }
        } else {
            if (_ValidateRead(record->params.pExceptionObject, 1) &&
                _ValidateWrite(object, 1) &&
                _ValidateExecute((FARPROC)catchable->copyFunction)) {
                if (catchable->properties & CT_HasVirtualBase) {
                    _CallMemberFunction2(
                        object, (void *)catchable->copyFunction,
                        AdjustPointer(record->params.pExceptionObject,
                                      catchable->thisDisplacement),
                        1);
                } else {
                    _CallMemberFunction1(
                        object, (void *)catchable->copyFunction,
                        AdjustPointer(record->params.pExceptionObject,
                                      catchable->thisDisplacement));
                }
            } else {
                _inconsistency();
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        terminate();
    }
}

// catch the exception in handler, one of entry's catch blocks. it returns only
// where the block rethrows
// @hack redundant: is_rethrow, a parameter nothing reads
static void CatchIt(EHExceptionRecord *record, EHRegistrationNode *node,
                    void *context, void *dispatcher_context,
                    const FuncInfo *func_info, HandlerType *handler,
                    CatchableType *catchable, const TryBlockMapEntry *entry,
                    int catch_depth, EHRegistrationNode *unwind_to,
                    unsigned char is_rethrow)
{
    if (catchable != 0) {
        BuildCatchObject(record, node, handler, catchable);
    }

    if (unwind_to == 0) {
        _UnwindNestedFrames(node, record);
    } else {
        _UnwindNestedFrames(unwind_to, record);
    }

    __FrameUnwindToState(node, dispatcher_context, func_info, entry->tryLow);
    node->state = entry->tryHigh + 1;

    void *continuation =
        CallCatchBlock(record, node, context, func_info,
                       handler->addressOfHandler, catch_depth, EH_CATCH_NOTIFY);
    if (continuation != 0) {
        _JumpToContinuation(continuation, node);
    }
}

// search for a handler for a structured exception. the thread translator may
// throw a C++ exception in its place. otherwise only a catch-all handler can
// accept it. that handler is always last in the try block. leave breakpoints to
// outer handlers
static void FindHandlerForForeignException(
    EHExceptionRecord *record, EHRegistrationNode *node, void *context,
    void *dispatcher_context, const FuncInfo *func_info, int state,
    int catch_depth, EHRegistrationNode *unwind_to)
{
    if (record->ExceptionCode == STATUS_BREAKPOINT) {
        return;
    }

    if (_getptd()->translator != 0) {
        if (_CallSETranslator(record, node, context, dispatcher_context,
                              func_info, catch_depth, unwind_to)) {
            return;
        }
    }

    unsigned int start, end;
    const TryBlockMapEntry *entry =
        _GetRangeOfTrysToCheck(func_info, catch_depth, state, &start, &end);
    for (; start < end; start++, entry++) {
        if (state < entry->tryLow || state > entry->tryHigh) {
            continue;
        }
        if (entry->pHandlerArray[entry->nCatches - 1].pType == 0 ||
            entry->pHandlerArray[entry->nCatches - 1].pType->name[0] == '\0') {
            CatchIt(record, node, context, dispatcher_context, func_info,
                    &entry->pHandlerArray[entry->nCatches - 1], 0, entry,
                    catch_depth, unwind_to, 1);
        }
    }
}

// search the try blocks around node's state for a catch block that takes the
// exception, and catch it there
static void FindHandler(EHExceptionRecord *record, EHRegistrationNode *node,
                        void *context, void *dispatcher_context,
                        const FuncInfo *func_info, unsigned char translated,
                        int catch_depth, EHRegistrationNode *unwind_to)
{
    unsigned char is_rethrow = 0;
    int state = node->state;

    if (state < EH_EMPTY_STATE || state >= func_info->maxState) {
        _inconsistency();
    }

    if (PER_IS_RETHROW(record)) {
        // a rethrow with no exception to throw again
        if (_getptd()->current_exception == 0) {
            return;
        }
        record = _getptd()->current_exception;
        context = _getptd()->current_context;
        is_rethrow = 1;
        if (!_ValidateRead(record, 1)) {
            _inconsistency();
        }
        if (PER_IS_RETHROW(record)) {
            _inconsistency();
        }
    }

    if (PER_IS_MSVC_EH(record)) {
        unsigned int start, end;
        const TryBlockMapEntry *entry =
            _GetRangeOfTrysToCheck(func_info, catch_depth, state, &start, &end);

        for (; start < end; start++, entry++) {
            if (entry->tryLow > state || state > entry->tryHigh) {
                continue;
            }
            HandlerType *handler = entry->pHandlerArray;
            for (int catches = entry->nCatches; catches > 0;
                 catches--, handler++) {
                CatchableType **types =
                    record->params.pThrowInfo->pCatchableTypeArray
                        ->arrayOfCatchableTypes;

                for (int count = record->params.pThrowInfo->pCatchableTypeArray
                                     ->nCatchableTypes;
                     count > 0; count--, types++) {
                    CatchableType *catchable = *types;

                    if (!TypeMatch(handler, catchable,
                                   record->params.pThrowInfo)) {
                        continue;
                    }
                    CatchIt(record, node, context, dispatcher_context,
                            func_info, handler, catchable, entry, catch_depth,
                            unwind_to, is_rethrow);
                    goto next_try_block;
                }
            }
        next_try_block:;
        }
        if (translated) {
            __DestructExceptionObject(record, 1);
        }
    } else if (!translated) {
        FindHandlerForForeignException(record, node, context,
                                       dispatcher_context, func_info, state,
                                       catch_depth, unwind_to);
    } else {
        terminate();
    }
}

extern "C" EXCEPTION_DISPOSITION __InternalCxxFrameHandler(
    EHExceptionRecord *record, EHRegistrationNode *node, void *context,
    void *dispatcher_context, const FuncInfo *func_info, int catch_depth,
    EHRegistrationNode *unwind_to, unsigned char translated)
{
    if (func_info->magicNumber != EH_MAGIC_NUMBER1) {
        _inconsistency();
    }

    if (record->ExceptionFlags & EXCEPTION_UNWIND) {
        if (func_info->maxState != 0 && catch_depth == 0) {
            __FrameUnwindToState(node, dispatcher_context, func_info,
                                 EH_EMPTY_STATE);
        }
    } else if (func_info->nTryBlocks != 0) {
        if (record->ExceptionCode == EH_EXCEPTION_NUMBER &&
            record->params.magicNumber > EH_MAGIC_NUMBER1 &&
            record->params.pThrowInfo->pForwardCompat != 0) {
            return (EXCEPTION_DISPOSITION)record->params.pThrowInfo
                ->pForwardCompat(record, node, context, dispatcher_context,
                                 func_info, catch_depth, unwind_to, translated);
        }
        FindHandler(record, node, context, dispatcher_context, func_info,
                    translated, catch_depth, unwind_to);
    }
    return ExceptionContinueSearch;
}
