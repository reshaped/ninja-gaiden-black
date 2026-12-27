// the frame handler follows the registration chain at fs:[0] and selects which
// catch blocks run

#include <excpt.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "libcmt/eh/ehdata.h"
#include "libcmt/eh/hooks.h"
#include "libcmt/eh/trnsctrl.h"
#include "libcmt/internal.h"
#include "libcmt/mtdll.h"

// a value of record that makes _CallSETranslator run no translator, and only
// store the address of the label after_translator in *node
#define AFTER_TRANSLATOR_QUERY 0x123

// the registration that _CallCatchBlock2 links around a catch block. next and
// handler open every registration in the list
struct CatchGuard {
    EHRegistrationNode *next;
    void *handler;
    // a copy of __security_cookie. without it the handler trusts no field
    unsigned int cookie;
    const FuncInfo *func_info;
    EHRegistrationNode *node; // the registration of the block's function
    int catch_depth; // of an exception raised inside the block
};

// the registration that _CallSETranslator links around a translator
struct TranslatorGuard {
    EHRegistrationNode *next;
    void *handler;
    unsigned int cookie; // as CatchGuard's
    // _CallSETranslator's arguments, from here to unwind_to
    const FuncInfo *func_info;
    EHRegistrationNode *node;
    int catch_depth;
    EHRegistrationNode *unwind_to;
    // _CallSETranslator's esp and ebp, for the jump back into it
    void *saved_esp;
    void *saved_ebp;
    int unwound; // nonzero once an unwind has passed the guard
};

static EXCEPTION_DISPOSITION __cdecl
TranslatorGuardHandler(EHExceptionRecord *record, TranslatorGuard *guard,
                       void *context, void *dispatcher_context);

void __stdcall _JumpToContinuation(void *target, EHRegistrationNode *node)
{
    char *target_ebp = (char *)node + EH_REGISTRATION_EBP;

    // @asm abi: it writes esp and ebp, and leaves by a jump
    // clang-format off
    __asm {
        mov ebx, fs:[0]
        mov eax, [ebx]
        mov fs:[0], eax
        mov eax, target
        mov ebx, node
        mov esp, [ebx-4]
        mov ebp, target_ebp
        jmp eax
    }
    // clang-format on
}

// RtlUnwind may change ebx, esi and edi. built with global optimization, this
// function would keep record in esi across the call
#pragma optimize("g", off)
void __stdcall _UnwindNestedFrames(EHRegistrationNode *node,
                                   EHExceptionRecord *record)
{
    EHRegistrationNode *head_at_call;
    void *target_ip;

    // @asm abi: it reads the head of the list through fs
    // clang-format off
    __asm {
        mov esi, fs:[0]
        mov head_at_call, esi
        mov target_ip, offset unwound
    }
    // clang-format on
    RtlUnwind(node, target_ip, (EXCEPTION_RECORD *)record, 0);
unwound:
    record->ExceptionFlags &= ~EXCEPTION_UNWINDING;
    // @asm abi: it writes the head of the list through fs
    // clang-format off
    __asm {
        mov edi, fs:[0]
        mov ebx, head_at_call
        mov [ebx], edi
        mov fs:[0], ebx
    }
    // clang-format on
}
#pragma optimize("", on)

static EXCEPTION_DISPOSITION __cdecl
CatchGuardHandler(EHExceptionRecord *record, CatchGuard *guard, void *context,
                  void *dispatcher_context)
{
    // @asm opcode: cld
    __asm cld;
    if (guard->cookie != __security_cookie) {
        record->ExceptionFlags |= EXCEPTION_STACK_INVALID;
        return ExceptionContinueSearch;
    }
    return __InternalCxxFrameHandler(record, guard->node, context, 0,
                                     guard->func_info, guard->catch_depth,
                                     (EHRegistrationNode *)guard, 0);
}

// TranslatorGuardHandler jumps back in at after_translator, which the compiler
// can't see. built with global optimization, the function would drop the 1 in
// raised, since a 0 overwrites it on every path that the compiler can see
#pragma optimize("g", off)
// @hack redundant: dispatcher_context, a parameter nothing reads
int _CallSETranslator(EHExceptionRecord *record, EHRegistrationNode *node,
                      void *context, void *dispatcher_context,
                      const FuncInfo *func_info, int catch_depth,
                      EHRegistrationNode *unwind_to)
{
    int raised;
    EXCEPTION_POINTERS pointers;
    TranslatorGuard guard;

    if (record == (EHExceptionRecord *)AFTER_TRANSLATOR_QUERY) {
        // @asm operand: the address of a label, which C++ can't take
        // clang-format off
        __asm {
            mov eax, offset after_translator
            mov ecx, node
            mov [ecx], eax
        }
        // clang-format on
        return 1;
    }

    // @hack redundant: next cleared, though the __asm block sets it
    guard.next = 0;
    guard.handler = TranslatorGuardHandler;
    guard.cookie = __security_cookie;
    guard.func_info = func_info;
    guard.node = node;
    guard.catch_depth = catch_depth;
    guard.unwind_to = unwind_to;
    // @hack redundant: clearing saved_esp and saved_ebp, which __asm sets
    guard.saved_esp = 0;
    guard.saved_ebp = 0;
    guard.unwound = 0;
    // @asm abi: it stores esp and ebp in the guard, and links it through fs
    // clang-format off
    __asm {
        mov guard.saved_esp, esp
        mov guard.saved_ebp, ebp
        mov eax, fs:[0]
        mov guard.next, eax
        lea eax, guard
        mov fs:[0], eax
    }
    // clang-format on

    // stays 1 where the translator raises what no catch block takes, since
    // TranslatorGuardHandler jumps past raised = 0
    raised = 1;
    pointers.ExceptionRecord = (EXCEPTION_RECORD *)record;
    pointers.ContextRecord = (struct CONTEXT *)context;
    _getptd()->translator(record->ExceptionCode, &pointers);
    raised = 0;

after_translator:
    if (guard.unwound) {
        // the unwind took the guard off the list. guard.next takes the place
        // of the registration at its head
        // @asm abi: it writes the head of the list through fs
        // clang-format off
        __asm {
            mov ebx, fs:[0]
            mov eax, [ebx]
            mov ebx, guard.next
            mov [ebx], eax
            mov fs:[0], ebx
        }
        // clang-format on
    } else {
        // @asm abi: it unlinks the guard through fs
        // clang-format off
        __asm {
            mov eax, guard.next
            mov fs:[0], eax
        }
        // clang-format on
    }
    return raised;
}
#pragma optimize("", on)

