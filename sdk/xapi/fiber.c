// each Win32 fiber has its own kernel stack

#include <excpt.h>
#include <winbase.h>
#include <winerror.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "xapi/fiber.h"
#include "xapi/image.h"
#include "xapi/tls.h"
#include "xboxkrnl/memory.h"
#include "xboxkrnl/thread.h"

// the first SwitchToFiber on a new fiber returns here. if the start routine
// returns, KeBugCheck stops the console
void __stdcall XapiFiberStartup(LPFIBER_START_ROUTINE start)
{
    __try {
        start(XapiCurrentFiber->parameter);
    } __except (UnhandledExceptionFilter(GetExceptionInformation())) {
    }
    KeBugCheck(0);
    // @hack spelling: __assume(0) after the call, instead of declaring
    // KeBugCheck __declspec(noreturn)
    __assume(0);
}

// the head of an empty chain of exception handlers
#define EXCEPTION_CHAIN_END 0xffffffff

// the smallest stack of a fiber, in bytes
#define FIBER_STACK_MIN 0x3000

void *__stdcall CreateFiber(unsigned long stack_size,
                            LPFIBER_START_ROUTINE start, void *parameter)
{
    void *stack;
    XapiFiber *fiber;
    unsigned long *sp;

    if (!stack_size) {
        stack_size = XeImageHeader()->stack_commit;
    }
    if (stack_size < FIBER_STACK_MIN) {
        stack_size = FIBER_STACK_MIN;
    }
    stack_size = (stack_size + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    stack = MmCreateKernelStack(stack_size, FALSE);
    if (!stack) {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    fiber = (XapiFiber *)stack - 1;
    fiber->parameter = parameter;
    fiber->stack_base = stack;
    fiber->stack_limit = (char *)stack - stack_size;

    // build the stack that SwitchToFiber expects when it resumes a fiber
    sp = (unsigned long *)fiber;
    *--sp = (unsigned long)start; // XapiFiberStartup's argument
    // unused return address for XapiFiberStartup
    *--sp = (unsigned long)XapiFiberStartup;
    *--sp = 0; // SwitchToFiber's argument
    *--sp = (unsigned long)XapiFiberStartup; // return address for SwitchToFiber
    *--sp = 0; // ebp, esi, edi and ebx
    *--sp = 0;
    *--sp = 0;
    *--sp = 0;
    *--sp = EXCEPTION_CHAIN_END;
    fiber->stack_pointer = sp;
    return fiber;
}

void __stdcall DeleteFiber(void *fiber)
{
    XapiFiber *record = fiber;

    MmDeleteKernelStack(record->stack_base, record->stack_limit);
}

void *__stdcall ConvertThreadToFiber(void *parameter)
{
    XapiFiber *fiber = &XapiThreadFiber;

    fiber->parameter = parameter;
    fiber->stack_base = KeGetCurrentThread()->StackBase;
    fiber->stack_limit = 0;
    XapiCurrentFiber = fiber;
    return fiber;
}

// @asm abi: a naked function that changes esp, and returns on fiber's stack
__declspec(naked) void __stdcall SwitchToFiber(void *fiber)
{
    // clang-format off
    __asm {
        mov edx, _tls_index
        mov ecx, fs:_tls_array
        mov eax, [esp + 4]
        push ebp
        push esi
        push edi
        push ebx
        push dword ptr fs:0
        mov edx, [ecx + edx * 4]
        mov ecx, XapiCurrentFiber[edx]
        mov [ecx]XapiFiber.stack_pointer, esp
        mov esp, [eax]XapiFiber.stack_pointer
        mov XapiCurrentFiber[edx], eax
        pop dword ptr fs:0
        pop ebx
        pop edi
        pop esi
        pop ebp
        ret 4
    }
    // clang-format on
}