// dispatch the translated exception to the frame registered in guard->node. if
// no handler there accepts it, resume _CallSETranslator at after_translator
static EXCEPTION_DISPOSITION __cdecl
TranslatorGuardHandler(EHExceptionRecord *record, TranslatorGuard *guard,
                       void *context, void *dispatcher_context)
{
    void *after_translator;

    // @asm opcode: cld
    __asm cld;
    if (guard->cookie != __security_cookie) {
        record->ExceptionFlags |= EXCEPTION_STACK_INVALID;
        return ExceptionContinueSearch;
    }
    if (record->ExceptionFlags & EXCEPTION_UNWIND) {
        guard->unwound = 1;
        return ExceptionContinueSearch;
    }

    __InternalCxxFrameHandler(record, guard->node, context, 0, guard->func_info,
                              guard->catch_depth, guard->unwind_to, 1);
    if (!guard->unwound) {
        _UnwindNestedFrames((EHRegistrationNode *)guard, record);
    }

    _CallSETranslator((EHExceptionRecord *)AFTER_TRANSLATOR_QUERY,
                      (EHRegistrationNode *)&after_translator, 0, 0, 0, 0, 0);
    // @asm abi: it writes esp and ebp, and jumps into _CallSETranslator
    // clang-format off
    __asm {
        mov eax, after_translator
        mov ebx, guard
        mov esp, [ebx]TranslatorGuard.saved_esp
        mov ebp, [ebx]TranslatorGuard.saved_ebp
        jmp eax
    }
    // clang-format on
    return ExceptionContinueSearch;
}

const TryBlockMapEntry *_GetRangeOfTrysToCheck(const FuncInfo *func_info,
                                               int catch_depth, int state,
                                               unsigned int *lower,
                                               unsigned int *upper)
{
    TryBlockMapEntry *map = func_info->pTryBlockMap;
    unsigned int entry = func_info->nTryBlocks;
    // the last two splits found as entry walks down the map. a split is a try
    // block whose catch blocks run in state, or either end of the map
    unsigned int previous_split = entry;
    unsigned int split = entry;

    while (catch_depth >= 0) {
        if (entry == (unsigned int)-1) {
            _inconsistency();
        }
        entry--;
        // @bug memory: at entry -1 this reads map[-1], before the map, ahead of
        // the test of entry. what it reads changes no result
        if ((map[entry].tryHigh < state && state <= map[entry].catchHigh) ||
            entry == (unsigned int)-1) {
            catch_depth--;
            previous_split = split;
            split = entry;
        }
    }

    entry++;
    *lower = entry;
    *upper = previous_split;
    if (previous_split > func_info->nTryBlocks || entry > previous_split) {
        _inconsistency();
    }
    return &map[entry];
}

FRAMEINFO *_CreateFrameInfo(FRAMEINFO *frame, void *object)
{
    frame->pExceptionObject = object;
    frame->pNext = _getptd()->frame_info_chain;
    _getptd()->frame_info_chain = frame;
    return frame;
}

int IsExceptionObjectToBeDestroyed(void *object)
{
    for (FRAMEINFO *frame = _getptd()->frame_info_chain; frame != 0;
         frame = frame->pNext) {
        if (frame->pExceptionObject == object) {
            return 0;
        }
    }
    return 1;
}

void _FindAndUnlinkFrame(FRAMEINFO *frame)
{
    if (frame == _getptd()->frame_info_chain) {
        _getptd()->frame_info_chain = frame->pNext;
        return;
    }
    // @bug memory: an empty list is read through a null pointer. the one
    // caller, CallCatchBlock, passes a record that is in the list
    for (FRAMEINFO *before = _getptd()->frame_info_chain; before->pNext != 0;
         before = before->pNext) {
        if (frame == before->pNext) {
            before->pNext = frame->pNext;
            return;
        }
    }
    _inconsistency();
}

void *_CallCatchBlock2(EHRegistrationNode *node, const FuncInfo *func_info,
                       void *catch_block, int catch_depth,
                       unsigned long notify_code)
{
    CatchGuard guard;

    // @hack redundant: next cleared, though the __asm block sets it
    guard.next = 0;
    guard.handler = CatchGuardHandler;
    guard.cookie = __security_cookie;
    guard.func_info = func_info;
    guard.node = node;
    guard.catch_depth = catch_depth + 1;
    // @asm abi: it links the guard through fs
    // clang-format off
    __asm {
        mov eax, fs:[0]
        mov guard.next, eax
        lea eax, guard
        mov fs:[0], eax
    }
    // clang-format on

    void *continuation = _CallSettingFrame(catch_block, node, notify_code);

    // @asm abi: it unlinks the guard through fs
    // clang-format off
    __asm {
        mov eax, guard.next
        mov fs:[0], eax
    }
    // clang-format on
    return continuation;
}
